# DuskUI API and integration

`DuskUI::UI` is a C++20 static library. Include `<duskui/ui.hpp>` and link the CMake target. The library stores views, containers, elements, controls, styles, and resources in typed generational pools. Only handles survive pool mutations. `tryGet` inside a pool yields a short lived pointer; `UIContext::element`, `container`, `button`, `input`, and `textbox` yield read only inspection pointers with the same lifetime rule.

## DuskGPU dependency

CMake uses the DuskGPU checkout in `external/duskgpu` and links its public
`DuskGPU::DuskGPU` target. DuskGPU is available at
[github.com/pauloalexandreanjos/duskgpu](https://github.com/pauloalexandreanjos/duskgpu).
The build expects its checkout in `external/duskgpu`. DuskUI's pinned root
`vcpkg.json` supplies SDL3, SDL3_image, SDL3_ttf, and FFmpeg using the same
dependencies as DuskGPU. `vcpkg-configuration.json` registers DuskGPU's SDL
overlay for Wayland decorations. Set `VCPKG_ROOT` to a bootstrapped vcpkg
checkout; CMake 3.21 or newer, Ninja, and `glslc` are also required. See the
[README](../README.md#requirements) for setup and Linux prerequisites.

When embedding DuskUI, configure the host with the vcpkg toolchain, copy the
root manifest dependencies into the host's manifest, and register
`path/to/duskui/external/duskgpu/vcpkg/ports` in the host's `overlay-ports`.
vcpkg does not install nested manifests. Demos and the style creator default
to off in subdirectory builds. Tests also default to off unless the host
sets `BUILD_TESTING=ON`; that setting builds both DuskUI and DuskGPU tests
and requires `gtest` in the host manifest.

## Frame loop

```cpp
dusk::ui::UIContext ui;
auto view = ui.createView("MainMenu");
auto root = ui.rootContainer(view);
auto window = ui.createContainer(640, 480);
ui.addInnerContainer(root, window, {10, 10, 640, 480});
ui.setMargins(window, {.top=40, .bottom=56, .left=16, .right=16});
ui.setResizable(window, true);
ui.setScrollable(window, true);

// For each SDL event:
ui.processEvent(event, sdlWindow);
for (const auto& action : ui.drainEvents()) { /* game action */ }

// Before beginning the GPU frame/pass (also catches newly created controls):
ui.prepareStaticText(renderer, duskWindow, fontId);

// Inside an active DuskGPU Target pass:
ui.setViewport(logicalWidth, logicalHeight);
ui.update(deltaSeconds);
ui.buildRenderCommands();
ui.submitRenderCommands(renderer, frame, target, renderer.textures());
```

DuskGPU's `Renderer::drawRect`, `drawText`, `drawTexture`, `drawGrayscale`, and `drawTextGlyphs` submit the ordered commands. Sprite draws resolve the current animation frame and submit its texture/source rectangle with `drawTexture`. `Target::scissor` implements the clip stack. For manually built interfaces, call `TextManager::loadFont` and `createAtlas` before submitting text commands; `loadUIJson` performs those calls for JSON fonts. Pass the loaded `FontId` (or `document.defaultFont`) and its DuskGPU `Window` to `prepareStaticText` before opening a render pass. The application owns DuskGPU, the SDL window, events, and rendering schedule; it must keep GPU resources alive while UI resources refer to their texture or sprite IDs.

Labels and button captions use text textures rasterized once by `TextManager::createText`. Combo choices are also rasterized once per choice, so changing the selection reuses an existing texture. Call `prepareStaticText` before each frame to prepare newly created text and refresh cached captions after style color changes. The older `prepareLabelTextures` name remains an alias. Inputs continue using the glyph atlas. A label changed with `setLabelText` switches to glyph rendering; any static text whose rasterization fails also falls back to glyphs. Disabled buttons draw their cached captions in grayscale. DuskGPU owns rasterized text textures until its text manager is destroyed. Text textures and glyphs stay at font pixel size when the logical viewport is scaled, while placement and clipping follow the viewport scale.

Load a sprite definition with `renderer.sprites().load(name, jsonPath, renderer.textures())`, then finish the texture upload with `renderer.textures().execute()`. Create a UI resource with `ui.createSpriteResource(renderer.sprites().access(spriteId), "idle")`, where `"idle"` is a state name in the sprite definition. Pass that resource to `createImage(resource)` and `addImage(parent, image, layer, placement)`. Sprite resources use DuskGPU's `SpriteState`; call `ui.update(deltaSeconds)` once per frame to advance animation. Images do not create containers, intercept pointer hits, or join keyboard focus. Sharing a resource between images also shares its playback position. Keep the sprite manager and textures alive while UI resources reference them.

`createResource(textureId, source)` remains available for a plain texture or source rectangle. Both resource kinds work with textured and nine-slice styles. A sprite-backed nine-slice uses the current frame as its source rectangle; grayscale rendering uses that frame through DuskGPU's `drawGrayscale`. Removing an image placement destroys the image component but leaves its resource available.

UI sprites, texture resources and nine-slice patches default to `SamplerMode::Linear`
for smooth scaled artwork, including grayscale disabled states. Use
`ui.setImageSampler(image, SamplerMode::Nearest)` to opt an image into crisp
pixel-art scaling. This image-level setting also applies to styled images, including
nine-slice patches and filters; shared resources and other controls retain their
own sampling. It persists when `setResource` changes the texture. Invalid handles
or sampler modes return false. Changes invalidate drawing commands without
relayout. Submission preserves the host renderer's selected sampler mode.

Sprite and nine-slice button states can filter the main background instead of
selecting another resource. Set `Style::hoverHSV`, `pressedHSV`, `focusedHSV`, or
`disabledHSV` to `HSVFilter{hueShift, saturation, brightness}`. Hue is a degree
offset; saturation and brightness are nonnegative multipliers, defaulting to 1.
For example, `style.hoverHSV = HSVFilter{120, 1, 1}` rotates the hue, and
`style.disabledHSV = HSVFilter{0, 0, 1}` makes the background grayscale. Reset an
optional filter to remove it. An HSV override takes precedence over a resource
override for the same state. Disabled, pressed, hovered, and focused are checked
in that order; an unspecified state uses the main resource unchanged.

The command's optional `hsv` field applies to background artwork, including all
nine-slice patches and the current animation frame. Captions and icons retain
their existing state behavior. Submission uses DuskGPU's existing `drawHSV`
overload with the command's sampler (linear by default) and restores the host sampler afterward; no extra
texture, rasterization, or dependency API extension is needed.
Grayscale artwork temporarily selects the command's sampler and restores the prior mode;
text and application rendering continue to use that selected mode.

Use `setButtonIcon(button, resource)` to show a texture or sprite inside a button in place of its caption. The icon is centered within a four-unit inset and preserves the source rectangle or sprite frame's aspect ratio. For a texture with an unspecified source size, the icon uses a square area. Clear the icon with `setButtonIcon(button, {})` to restore the caption. Disabled button icons render in grayscale. Icon resources belong to the UI context and can be shared; the application must keep their textures and sprites alive.

Call `ui.addHint(button, "This opens settings")` to attach a short hint to a component. Container, button, checkbox, label, input, textbox, combo, image, and element handles are accepted, including components before placement. Calling it again replaces the text; an empty string removes it. The hint follows the mouse, stays inside the viewport, and is drawn above the view without changing hit testing. It uses the default font passed to `prepareStaticText`; call that method each frame before rendering. The hint texture is reused while its text and font stay the same. Text changes create a new texture, which DuskGPU retains until its text manager is destroyed.

Hints wait for 500 ms of hover over the same component, then fade in over 200 ms
(`HintDelaySeconds` and `HintFadeSeconds`). Call `update(deltaSeconds)` once per
frame to advance this timing; additional zero-argument updates only resolve
layout and hint ownership. The text and background fade together using the
cached text texture. Moving within the same component preserves the timer;
switching components, changing hint text, hiding/disabling its placement or an
ancestor, mouse leave, focus loss, view changes and clicks restart it. Reapplying
unchanged hint text preserves the timer. Hints stay hidden during mouse capture,
dragging, resizing and while hovering combo popup options. Fade updates only
invalidate visual commands, never layout.

## JSON resources and code-defined views

Include `<duskui/ui_json.hpp>` and call `loadUIJson(ui, path, options)` before creating views. JSON defines only `fonts`, `defaultFont`, `sprites`, and `styles`. The loader returns named font, sprite resource, and style handles in `JsonDocument`; it does not create views or select the active view. `JsonLoadOptions::renderer` is required when the file names sprites or fonts. Sprite definition paths resolve relative to the UI JSON file unless `spriteDirectory` is set; font paths always resolve relative to the UI JSON file. The loader uploads sprite textures, loads fonts, and creates a glyph atlas for the font marked `generateGlyphs`. If loading fails, `error` identifies the field or file; discard that UI context because some resources may already have been created.

See [UI_SCHEMA.md](UI_SCHEMA.md) for the complete format. A style is nested under its component group, for example `styles.button.primary` or `styles.window.main`. Solid, sprite, and nine-slice paints share the same fields across groups. Scrollbar track and thumb styles can also use sprites.

Combos show an indicator on the right of their closed control. A solid combo draws a small two-line down arrow; set `indicatorColor` in its JSON style or `Style::comboIndicatorColor` in C++ to choose its color. A sprite or nine-slice combo can draw a separate icon there with `indicatorSprite` or `Style::comboIndicatorResource`. The optional sprite indicator fits the available height with a four-unit inset, preserves its source frame's aspect ratio, and stays right-aligned. Animated indicators refresh their geometry when frame dimensions change. The selected text is clipped before the indicator.


Create and mount the UI in C++:

```cpp
auto loaded = loadUIJson(ui, "assets/ui/demo.json", {.renderer = &renderer});
if (!loaded) throw std::runtime_error(loaded.error);
const auto &resources = loaded.document;

auto menu = ui.createView("MainMenu");
auto root = ui.rootContainer(menu);
auto open = ui.createButton("Open", 11);
ui.setButtonStyle(open, resources.styles.at("button").at("button"));
auto placed = ui.addButton(root, open, Layer::Inner,
                           {0, 0, 120, 40, Alignment::Center, Alignment::Center});
if (!placed) throw std::runtime_error("Could not attach Open button");
ui.changeView(menu); // The application chooses the initial view.
```

See [views.cpp](../src/demo/views.cpp) for the complete demo setup. It chooses demo scenarios in code, creates windows with `placement.visible = false`, and keeps their `ElementId` handles for action handlers to show or hide them. The `fonts` object maps names to a font file `path` and positive `fontsize`. Set `generateGlyphs: true` on the font used for inputs and text that changes at runtime. Only one font may set that flag to choose the default glyph atlas. Additional named atlases can be created with `renderer.texts().createAtlas(name, font)` and assigned to labels with `setLabelFontAtlas`. `defaultFont` chooses the fallback for static captions; when omitted, the loader chooses the first named font without `generateGlyphs`. Pass `document.defaultFont` to `prepareStaticText` after loading.

Use `setLabelFontAtlas(label, atlas)` to render a label directly from a named
DuskGPU atlas at its native glyph size. This applies to both initial captions
and subsequent `setLabelText` updates. Atlas-backed labels skip per-caption text
textures, retain their color and ancestor clipping, and keep their atlas across
style changes. Pass `INVALID_FONT_ATLAS` to restore ordinary label rendering.
The application owns the renderer/atlas and must keep it alive while referenced;
nonnegative atlas IDs are passed through to DuskGPU. Invalid label handles and
IDs below `INVALID_FONT_ATLAS` return false. Changes only invalidate visual
commands. Measure wrapping and row heights with
`renderer.measureTextGlyphsFromAtlas(atlas, text)` to match the rendered glyphs.
Other controls and the default glyph atlas are unaffected.

## Context menus

Call `openContextMenu` when the application receives a right-button press at a
desired location. Menus are overlays independent of container child capacities
and clipping:

```cpp
if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
    event.button.button == SDL_BUTTON_RIGHT) {
  ui.openContextMenu(event.button.x, event.button.y,
      {{"Open", 100}, {"Delete", 101, canDelete}},
      componentRef(ComponentType::Button, owner), objectId);
}
```

The optional source must belong to the active view and be visible and enabled;
omit it for a menu on empty space. Selection emits `ContextMenuSelected` with
the chosen `actionId`, original `source`, and the caller's opaque 64-bit
`contextId`. Resolve that stable ID again before performing an action. Disabled
entries cannot be selected. Invalid coordinates, sizes, sources, empty option
lists, or a viewport too short for one row cause `openContextMenu` to return
false without replacing the current menu.

Pass `ContextMenuStyle` to set width, row height, font, or a `StyleId`. Rows use
the style's solid state/text colors and font; sprite backgrounds are not repeated.
Defaults are 220 by 32 logical units with dark rows and white text.
`prepareStaticText` caches captions across repeated openings, with glyph fallback.
Menus render above controls and stay within the viewport, including after
resizing. Long menus scroll with the wheel or keyboard.

While `contextMenuOpen()` is true, route input to `processEvent` before application
shortcuts, scene dragging or zooming, and honor its consumed result. Mouse and
keyboard input is captured while open. Outside presses dismiss and consume that
press. Up/Down/Home/End select enabled options; Enter/Space activate them;
Escape/Tab dismiss. Opening clears input focus, drag/resize capture and combo
popups. Menus also close on focus loss, view changes, and hiding, disabling or
removing their source or an ancestor. `closeContextMenu()` dismisses explicitly;
`contextMenuRect()` exposes the current logical rectangle.

Set `ContextMenuItem::children` to make an entry open a submenu on hover or
Right/Enter/Space. Submenus open beside their parent, flipping left at the right
viewport edge. Left or Escape closes the deepest submenu; Escape at the root
and Tab dismiss the entire menu. Up/Down/Home/End navigate the active level and
wheel input scrolls the level under the pointer. Disabled entries cannot open
children. Parent entries emit no action. Resizing collapses submenus and clamps
the root again; source lifecycle changes dismiss every level.

Each leaf may set an optional `contextId` to override the root ID (including
zero) and `icon` to a UI resource. Captions for all levels are cached, and icons
use their current sprite frame. Existing three-field item initializers and
root-level menus remain supported. `contextMenuRect(level)` and
`contextMenuDepth()` expose submenu geometry and depth. Trees are limited to
16 menu levels and 4096 entries; invalid trees leave an open menu intact.

```cpp
ui.openContextMenu(x, y,
    {{"Assign to player", 0, true,
        {{"Alice", AssignAction, true, {}, aliceId},
         {"Bob", AssignAction, true, {}, bobId}}}},
    ownerComponent, tokenId);
```

## Geometry and ownership

The active view's root fills the logical viewport. A nested container uses its placement width and height; `setContainerSize` updates both the container and its placement. `setFollowParentResize(container, true)` makes a nested container grow or shrink by the change in its parent's available width and height. Its initial size is the baseline when it is attached or the option is enabled. Inner children follow the parent's content area; outer children follow its outer area. Size limits still apply. Disabling the option keeps the current size, and an explicit size or placement change starts a new baseline. Inner children align within the content rectangle, move with scrolling, and clip to content. Outer children align within the outer rectangle, render after inner children, and keep the ancestor clip. Offsets use leading or trailing edges; Center ignores the offset. Layout is absolute and uses floating point logical coordinates. Submission scales geometry and scissor rectangles to the target pixel dimensions. DuskGPU's glyph atlas remains at its chosen font pixel size, so choose a font size appropriate for the target display density.

Each component can be attached once. An element owns its attached component. Removing an element cascades through nested containers and their controls. A view owns its root and is destroyed with it. Unattached components are owned by the context until context destruction; attach them promptly. An attached root cannot be destroyed directly; use `destroyView`. Each container has separate ordered buffers of 32 inner and 32 outer elements. `add` returns `Error::Capacity` on overflow. No child is dropped silently.

Content extents include negative child coordinates. Scroll offsets range from the negative minimum coordinate to the positive overflow, and nested wheel events propagate to ancestors when a child reaches a limit. Scrollable containers show a vertical scrollbar on the right side of their content area when content overflows; its thumb reflects the visible portion and current scroll position. Empty intersections draw and hit nothing. A background only participates in hit testing after `setHitBackground(id, true)`.

Interactive resize works on edges and corners within six logical pixels. `setSizeLimits` sets constraints; `setContainerSize` works whether or not interactive resizing is enabled. `setDraggable(id, true)` lets a container move when its drag handle is pressed. By default, the handle spans the top margin, or the first 32 logical pixels when the top margin is zero. `setDragRegion(id, {x, y, width, height})` defines a region relative to the outer rectangle; zero width fills the remaining width and zero height selects the default height. Resize grips take precedence over dragging, while buttons and other interactive controls in the handle keep their click behavior. Dragging preserves Start and End alignment; a centered axis becomes Start so it can move freely. The context caches layout until geometry, visibility, or scroll changes. Style and text changes only rebuild visual commands. `forceLayout()` provides a full traversal for comparison or debugging. `layoutPasses()` exposes the traversal count.

When `processEvent` receives the SDL window, hovering a resize grip selects an SDL3 system cursor: horizontal or vertical arrows for edges and diagonal arrows for corners. The normal cursor is restored when the pointer leaves the grip or window outside an active resize, the active view changes, or resizing ends away from a grip. Visibility, enabled-state and resizability changes refresh the cursor at the last pointer position; updating unrelated controls preserves a valid resize cursor. Repeating these setters with the current state is a no-op. `resizeCursorAt(x, y)` returns the system cursor shape for a logical point without changing the cursor. The UI context owns its cached system cursors and should be destroyed before SDL video shuts down.

## Input and event lifetime

Combo popup options render as solid state-colored rectangles with the combo's
font and text color. Background sprites, nine-slices and indicator sprites render
only on the main combo control. Selected, highlighted and pressed options retain
their focused, hover and pressed colors respectively.

Mouse clicks use capture on press and emit `Click` only when release hits the same element. Tab and Shift+Tab traverse enabled visible controls. Enter and Space activate focused buttons and combos. Inputs receive SDL text input separately from keydown, support UTF-8 cursor movement, selection, deletion, IME composition, and submit on Enter. Inputs and textboxes place the caret at the clicked glyph position; drag to select, Shift+click to extend a selection, or use Shift with the arrow, Home, and End keys. Glyph hit positions are cached during rendering; a click before the first render places the caret at the end. Ctrl or Cmd with A selects all, C copies, X cuts, and V pastes. Copy works for read-only controls; cut and paste leave them unchanged. Clipboard edits emit `ValueChanged` when text changes and respect `maxBytes`. Pasted line breaks become spaces in inputs and newlines in textboxes. `drainEvents()` returns and clears queued value, focus, click, submit, and close requests. Event source identifiers are snapshots; validate the component handle before reading live state after removal. Switching views preserves their component state and clears interaction capture/focus.

Inputs scroll their text horizontally to keep the caret visible when the value exceeds the field width. Moving the caret back through the text scrolls toward the start; deleting text or resizing the field clamps the scroll offset.

For fields attached to zoomable documents, call `setInputAutoFit(input, true)`.
This opt-in mode uniformly scales the complete value to fit the field's width
and height, with proportional padding and vertical centering. It scales both up
and down, uses linear glyph sampling, and keeps caret, selection and pointer hit
positions aligned with the scaled text. The full value stays visible without
horizontal scrolling; text and placeholder changes are fitted each render.
Other inputs retain their existing fixed-size glyphs and horizontal scrolling.
This requires DuskGPU's default-atlas `drawTextGlyphs(..., Rect destination, ...)`
overload; no additional atlas or text texture is allocated.

Use `setInputFontAtlas(input, atlas)` to choose a renderer-owned named glyph atlas
for a single-line input. Higher-resolution glyphs can be fitted down into a
zoomable document field, preserving detail when it grows. Rendering, measurement,
caret, selection and pointer hits all use the chosen atlas. Fitted inputs retain
linear sampling. Pass `INVALID_FONT_ATLAS` to restore the default. The atlas must
remain alive while referenced; invalid handles and atlas IDs below -1 are
rejected. Atlas changes reset horizontal scrolling and invalidate cached text
hits. Labels, textboxes and inputs without this setting retain their behavior.


Empty inputs and textboxes display their placeholder in light gray (`#CCCCCC`).
Entered text and active IME composition use the input style's text color.

`createTextbox(placeholder, actionId)` creates a separate multiline editable component. Place it with `addTextbox`, style it with `setTextboxStyle`, set its glyph font with `setTextboxFont`, and set initial content with `setTextboxText`. `textbox(id)` exposes its text, cursor, selection, and scroll state through a short-lived read-only pointer. Textboxes accept the same `StyleId` as inputs, including styles loaded from `styles.input`. Enter inserts a newline, Ctrl+Enter emits `Submit`, Up and Down move between lines, and Home and End move to the current line's edges (Ctrl+Home/End move to the whole text's edges). Changes emit `ValueChanged`. Text is clipped inside the textbox and scrolls horizontally and vertically to keep the caret visible. Long lines scroll horizontally; automatic word wrapping is not implemented.

`setButtonEnabled(button, false)` disables a button before or after placement. A disabled button stays visible and blocks clicks behind it, but emits no `Click` event and is skipped by keyboard focus. Disabling a focused or pressed button clears that interaction. Its solid background and text are converted to grayscale; sprite and nine-slice backgrounds use the configured disabled HSV filter or sprite, falling back to the standard sprite. `setEnabled(element, false)` applies the same disabled appearance, while retaining the existing element behavior of passing pointer hits through to elements behind it.

Create a checkbox with `createCheckbox(initialChecked, actionId)` and attach it with `addCheckbox`. Use `setCheckboxStyle`, `setCheckboxChecked`, and `setCheckboxEnabled` to configure it, and inspect its current value through `checkbox(id)->checked`. Mouse release inside a pressed checkbox, Space, and Enter toggle it and emit `ValueChanged` with its action ID. Programmatic changes do not emit events. Disabled checkboxes block pointer hits and are skipped by keyboard focus. Solid styles draw a centered mark using `Style::checkboxMarkColor`; sprite and nine-slice styles draw `Style::checkboxMarkResource` when set. Give the checkbox a square placement for a square appearance.

Create a combo with `createCombo(items, actionId, visibleLines)`. The third argument defaults to 5 and sets the maximum number of rows shown below the control. Clicking the combo opens an options box; clicking an option selects it and emits `ValueChanged` when the selection changes. The popup draws above the view's other elements and can be scrolled with the mouse wheel when more choices exist than visible rows. Up and Down move the keyboard highlight, Enter or Space opens or confirms, and Escape closes the box. `combo(id)` exposes the current selected index. Clicking outside, switching views, or hiding the combo closes the box. Automatic stack and grid layout, modal layers, and batching are reserved for a later iteration. Command order and clipping take priority over batching. Immutable styles and texture resources can be shared; interactive component state cannot.

## Demos

Build with `cmake --preset vcpkg` and `cmake --build --preset vcpkg` (or use `vcpkg-release` for Release). Executables are in `build/vcpkg` or `build/vcpkg-release`. Run from any working directory; asset and shader paths are compiled into the demos. The targets are `duskui_basic_window`, `duskui_scrollable_inventory`, `duskui_multiple_views`, `duskui_alignment_gallery`, and `duskui_input_demo`. The default `duskui_demo` runs BasicWindow. The demos require a working SDL3 GPU backend. The window demos open their example window from the centered MainMenu button; the top-left Gameplay button switches views, and the top-right Main Menu button returns. Gameplay's Open Components Window button opens a draggable, resizable example with a container, buttons, labels, an input, a combo, and an image. The Input Demo shows a multiline textbox, a checkbox, and a solid button with `assets/icon.webp` as its icon. Run core and DuskGPU tests with `ctest --preset vcpkg`.

Gameplay's Open Scroll Window button opens a second draggable, resizable window with twelve labeled entries and repeated copies of the gameplay image. Scroll the window's content with the mouse wheel; its title and close button stay fixed. Image positions vary each time the window is opened.

The `vcpkg` preset selects `-DCMAKE_BUILD_TYPE=Debug` to define `SHOW_DEBUG_OUTLINES` for DuskUI. Containers then show a red outline around their inner content area, and draggable containers show a green outline around their drag handle. Release builds omit the outline drawing code.

## Updating texture resources

`setResource(resourceId, textureId, sourceRect)` replaces an existing resource's
texture and source rectangle. Images and styles keep referencing the same
`ResourceId`, so applications can replace a streamed page or preview without
allocating a new UI resource every frame. The update resets any sprite animation
on that resource and invalidates its drawing commands. Invalid resource handles,
negative texture IDs, non-finite rectangles and nonpositive source sizes return
`false` without changing the resource. Texture ownership stays with DuskGPU;
hide consumers before releasing a texture that is no longer displayed.

### Button icon colors

Button styles accept `iconColors`, an object with optional `normal`, `hover`,
`pressed`, `focused`, and `disabled` RGBA arrays. Each defaults to white. In C++,
set the optional `Style::iconColors` to `ButtonIconColors`. These colors multiply the button icon artwork; use white
SVG artwork for arbitrary colors. This works with `type: "none"` and leaves the
background and caption unchanged. Priority is disabled, pressed, hover, focused,
normal. Explicit icon colors override automatic disabled grayscale; styles without
`iconColors` retain their existing behavior. Icons keep their usual sampling.

```json
{"type":"none","iconColors":{"hover":[1,0.78,0.2,1],"pressed":[0.5,0.5,0.5,1]}}
```
