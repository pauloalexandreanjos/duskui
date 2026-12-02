# DuskUI agent guide

## Project and sources of truth

DuskUI is a C++20 game UI library built on DuskGPU and SDL3 GPU. The public CMake target is `DuskUI::UI` (`duskui_ui`). Applications own the renderer, SDL window, event loop, and GPU resource lifetime; `dusk::ui::UIContext` owns UI state.

Read the relevant docs before changing behavior:

- `docs/DuskUI_Implementation_Plan.md` describes the design goals and invariants. Its API sketches and phased tasks are historical guidance, not a claim that every detail matches the current implementation.
- `docs/UI_API.md` documents integration, ownership, layout, input, and demos.
- `docs/UI_SCHEMA.md` documents UI resource JSON. JSON defines fonts, sprites, and styles; views and placements are built in C++.
- `docs/UI_STYLE_CREATOR.md` describes the style creator's workflow.

For current behavior, check the public headers, implementation, and tests. If a doc disagrees with code, resolve the discrepancy deliberately and update the doc when touching that area. In particular, `include/duskui/ui.hpp` currently sets both child buffer capacities to **32**, while older docs say 16. The JSON loader also accepts named sprite variants for button states; older schema text describes only color states.

## Repository map

- `include/duskui/ui.hpp`: public handles, component types, `UIContext`, rendering commands, and constants.
- `include/duskui/ui_json.hpp`: JSON load API and resource lookup results.
- `src/ui.cpp`: hierarchy, layout, clipping, scrolling, input, command generation, and DuskGPU submission.
- `src/ui_json.cpp`, `src/json_value.*`: resource validation, loading, parsing, and serialization.
- `src/demo/`: example view construction and SDL application loop.
- `src/style_creator/sdl_main.cpp`: visual resource editor; `assets/ui/style_creator_theme.json` is its theme.
- `assets/ui/` and `assets/sprites/`: sample resource files and sprite definitions.
- `tests/ui_tests.cpp`: core and JSON tests; `external/duskgpu/` is a separate, ignored DuskGPU checkout.

## Design and implementation rules

- Preserve data-oriented storage: typed generational handles and AoS component pools. Do not add a polymorphic widget tree or retain pointers/references to pool elements across mutations. Validate handles before use.
- Each view owns a root container. Each attached component has one placement; removing a placement cascades through owned children. Reject cycles and report capacity errors instead of dropping elements.
- Keep inner and outer child ordering distinct. Inner children align to the content rect, scroll, and clip to content. Outer children align to the outer rect, stay fixed under their parent's scroll, render after inner children, and still obey ancestor clips. Hit testing must match the final visual order and clips.
- Layout uses logical coordinates and absolute placement. `Alignment::Center` ignores its axis offset; `End` offsets inward from the trailing edge. Keep render-target scaling and scissor conversion consistent.
- Separate layout, input, and visual invalidation. Keep cached geometry correct when visibility, scrolling, resizing, or styles change. Preserve view state on view switches while clearing transient interaction state.
- Build ordered render commands before GPU submission. Inspect actual DuskGPU APIs under `external/duskgpu/` before changing renderer calls. Preserve transparent draw order and avoid per-frame recreation of unchanged text textures.
- `loadUIJson` may leave partial resources on failure; callers should discard that context. When changing resource fields, update the loader, style creator, sample JSON, schema doc, and focused tests as applicable. Font and sprite paths are relative to the UI JSON file unless the documented sprite directory override is supplied.
- Keep user changes outside the task intact. Avoid editing the DuskGPU checkout unless the task requires a renderer change.

## Build and verification

Set `VCPKG_ROOT` to a bootstrapped vcpkg checkout and keep DuskGPU in
`external/duskgpu`. The root manifest pins its dependencies and the vcpkg
configuration reuses DuskGPU's SDL overlay. See `README.md` for native
prerequisites. Use `vcpkg-release` for Release builds.

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg
ctest --preset vcpkg
```

`tests/ui_tests.cpp` uses assertions. Its core checks can run without a GPU display; GPU integration checks skip when no backend is available. The SDL demos and `build/vcpkg/duskui_style_creator` need a working SDL3 GPU backend for visual checks. Demo targets include `duskui_demo`, `duskui_basic_window`, `duskui_scrollable_inventory`, `duskui_multiple_views`, `duskui_alignment_gallery`, and `duskui_input_demo`. For a focused change, build the affected target and run the relevant core tests; use the full build and CTest run for integration changes. Report any checks that could not run.
