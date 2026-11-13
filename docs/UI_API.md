# DuskUI API and integration

`DuskUI::UI` is a C++20 static library. Include `<duskui/ui.hpp>` and link the CMake target. The library stores views, containers, elements, controls, styles, and resources in typed generational pools. Only handles survive pool mutations. `tryGet` inside a pool yields a short lived pointer; `UIContext::element`, `container`, `button`, and `input` yield read only inspection pointers with the same lifetime rule.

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

DuskGPU's `Renderer::drawRect`, `drawText`, `drawTexture`, `drawSprite`, and `drawTextGlyphs` submit the ordered commands. `Target::scissor` implements the clip stack. For manually built interfaces, call `TextManager::loadFont` and `createAtlas` before submitting text commands; `loadUIJson` performs those calls for JSON fonts. Pass the loaded `FontId` (or `document.defaultFont`) and its DuskGPU `Window` to `prepareStaticText` before opening a render pass. The application owns DuskGPU, the SDL window, events, and rendering schedule; it must keep GPU resources alive while UI resources refer to their texture or sprite IDs.

Labels and button captions use text textures rasterized once by `TextManager::createText`. Combo choices are also rasterized once per choice, so changing the selection reuses an existing texture. Call `prepareStaticText` before each frame to prepare newly created text and refresh cached captions after style color changes. The older `prepareLabelTextures` name remains an alias. Inputs continue using the glyph atlas. A label changed with `setLabelText` switches to glyph rendering; any static text whose rasterization fails also falls back to glyphs. Disabled buttons draw their cached captions in grayscale. DuskGPU owns rasterized text textures until its text manager is destroyed. Text textures and glyphs stay at font pixel size when the logical viewport is scaled, while placement and clipping follow the viewport scale.

Load a sprite definition with `renderer.sprites().load(name, jsonPath, renderer.textures())`, then finish the texture upload with `renderer.textures().execute()`. Create a UI resource with `ui.createSpriteResource(renderer.sprites().access(spriteId), "idle")`, where `"idle"` is a state name in the sprite definition. Pass that resource to `createImage(resource)` and `addImage(parent, image, layer, placement)`. Sprite resources use DuskGPU's `SpriteState` and `Renderer::drawSprite`; call `ui.update(deltaSeconds)` once per frame to advance animation. Images do not create containers, intercept pointer hits, or join keyboard focus. Sharing a resource between images also shares its playback position. Keep the sprite manager and textures alive while UI resources reference them.

`createResource(textureId, source)` remains available for a plain texture or source rectangle. Both resource kinds work with textured and nine-slice styles. A sprite-backed nine-slice uses the current frame as its source rectangle; grayscale rendering uses that frame through DuskGPU's `drawBlackAndWhite`. Removing an image placement destroys the image component but leaves its resource available.

## JSON UI definitions

Include `<duskui/ui_json.hpp>` and call `loadUIJson(ui, path, options)` before the first frame. `JsonLoadOptions::renderer` is required when the file names sprites or fonts. Sprite definition paths resolve relative to the UI JSON file unless `spriteDirectory` is set; font paths always resolve relative to the UI JSON file. The loader calls DuskGPU's `SpriteManager::load` for each sprite and submits the texture upload. It also loads each named font and creates a glyph atlas for the font marked `generateGlyphs`. It returns a `JsonDocument` with maps of named views, elements, containers, controls, styles, fonts, and resources, plus `defaultFont` and `glyphFont` handles. If loading fails, `error` contains the file or field responsible; discard that UI context. The demo treats any such failure as an application startup failure.

```json
{
  "fonts": {
    "myfont22": {"path": "../../external/duskgpu/assets/AvQest.ttf", "fontsize": 22},
    "myfont18": {"path": "../../external/duskgpu/assets/AvQest.ttf", "fontsize": 18, "generateGlyphs": true}
  },
  "defaultFont": "myfont22",
  "sprites": {
    "skin": {"definition": "window_skin.json", "animation": "idle"}
  },
  "styles": {
    "window": {
      "background": {
        "type": "nine_slice", "sprite": "skin",
        "slice": [16, 16, 16, 16], "dest": [24, 24, 24, 24]
      }
    },
    "button": {"font": "myfont22", "normal": [0.2, 0.2, 0.3, 1], "hover": [0.3, 0.4, 0.5, 1]}
  },
  "initial_view": "menu",
  "views": [{
    "id": "menu", "name": "MainMenu", "children": [{
      "id": "open", "type": "button", "text": "Open", "action": 11,
      "style": "button", "layer": "inner",
      "placement": {"x": 0, "y": 0, "width": 120, "height": 40,
                    "align_x": "center", "align_y": "center"}
    }]
  }]
}
```

