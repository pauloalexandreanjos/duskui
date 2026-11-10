#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <duskui/ui.hpp>
#include <memory>
#include <string>

#ifndef DUSKUI_SCENARIO
#define DUSKUI_SCENARIO 0
#endif
#ifndef DUSKUI_ASSET_ROOT
#define DUSKUI_ASSET_ROOT "."
#endif
namespace {
using namespace dusk;
using namespace dusk::ui;
struct App {
  GraphicsContext gpu;
  UIContext ui;
  ViewId menu{}, game{};
  ElementId windowPlacement{};
  ResourceId skin{};
  bool init() {
    if (!gpu.init(1000, 700,
                  std::string(DUSKUI_ASSET_ROOT) + "/external/duskgpu/shaders"))
      return false;
    auto &renderer = gpu.renderer();
    auto font = renderer.texts().loadFont(
        "ui",
        std::string(DUSKUI_ASSET_ROOT) +
            "/external/duskgpu/assets/AvQest.ttf",
        22);
    if (font == INVALID_FONT || !renderer.texts().createAtlas(font))
      return false;
    renderer.textures().load("skin", std::string(DUSKUI_ASSET_ROOT) +
                                         "/assets/window_skin.png");
    if (!renderer.textures().execute())
      return false;
    auto tex = renderer.textures().getId("skin");
    if (tex != INVALID_TEXTURE_ID)
      skin = ui.createResource(tex, {});
    ui.setViewport(1000, 700);
    menu = ui.createView("MainMenu");
    game = ui.createView("Gameplay");
    if (DUSKUI_SCENARIO == 2)
      setupMultiple();
    else if (DUSKUI_SCENARIO == 3)
      setupGallery();
    else if (DUSKUI_SCENARIO == 4)
      setupInput();
    else if (!setupWindow(DUSKUI_SCENARIO == 1))
      return false;
    ui.changeView(menu);
    return true;
  }
  StyleId windowStyle() {
    Style s;
    s.backgroundType =
        skin.valid() ? BackgroundType::NineSlice : BackgroundType::SolidColor;
    s.backgroundColor = Color(.09f, .11f, .14f, 1);
    s.nineSlice = {skin, 16, 16, 16, 16, 24, 24, 24, 24};
    return ui.createStyle(s);
  }
  StyleId panelStyle(Color color) {
    Style s;
    s.backgroundType = BackgroundType::SolidColor;
    s.backgroundColor = color;
    return ui.createStyle(s);
  }
  void label(ContainerId c, std::string text, float x, float y, float w = 300,
             float h = 28, Layer l = Layer::Inner) {
    ui.addLabel(c, ui.createLabel(std::move(text)), l, {x, y, w, h});
  }
  void button(ContainerId c, std::string text, uint32_t action, float x,
              float y, float w = 110, float h = 34, Layer l = Layer::Outer,
              Alignment ax = Alignment::Start,
              Alignment ay = Alignment::Start) {
    ui.addButton(c, ui.createButton(std::move(text), action), l,
                 {x, y, w, h, ax, ay});
  }
  bool setupWindow(bool scroll) {
    auto root = ui.rootContainer(menu);
    auto win = ui.createContainer(650, 470);
    auto placement = ui.addInnerContainer(root, win, {90, 65, 650, 470});
    if (!placement) {
      SDL_Log("Failed to place demo window");
      return false;
    }
    windowPlacement = placement.value;
    ui.setContainerStyle(win, windowStyle());
    ui.setMargins(win, {58, 60, 26, 26});
    ui.setResizable(win, true);
    ui.setDraggable(win, true);
    ui.setDragRegion(win, {0, 0, 0, 58});
    ui.setScrollable(win, scroll);
    label(win, scroll ? "Scrollable Inventory" : "Basic Window", 26, 18, 350,
          30, Layer::Outer);
    button(win, "X", 1, 18, 14, 42, 36, Layer::Outer, Alignment::End);
    button(win, "Confirm", 2, 142, 14, 120, 36, Layer::Outer, Alignment::End,
           Alignment::End);
    button(win, "Cancel", 3, 16, 14, 110, 36, Layer::Outer, Alignment::End,
           Alignment::End);
    if (scroll) {
      for (int i = 0; i < 24; ++i) {
        auto item = ui.createContainer(170, 48);
        ui.setContainerStyle(
            item, panelStyle(Color(.12f + (i % 3) * .04f, .18f, .22f, 1)));
        ui.addInnerContainer(
            win, item, {float((i % 3) * 190), float((i / 3) * 62), 170, 48});
        label(item, "Item " + std::to_string(i + 1), 12, 10, 140, 24);
      }
    } else {
      label(win, "Drag the top bar to move; drag an edge to resize.", 20, 24,
            470);
      label(win, "Outer controls stay anchored to the border.", 20, 62, 460);
      auto disabled = ui.createButton("Disabled", 4);
      Style disabledStyle;
      disabledStyle.normal = Color(.75f, .22f, .15f, 1);
      disabledStyle.text = Color(.9f, .75f, .2f, 1);
      ui.setButtonStyle(disabled, ui.createStyle(disabledStyle));
      ui.setButtonEnabled(disabled, false);
      ui.addButton(win, disabled, Layer::Inner, {20, 110, 140, 36});
    }
    return true;
  }
  void setupMultiple() {
    auto root = ui.rootContainer(menu);
    label(root, "Main Menu - press Start", 80, 70, 600, 40);
    button(root, "Start", 10, 80, 140, 150, 48, Layer::Inner);
    auto gameplay = ui.rootContainer(game);
    label(gameplay, "Gameplay - press M to return", 30, 25, 600, 40);
    for (int i = 0; i < 3; ++i) {
      auto panel = ui.createContainer(230, 180);
      ui.setContainerStyle(panel,
                           panelStyle(Color(.12f, .16f + .04f * i, .22f, 1)));
      ui.addInnerContainer(gameplay, panel, {50.f + i * 260, 100, 230, 180});
      label(panel, "HUD panel " + std::to_string(i + 1), 15, 20, 180, 25);
      button(panel, "Action", 20 + i, 15, 70, 110, 36, Layer::Inner);
    }
  }
  void setupGallery() {
    auto root = ui.rootContainer(menu);
    auto panel = ui.createContainer(600, 420);
    ui.addInnerContainer(root, panel, {130, 90, 600, 420});
    ui.setContainerStyle(panel, panelStyle(Color(.12f, .15f, .20f, 1)));
    ui.setResizable(panel, true);
    const char *names[] = {"Start", "Center", "End"};
    for (int y = 0; y < 3; ++y)
      for (int x = 0; x < 3; ++x) {
        auto ax = static_cast<Alignment>(x), ay = static_cast<Alignment>(y);
        auto text = std::string(names[x]) + " / " + names[y];
        button(panel, text, 100 + y * 3 + x, 12, 12, 155, 35, Layer::Inner, ax,
               ay);
      }
  }
  void setupInput() {
    auto root = ui.rootContainer(menu);
    label(root, "Input Demo - click the field and type", 80, 70, 700, 36);
    ui.addInput(root, ui.createInput("Type here"), Layer::Inner,
                {80, 140, 380, 44});
    auto combo = ui.createCombo({"First", "Second", "Third"}, 40);
    ui.addCombo(root, combo, Layer::Inner, {80, 215, 210, 42});
    button(root, "Submit", 41, 80, 285, 130, 42, Layer::Inner);
  }
  void events() {
    for (auto &e : ui.drainEvents()) {
      if (e.type == UIEventType::Click) {
        if (e.actionId == 1) {
          if (windowPlacement.valid() && ui.remove(windowPlacement))
            windowPlacement = {};
        } else if (e.actionId == 10)
          ui.changeView(game);
        else
          SDL_Log("Action %u", e.actionId);
      } else if (e.type == UIEventType::ValueChanged)
        SDL_Log("Value changed");
    }
  }
};
} // namespace
SDL_AppResult SDL_AppInit(void **state, int, char **) {
  auto app = std::make_unique<App>();
  if (!app->init())
    return SDL_APP_FAILURE;
  *state = app.release();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppEvent(void *state, SDL_Event *event) {
  auto &app = *static_cast<App *>(state);
  if (event->type == SDL_EVENT_QUIT)
    return SDL_APP_SUCCESS;
  if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_M &&
      DUSKUI_SCENARIO == 2) {
    app.ui.changeView(app.menu);
    return SDL_APP_CONTINUE;
  }
  if (event->type == SDL_EVENT_WINDOW_RESIZED) {
    app.ui.setViewport(float(event->window.data1), float(event->window.data2));
  }
  app.ui.processEvent(
      *event, app.gpu.getDevice().getWindow(app.gpu.windowId()).pointer());
  app.events();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppIterate(void *state) {
  auto &app = *static_cast<App *>(state);
  auto frame = app.gpu.renderer().begin();
  if (!frame)
    return SDL_APP_CONTINUE;
  auto &target = frame->getSwapchainTarget();
  target.clear().color(Color(.035f, .045f, .06f, 1)).beginPass();
  app.ui.buildRenderCommands();
  app.ui.submitRenderCommands(app.gpu.renderer(), *frame, target,
                              app.gpu.renderer().textures());
  target.endPass();

  if (!app.gpu.renderer().render(*frame)) {
    return SDL_APP_FAILURE;
  }

  app.events();

  return SDL_APP_CONTINUE;
}
void SDL_AppQuit(void *state, SDL_AppResult) {
  delete static_cast<App *>(state);
}
