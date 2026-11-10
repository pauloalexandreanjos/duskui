# DuskUI — Agent Implementation Plan

## 1. Mission

Implement **DuskUI**, a C++ game-oriented UI library backed by the existing **DuskGPU** rendering API (itself based on SDL3 GPU). Follow **Data-Oriented Design (DOD)**: avoid inheritance and virtual dispatch; store each component type in `std::vector<T>` using **Array of Structures (AoS)**; reference persistent objects exclusively through validated, typed, generational handles. Do not store persistent pointers or references to vector elements.

Build an operational library, tests, and runnable demos. Prefer small, independently testable systems and integration with the repository's existing conventions. **Inspect the actual DuskGPU API before implementing its adapter; never invent renderer methods.**

## 2. Non-negotiable requirements

1. C++20 (or the project's existing supported standard if different), RAII, deterministic behavior, no component inheritance hierarchy.
2. Typed handles for views, containers, elements, buttons, labels, inputs, combos, styles, and resources. Handle validity must check index, generation, and occupied slot.
3. AoS storage (`std::vector<View>`, `std::vector<Container>`, etc.). A generic pool template is acceptable; do not transform component storage into SoA.
4. UI hierarchy: a view owns a root container; containers can contain containers; each placed element has exactly one parent container. No cycles.
5. Separate **element placement** from **component data**. Each container stores ordered `ElementId` handles in separate `innerElements` and `outerElements` buffers, initially with inline capacities of 16 each. Track counts and report overflow clearly; do not silently drop entries.
6. Inner elements align to the content rect, participate in scrolling, and are clipped. Outer elements align to the outer rect, do not scroll with the parent, and render after inner elements. Outer elements still respect inherited ancestor clipping.
7. Container defaults: `resizable=false`, `scrollable=false`, no background. Margins are four integers: top, bottom, left, right. Style is independent from geometry and layout.
8. `Alignment::{Start, Center, End}` on both axes. `Center` ignores that axis's offset; `Start` uses offset from the leading edge; `End` uses offset inward from the trailing edge.
9. Render via DuskGPU using a renderer adapter and an ordered command buffer; support solid colors, sprites/textures, nine-slice, and text. Respect draw order and transparency.
10. Provide a mouse/keyboard event pipeline, hit testing, focus, UI event queue, scroll, and optional interactive resizing.
11. Dirty flags and cached computed geometry should prevent unnecessary layout work; prioritize correctness first and benchmark before optimizing.
12. Support multiple registered views and `changeView(viewId)`, preserving inactive views' state.

## 3. Core architecture

```text
Application / Game
    |  SDL events, view switching, UI events
    v
UIContext
    +-- Component pools: View, Container, Element, Button, Label, Input, Combo
    +-- Style and resource handles
    +-- LayoutSystem + computed geometry cache
    +-- ScrollSystem
    +-- InputSystem + HitTesting + FocusSystem
    +-- Ordered UICommandBuffer
    +-- DuskGPU renderer adapter
             |
             v
       Existing DuskGPU / SDL3 GPU
```

Keep system logic in free functions or stateless/stateful systems that operate on pool data, not virtual component methods.

### 3.1 Typed generational handles

```cpp
template<class Tag>
struct Handle {
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;
    [[nodiscard]] bool valid() const { return index != UINT32_MAX; }
    bool operator==(const Handle&) const = default;
};

struct ViewTag {}; struct ContainerTag {}; struct ElementTag {};
struct ButtonTag {}; struct LabelTag {}; struct InputTag {};
struct ComboTag {}; struct StyleTag {};
using ViewId = Handle<ViewTag>;
using ContainerId = Handle<ContainerTag>;
using ElementId = Handle<ElementTag>;
using ButtonId = Handle<ButtonTag>;
using LabelId = Handle<LabelTag>;
using InputId = Handle<InputTag>;
using ComboId = Handle<ComboTag>;
using StyleId = Handle<StyleTag>;
```

Implement `ComponentPool<T, Tag>` with `std::vector<T> components`, generation/occupancy metadata, and a free-slot list. API: `create`, `tryGet`, `contains`, `destroy`, `size`. Deletion increments generation; reuse vacant slots without shifting live indices. Define generation wraparound policy. `tryGet` returns a **short-lived** pointer; never retain it across pool mutation. Keep destruction/iteration rules explicit. If the pool supports non-default-constructible or expensive objects, adjust its slot strategy while retaining AoS semantics and stable handle indices.

### 3.2 Elements and component references

```cpp
enum class ComponentType : uint8_t { Container, Button, Combo, Label, Input };
enum class Alignment : uint8_t { Start, Center, End };

struct ComponentRef {
    ComponentType type{};
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;
};

struct Element {
    ComponentRef component;
    ContainerId parent;
    Alignment alignX = Alignment::Start;
    Alignment alignY = Alignment::Start;
    float x = 0, y = 0;
    float width = 0, height = 0;
    bool visible = true;
    bool enabled = true;
};
```

`ComponentRef` is a tagged, generation-checked reference into the correct typed pool. Provide safe helpers to construct and resolve it; do not rely on raw index alone. Keep component-specific state in typed structs (e.g., button pressed/hovered/action ID, label text resource, input cursor/selection). Define explicit ownership: a component instance may be attached to one element unless sharing is deliberately implemented; styles and immutable assets may be shared. Do not accidentally share interactive state.

### 3.3 Views and containers

```cpp
constexpr size_t INNER_BUFFER_SIZE = 16;
constexpr size_t OUTER_BUFFER_SIZE = 16;
struct Insets { int32_t top=0, bottom=0, left=0, right=0; };
struct Rect { float x=0, y=0, width=0, height=0; };

struct Container {
    std::array<ElementId, INNER_BUFFER_SIZE> innerElements{};
    std::array<ElementId, OUTER_BUFFER_SIZE> outerElements{};
    uint16_t innerCount = 0, outerCount = 0;
    Insets margins{};
    float width=0, height=0;
    float minWidth=0, minHeight=0;
    float maxWidth=0, maxHeight=0; // 0 means unbounded
    bool resizable=false, scrollable=false;
    StyleId style{};
    float scrollX=0, scrollY=0;
};

struct View {
    ContainerId rootContainer;
    std::string name;
    bool enabled = true;
};
```

The root container is the coordinate root of a view; define how its bounds map to the logical viewport. A nested container is placed via an `Element` referencing a `ContainerId`; never use recursive ownership or raw pointers. Validate that attaching a child cannot create cycles or multiple parents. Preserve insertion order; render inner elements first, outer elements second. For the first version, return an explicit capacity error at 16 children per buffer; optionally implement an overflow extension later, without breaking ordering or handles. Define whether destruction cascades (recommended for owned subtrees) and test all cases.

## 4. Geometry and layout specification

### 4.1 Rectangles

- **Outer rect**: container's full position and size, including its visual background/border.
- **Content rect**: `x = outer.x + margins.left`, `y = outer.y + margins.top`, `width = max(0, outer.width - margins.left - margins.right)`, `height = max(0, outer.height - margins.top - margins.bottom)`.
- **Content bounds**: union of children's unscrolled layout rectangles; account for potentially negative positions and nested content.
- Margin values are layout insets, **not** automatically inferred from the texture or nine-slice border.

### 4.2 Alignment algorithm

```cpp
float resolveAxis(float origin, float available, float size,
                  float offset, Alignment align) {
    switch (align) {
        case Alignment::Start:  return origin + offset;
        case Alignment::Center: return origin + (available - size) * 0.5f;
        case Alignment::End:    return origin + available - size - offset;
    }
    return origin;
}
```

Use the parent **content rect** for inner children, and the parent **outer rect** for outer children. `Center` ignores the corresponding offset. Example: parent outer origin `(10,10)`, margins left=15 and top=20, inner child offsets `(5,5)` with Start/Start -> absolute `(30,35)`.

### 4.3 Layout modes

Implement `LayoutMode::Absolute` first and make it the default. Architect the layout system to allow future `HorizontalStack`, `VerticalStack`, and `Grid` strategies without inheritance. Automatic layout modes must have documented spacing, sizing, and alignment rules; do not invent complex flex behavior in the MVP. Absolute placement is the authoritative MVP behavior.

### 4.4 Resize behavior

`resizable=false` prevents **interactive** user resizing only; programmatic `setContainerSize` still works. When `resizable=true`, support edges and corners, dragging, and min/max size constraints. Resizing updates outer/content rects, descendants' anchored positions, content bounds, scroll limits, and visual geometry. Handle zero-size containers and shrinking below combined margins gracefully.

### 4.5 Scrolling

For a scrollable container, compute content extents and clamp scroll offsets to the scrollable range. Apply `-scrollX/-scrollY` to **inner descendants only**; outer children remain stationary. Use the content rect as the clipping viewport. Support mouse wheel, including nested scrollable containers; define event propagation when the hovered child cannot scroll farther. Scrolling should update computed screen positions/clips without remeasuring unchanged intrinsic geometry. Treat negative content coordinates explicitly (normalized content origin or min/max extents), rather than assuming content begins at zero.

### 4.6 Clipping and coordinate systems

Maintain a hierarchical clip stack. Effective inner clip is the intersection of ancestor clip and current content rect. Outer children do not inherit their own parent's content clip, but **do** inherit ancestor clips. Empty intersections produce no draw or input hits. Use DuskGPU's existing scissor support or implement it via `SDL_SetGPUScissor` in the adapter if appropriate. Convert logical coordinates to target pixel coordinates consistently; handle HiDPI and render-target dimensions. Hit testing must use the same final transforms and clips as rendering.

## 5. Styling

Separate `ContainerStyle` and component styles from layout geometry. Support:

```cpp
enum class BackgroundType : uint8_t { None, SolidColor, Texture, NineSlice };
struct NineSlice {
    TextureId texture; // use the actual DuskGPU resource-handle type
    uint16_t left=0, right=0, top=0, bottom=0;
};
struct ContainerStyle {
    BackgroundType backgroundType = BackgroundType::None;
    Color backgroundColor{};   // adapt to existing DuskGPU color type
    TextureId backgroundTexture{};
    NineSliceId nineSlice{};
};
```

These resource names are conceptual: reuse real DuskGPU IDs and APIs after inspecting the repository. Nine-slice source cut sizes and destination border sizes should be independently configurable; define behavior when the target becomes smaller than total borders. Support reusable styles referenced by `StyleId`; changes to shared styles invalidate affected visuals. Interactive component styles should support normal, hovered, pressed, focused, disabled states. Default container style renders nothing.

## 6. Rendering integration

Implement an ordered UI command stream, with variants/payloads for `PushClip`, `PopClip`, `DrawRect`, `DrawSprite`, `DrawNineSlice`, and `DrawText`. Commands must carry resolved destination geometry, visual resources, and required state. A discriminated union or `std::variant` is acceptable. Maintain clip stack correctness across nested containers. Draw each container's background before its children; then inner children in insertion order, followed by outer children in insertion order. For nested containers, recursively emit their background/children in place, while guarding against invalid cycles.

Use the project's existing fixed-text cache and/or glyph-atlas APIs when available. Static labels should reuse fixed text resources; editable input should use glyph-based text rendering. Do not create or destroy GPU textures every frame for unchanged text. Respect alpha conventions (straight vs premultiplied), render-target format, and the project's pipeline/blend configuration.

Batch **only adjacent compatible draw commands** where safe; never reorder overlapping transparent UI elements, clips, or style-state transitions. Keep command building and GPU submission separate so the layout and event systems can be unit tested without a GPU.

## 7. Input, interaction, and event queue

Input stages: SDL events -> input normalization -> topmost hit testing -> state/focus/capture updates -> queued UI events -> game consumption. Hit test in reverse visual order: outer children before inner children, and reverse insertion order within each buffer. Respect visibility, enabled state, ancestor clipping, and modal layers. A parent background may be a hit target only when explicitly configured.

Implement mouse hover, press/release, click (only when release semantics match capture policy), wheel scrolling, drag-resize, keyboard focus, and text input. Keep hovered, focused, and captured element handles in the context, validating them on removal/view changes. Define keyboard navigation and ESC/Enter handling for dialogs. Support SDL text-input/IME lifecycle for editable inputs; do not conflate keydown events with Unicode text input.

```cpp
enum class UIEventType : uint8_t {
    Click, ValueChanged, FocusGained, FocusLost, Submit, CloseRequested
};
struct UIEvent {
    UIEventType type;
    ComponentRef source;
    uint32_t actionId = 0;
};
```

Use an event queue instead of storing per-component callbacks. Provide deterministic `pollEvents()`/`drainEvents()` semantics, including whether events remain valid after component removal (recommend snapshot identifiers and validate on consumption). The application decides how to respond to actions such as closing a window or confirming a selection.

## 8. Views and lifecycle

Expose `createView(name)`, `changeView(ViewId)`, `activeView()`, and view destruction. Switching views must not destroy inactive views or reset their component state. Default to one active view in MVP; design interfaces so a future view/overlay stack can support HUDs, modal dialogs, and pause menus. A gameplay view may contain many independent nested windows/containers. Make visibility independent from existence. Clearly define how root sizing follows the logical viewport.

## 9. Dirty state and cached layout

Use typed dirty flags (`Layout`, `Visual`, `Input`) and cache resolved element rects, effective clips, and scroll/content bounds. Layout changes invalidate the affected subtree and, when intrinsic sizes affect a parent, the necessary ancestors. Color/style-only changes should not force a layout pass. Hover and pressed state should invalidate visuals only. Scrolling changes screen transforms/clips and hit-test geometry, but should not remeasure unchanged local layout. Implement a correctness-first full traversal fallback for debugging and compare results against incremental updates in tests.

## 10. Suggested public API (illustrative; adapt to repo conventions)

```cpp
UIContext ui(renderer);
ViewId mainMenu = ui.createView("MainMenu");
ViewId gameplay = ui.createView("Gameplay");
ContainerId root = ui.rootContainer(mainMenu);
ContainerId window = ui.createContainer({.width=640, .height=480});
ElementId windowPlacement = ui.addInnerContainer(root, window,
    {.x=10, .y=10, .alignX=Alignment::Start, .alignY=Alignment::Start});
ui.setMargins(window, {.top=40, .bottom=56, .left=16, .right=16});
ui.setScrollable(window, true);
ui.setResizable(window, true);
// Add content as inner children, fixed window controls as outer children.
ui.changeView(mainMenu);

// Frame loop:
ui.processEvents(events);
ui.update(deltaTime);
ui.buildRenderCommands();
ui.submitRenderCommands(renderer);
for (const UIEvent& event : ui.drainEvents()) { /* application actions */ }
```

Avoid making `UIContext` own the GPU device unless the existing renderer requires that. Prefer explicit dependencies, lifetime contracts, and no global singleton.

## 11. Repository organization

```text
DuskUI/
  include/DuskUI/
    UIContext.hpp Handles.hpp View.hpp Element.hpp Container.hpp
    Components.hpp Styles.hpp Events.hpp
  src/
    core/UIContext.cpp ComponentPool.hpp
    layout/LayoutSystem.cpp Alignment.cpp ScrollSystem.cpp
    input/InputSystem.cpp HitTesting.cpp FocusSystem.cpp
    rendering/UICommandBuffer.cpp DuskGPURenderer.cpp
    components/ButtonSystem.cpp InputSystem.cpp ComboSystem.cpp
  tests/
    HandleTests.cpp LayoutTests.cpp ContainerTests.cpp
    ScrollTests.cpp InputTests.cpp RenderCommandTests.cpp
  examples/
    BasicWindow.cpp ScrollableInventory.cpp MultipleViews.cpp
```

Fit this layout to the existing CMake project. Export a usable CMake target and public include directories. Add tests with the project's existing test framework (Google Test if already configured). Do not require a running GPU for core unit tests.

## 12. Delivery phases and acceptance criteria

### Phase 1 — Storage, handles, and hierarchy

- Implement generational component pools and typed handles.
- Implement views, containers, elements, parent-child links, inner/outer insertion and removal, capacity errors, cycle checks, and destruction semantics.
- **Accept:** stale handles fail safely; reallocations do not break handles; deletion/reuse works; 17th insertion returns a documented failure; nested containers cannot create cycles; view switches preserve state.

### Phase 2 — Layout, clipping, scroll, resize

- Implement absolute alignment, margins, computed rect caches, hierarchical clips, content extents, scrolling, and resize geometry.
- **Accept:** `(10,10)` parent with left=15/top=20 and Start/Start child at `(5,5)` resolves to `(30,35)`; Center ignores offset; End anchors inward from far edge; inner scrolls and clips while outer remains fixed; nested clips intersect correctly; zero/negative available extents are safe.

### Phase 3 — Rendering and styles

- Integrate the actual DuskGPU API, command buffer, solids, textures, nine-slice, text, style states, and clipping.
- **Accept:** draw order matches insertion order; outer controls appear above inner content; transparent sprites blend correctly; resizing nine-slice retains intended borders; unchanged text resources are reused.

### Phase 4 — Interaction

- Implement hit testing, hover, click, focus, event queue, wheel scroll, interactive resizing, and basic button/label behavior.
- **Accept:** overlapping elements target the topmost eligible component; clipped/hidden items do not receive input; clicking a close control emits an event; nested scroll works; mouse capture is cleared safely on destruction/view switch.

### Phase 5 — Advanced controls and optimization

- Add input and combo components, keyboard/IME behavior, modal support as needed, optional stack/grid layout strategies, dirty propagation, and adjacent-command batching.
- **Accept:** editable text supports cursor and selection; disabled components cannot be activated; incremental layout matches full recomputation; performance tests show no unexpected per-frame allocations in stable interfaces.

## 13. Required demo scenarios

1. **BasicWindow**: nine-slice resizable window with a top bar and close button anchored top-right, plus bottom-right Confirm and Cancel buttons as outer elements.
2. **ScrollableInventory**: inner grid/list of items taller than the content rect; scroll wheel reveals hidden items without moving fixed outer controls; nested clipping works.
3. **MultipleViews**: MainMenu and Gameplay views; `changeView` switches between them and preserves state; gameplay view includes several independent containers/HUD elements.
4. **AlignmentGallery**: all nine Start/Center/End X/Y combinations; resizing parent demonstrates anchor behavior.
5. **InputDemo** (Phase 5): focus, text input, caret, selection, and keyboard interaction.

## 14. Test matrix

Cover at least:

- Handle creation, reuse, invalid index, stale generation, destruction, and vector growth.
- Inner/outer insertion order, capacity overflow, removal, nested ownership, cycle rejection, cascading deletion.
- Nine alignment combinations, negative offsets, zero dimensions, oversized children, resize constraints.
- Nested clipping, offscreen elements, scroll clamping, scroll bounds with negative coordinates, nested wheel propagation.
- Topmost hit testing, disabled/hidden components, pointer capture, focus transitions, view switching.
- Render command order, balanced clip stack, correct style selection, alpha compositing integration.
- Dirty flags and cached geometry equivalence to full layout traversal.

## 15. Implementation workflow for the coding agent

1. **Audit the repository first:** identify actual DuskGPU texture, text, nine-slice, render pass, scissor, and resource-handle APIs; inspect CMake, SDL event handling, existing conventions, and tests.
2. **Present a concise integration map** describing which existing APIs will be reused and any missing capabilities. Do not rewrite DuskGPU unless necessary; isolate gaps behind an adapter.
3. **Implement in phases**, compile and run unit tests after each phase, and keep commits/changes logically separated.
4. **Prefer explicit result/error types** for invalid handles, capacity limits, and illegal hierarchy operations; never rely on undefined behavior.
5. **Document trade-offs:** fixed child capacity vs overflow, AoS access locality, generational handle lifetime, coordinate conventions, view ownership, and scissor state.
6. **Do not silently replace requirements:** no inheritance-based widget tree, no persistent vector-element pointers, no SoA conversion, no implicit auto-layout in MVP.
7. **Deliver:** compilable source, CMake integration, tests, demos, public API documentation, and a short report of completed functionality, known limitations, and performance observations.

## 16. Definition of done

DuskUI is ready for its first production iteration when the `BasicWindow`, `ScrollableInventory`, `MultipleViews`, and `AlignmentGallery` demos compile and run using DuskGPU; the hierarchy is handle-safe; layout, clipping, scrolling, and interactive controls behave as specified; automated tests pass; and no essential feature depends on a polymorphic component inheritance tree.

**Priority rule:** correct hierarchy, ordering, geometry, and input semantics before premature optimization. Maintain a data-oriented design throughout.