Every child has a unique `id`, `type`, and `placement`. Types are `container`, `button`, `label`, `input`, `combo`, and `image`. The optional layer is `inner` by default or `outer`. Placement supports `visible` and `enabled` booleans and `start`, `center`, or `end` alignment on each axis. Containers own nested `children` and support `style`, `margins` (`top,bottom,left,right`), `scrollable`, `resizable`, `draggable`, `follow_parent_resize`, `drag_region`, `size_limits`, and `hit_background`. Styles accept RGBA arrays for `normal`, `hover`, `pressed`, `focused`, `disabled`, and `text`; backgrounds support `solid`, `texture`, and `nine_slice`. A `label` may use a style's text color or its own `color`. An `image` names a sprite resource. A combo has `items` and optional `visible_lines` (default 5). Views, containers, buttons, combos, and inputs accept an unsigned `action` number. Click, value change, submit, focus, and close-request events carry the emitting component's action number. Inputs also accept `placeholder` and initial `text`.

The `fonts` object maps names to a font file `path` and positive `fontsize`. Set `generateGlyphs: true` on the font used for inputs and text that changes at runtime. DuskGPU currently has one active glyph atlas, so only one font may set that flag. `defaultFont` chooses the fallback for static captions; when omitted, the loader chooses the first named font without `generateGlyphs`. A style's `font` applies to its text controls, and a button, label, combo, or input can override it with its own `font` name. Input fonts must refer to the glyph font. Static labels, button captions, and combo items are rasterized using their selected font; labels changed with `setLabelText` use the glyph atlas. Pass `document.defaultFont` to `prepareStaticText` after loading.

An optional `scenarios` array on a child limits it to matching `JsonLoadOptions::scenario` values. The loader checks fields and references in skipped components as well. The demo uses this to keep its five examples in one [demo.json](../assets/ui/demo.json). Its windows are defined in JSON with `placement.visible: false`; action handlers show or hide them by named element ID.

## Geometry and ownership

The active view's root fills the logical viewport. A nested container uses its placement width and height; `setContainerSize` updates both the container and its placement. `setFollowParentResize(container, true)` makes a nested container grow or shrink by the change in its parent's available width and height. Its initial size is the baseline when it is attached or the option is enabled. Inner children follow the parent's content area; outer children follow its outer area. Size limits still apply. Disabling the option keeps the current size, and an explicit size or placement change starts a new baseline. In JSON, set `"follow_parent_resize": true` on the child container. Inner children align within the content rectangle, move with scrolling, and clip to content. Outer children align within the outer rectangle, render after inner children, and keep the ancestor clip. Offsets use leading or trailing edges; Center ignores the offset. Layout is absolute and uses floating point logical coordinates. Submission scales geometry and scissor rectangles to the target pixel dimensions. DuskGPU's glyph atlas remains at its chosen font pixel size, so choose a font size appropriate for the target display density.

Each component can be attached once. An element owns its attached component. Removing an element cascades through nested containers and their controls. A view owns its root and is destroyed with it. Unattached components are owned by the context until context destruction; attach them promptly. An attached root cannot be destroyed directly; use `destroyView`. Each container has separate ordered buffers of 16 inner and 16 outer elements. `add` returns `Error::Capacity` on overflow. No child is dropped silently.

Content extents include negative child coordinates. Scroll offsets range from the negative minimum coordinate to the positive overflow, and nested wheel events propagate to ancestors when a child reaches a limit. Scrollable containers show a vertical scrollbar on the right side of their content area when content overflows; its thumb reflects the visible portion and current scroll position. Empty intersections draw and hit nothing. A background only participates in hit testing after `setHitBackground(id, true)`.

