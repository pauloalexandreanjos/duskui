# DuskUI

DuskUI is a C++20 game UI library built on [DuskGPU](https://github.com/pauloalexandreanjos/duskgpu) and SDL3 GPU. It provides code-defined views, containers, controls, layout, input handling, clipping, scrolling, and ordered render commands. Your application owns the SDL window, event loop, renderer, and GPU resource lifetime; `dusk::ui::UIContext` owns UI state.

## Features

- Views with nested containers, inner and outer children, absolute placement, alignment, margins, clipping, scrolling, and resizing.
- Buttons, checkboxes, labels, single-line inputs, multiline textboxes, combos, and non-interactive images.
- Mouse, keyboard, focus, drag and resize input, context menus, and hints.
- Solid, sprite, and nine-slice styles, including button state variants and HSV filters.
- JSON loading for fonts, sprites, and styles, with views and placements constructed in C++.
- Ordered render commands submitted through DuskGPU.

## Requirements

- A C++20 compiler, CMake 3.21 or newer, Ninja, and Git.
- A bootstrapped [vcpkg](https://github.com/microsoft/vcpkg) checkout with `VCPKG_ROOT` set to its path.
- The DuskGPU checkout in `external/duskgpu`.
- `glslc` on `PATH` for shader compilation and a working SDL3 GPU backend for rendering.

The pinned root `vcpkg.json` supplies SDL3 (with Vulkan support), SDL3_image
(PNG, JPEG, and WebP), SDL3_ttf, and FFmpeg. GoogleTest is installed when
`BUILD_TESTING=ON` for DuskGPU's tests. The root configuration reuses DuskGPU's
SDL overlay for Wayland decorations on Linux.

Set up the checkouts once:

```sh
git clone https://github.com/pauloalexandreanjos/duskgpu.git external/duskgpu
git clone https://github.com/microsoft/vcpkg.git "$HOME/vcpkg"
"$HOME/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$HOME/vcpkg"
```

Skip a clone if that checkout already exists. On Windows, use
`bootstrap-vcpkg.bat`, set `VCPKG_ROOT`, and run CMake in a shell with the C++
compiler available. Linux also needs native build tools and window/audio
headers; see DuskGPU's [native prerequisites](https://github.com/pauloalexandreanjos/duskgpu#requirements).
For Wayland decorations, install libdecor development files and a runtime
plugin (`libdecor-0-dev libdecor-0-plugin-1-cairo` on Debian/Ubuntu).

## Build

From the repository root:

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg
```

Configuration installs the manifest dependencies automatically. This builds the
static library, demos, style creator, and tests in `build/vcpkg`. Use
`vcpkg-release` for Release builds in `build/vcpkg-release`; existing `build/`
caches can stay in place.

Disable tests and GoogleTest with `-DBUILD_TESTING=OFF`. Disable the demos with
`-DDUSKUI_BUILD_DEMOS=OFF`, or the editor with
`-DDUSKUI_BUILD_STYLE_CREATOR=OFF` during configuration.

For an application using DuskUI as a subdirectory, configure the host with the
vcpkg toolchain, copy this repository's manifest dependencies into the host's
`vcpkg.json`, and register `path/to/duskui/external/duskgpu/vcpkg/ports` in its
`vcpkg-configuration.json` `overlay-ports` list. vcpkg only installs the top-level
manifest. Add `gtest` if the host enables `BUILD_TESTING`. Demos, the editor, and
tests default to off in subdirectory builds; an existing `BUILD_TESTING` setting
is respected. Link the public target:

```cmake
add_subdirectory(path/to/duskui)
target_link_libraries(my_game PRIVATE DuskUI::UI)
```

## Integration sketch

```cpp
#include <duskui/ui.hpp>

dusk::ui::UIContext ui;
auto view = ui.createView("MainMenu");
auto root = ui.rootContainer(view);
auto button = ui.createButton("Start", 1);
auto placed = ui.addButton(root, button, dusk::ui::Layer::Inner,
                           {0, 0, 160, 48,
                            dusk::ui::Alignment::Center,
                            dusk::ui::Alignment::Center});
if (!placed) {
  throw std::runtime_error("Could not attach Start button");
}
ui.changeView(view);

// In the SDL event loop:
ui.processEvent(event, sdlWindow);
for (const auto& action : ui.drainEvents()) {
  // Handle action.actionId and action.type in the game.
}

// Before rendering a frame:
ui.setViewport(logicalWidth, logicalHeight);
ui.update(deltaSeconds);
ui.buildRenderCommands();
ui.submitRenderCommands(renderer, frame, target, renderer.textures());
```

Text that needs preparing must be cached with `prepareStaticText` before opening the GPU render pass. `loadUIJson` requires a fresh context if loading fails because a failed load may leave partial resources. Keep renderer-owned fonts, textures, and sprites alive while UI resources refer to them. The complete event and render flow is in [UI_API.md](docs/UI_API.md).

## Demos and tools

The demo targets need a working SDL3 GPU backend. Run them from the repository root:

```sh
./build/vcpkg/duskui_demo
./build/vcpkg/duskui_scrollable_inventory
./build/vcpkg/duskui_multiple_views
./build/vcpkg/duskui_alignment_gallery
./build/vcpkg/duskui_input_demo
```

`duskui_demo` and `duskui_basic_window` show the basic window scenario. The other demos cover scrollable inventory, multiple views, alignment, and text input. The visual style editor can be launched with:

```sh
./build/vcpkg/duskui_style_creator [path/to/ui-resource.json]
```

See [UI_STYLE_CREATOR.md](docs/UI_STYLE_CREATOR.md) for its workflow.

## Tests

```sh
ctest --preset vcpkg
```

Core checks run without a GPU display. DuskUI's GPU integration checks skip when
no backend is available. For GPU checks on headless Linux, use
`xvfb-run -a ctest --preset vcpkg` with a Vulkan driver installed.

## Documentation

- [API and integration](docs/UI_API.md)
- [JSON resource schema](docs/UI_SCHEMA.md)
- [Style creator](docs/UI_STYLE_CREATOR.md)
- [Implementation plan and design notes](docs/DuskUI_Implementation_Plan.md)