Interactive resize works on edges and corners within six logical pixels. `setSizeLimits` sets constraints; `setContainerSize` works whether or not interactive resizing is enabled. `setDraggable(id, true)` lets a container move when its drag handle is pressed. By default, the handle spans the top margin, or the first 32 logical pixels when the top margin is zero. `setDragRegion(id, {x, y, width, height})` defines a region relative to the outer rectangle; zero width fills the remaining width and zero height selects the default height. Resize grips take precedence over dragging, while buttons and other interactive controls in the handle keep their click behavior. Dragging preserves Start and End alignment; a centered axis becomes Start so it can move freely. The context caches layout until geometry, visibility, or scroll changes. Style and text changes only rebuild visual commands. `forceLayout()` provides a full traversal for comparison or debugging. `layoutPasses()` exposes the traversal count.

When `processEvent` receives the SDL window, hovering a resize grip selects an SDL3 system cursor: horizontal or vertical arrows for edges and diagonal arrows for corners. The normal cursor is restored when the pointer leaves the grip or window outside an active resize, the active view changes, or resizing ends away from a grip. `resizeCursorAt(x, y)` returns the system cursor shape for a logical point without changing the cursor. The UI context owns its cached system cursors and should be destroyed before SDL video shuts down.

## Input and event lifetime

Mouse clicks use capture on press and emit `Click` only when release hits the same element. Tab and Shift+Tab traverse enabled visible controls. Enter and Space activate focused buttons and combos. Inputs receive SDL text input separately from keydown, support UTF-8 cursor movement, selection, deletion, IME composition, and submit on Enter. `drainEvents()` returns and clears queued value, focus, click, submit, and close requests. Event source identifiers are snapshots; validate the component handle before reading live state after removal. Switching views preserves their component state and clears interaction capture/focus.

Inputs scroll their text horizontally to keep the caret visible when the value exceeds the field width. Moving the caret back through the text scrolls toward the start; deleting text or resizing the field clamps the scroll offset.

`setButtonEnabled(button, false)` disables a button before or after placement. A disabled button stays visible and blocks clicks behind it, but emits no `Click` event and is skipped by keyboard focus. Disabling a focused or pressed button clears that interaction. Its solid background and text are converted to grayscale; texture and nine slice backgrounds use DuskGPU's positioned `drawBlackAndWhite` call. `setEnabled(element, false)` also grays a button, while retaining the existing element behavior of passing pointer hits through to elements behind it.

Create a combo with `createCombo(items, actionId, visibleLines)`. The third argument defaults to 5 and sets the maximum number of rows shown below the control. Clicking the combo opens an options box; clicking an option selects it and emits `ValueChanged` when the selection changes. The popup draws above the view's other elements and can be scrolled with the mouse wheel when more choices exist than visible rows. Up and Down move the keyboard highlight, Enter or Space opens or confirms, and Escape closes the box. `combo(id)` exposes the current selected index. Clicking outside, switching views, or hiding the combo closes the box. Automatic stack and grid layout, modal layers, and batching are reserved for a later iteration. Command order and clipping take priority over batching. Immutable styles and texture resources can be shared; interactive component state cannot.

## Demos

Build with `cmake -S . -B build -G Ninja` and `cmake --build build`. Run from any working directory; asset and shader paths are compiled into the demos. The targets are `duskui_basic_window`, `duskui_scrollable_inventory`, `duskui_multiple_views`, `duskui_alignment_gallery`, and `duskui_input_demo`. The default `duskui_demo` runs BasicWindow. The demos require a working SDL3 GPU backend. The window demos open their example window from the centered MainMenu button; the top-left Gameplay button switches views, and the top-right Main Menu button returns. Gameplay's Open Components Window button opens a draggable, resizable example with a container, buttons, labels, an input, a combo, and an image. Run core and DuskGPU tests with `ctest --test-dir build --output-on-failure`.

Gameplay's Open Scroll Window button opens a second draggable, resizable window with twelve labeled entries and repeated copies of the gameplay image. Scroll the window's content with the mouse wheel; its title and close button stay fixed. Image positions vary each time the window is opened.

Configure with `-DCMAKE_BUILD_TYPE=Debug` to define `SHOW_DEBUG_OUTLINES` for DuskUI. Containers then show a red outline around their inner content area, and draggable containers show a green outline around their drag handle. Release builds omit the outline drawing code.
