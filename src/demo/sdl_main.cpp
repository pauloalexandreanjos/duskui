#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <duskui/ui.hpp>
#include <memory>
#include <random>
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
  ElementId windowPlacement{}, gameplayWindowPlacement{},
      scrollWindowPlacement{};
  LabelId gameplayButtonStatus{};
  ResourceId skin{}, gameplayImageResource{};
  StyleId buttonStyle{};
  FontId fontId = INVALID_FONT;
  bool init() {
    if (!gpu.init(1000, 700,
                  std::string(DUSKUI_ASSET_ROOT) + "/external/duskgpu/shaders"))
      return false;
    auto &renderer = gpu.renderer();
    fontId = renderer.texts().loadFont(
        "ui",
        std::string(DUSKUI_ASSET_ROOT) + "/external/duskgpu/assets/AvQest.ttf",
        22);
    if (fontId == INVALID_FONT || !renderer.texts().createAtlas(fontId))
      return false;
    renderer.textures().load("skin", std::string(DUSKUI_ASSET_ROOT) +
                                         "/assets/window_skin.png");
    if (DUSKUI_SCENARIO <= 2)
      renderer.textures().load("gameplay-image",
                               std::string(DUSKUI_ASSET_ROOT) +
                                   "/assets/image.png");
    if (!renderer.textures().execute())
      return false;
    auto tex = renderer.textures().getId("skin");
    if (tex != INVALID_TEXTURE_ID)
      skin = ui.createResource(tex, {});
    ui.setViewport(1000, 700);
    menu = ui.createView("MainMenu");
    game = ui.createView("Gameplay");
    Style buttons;
    buttons.normal = Color(.18f, .23f, .32f, 1);
    buttons.hover = Color(.34f, .50f, .72f, 1);
    buttons.pressed = Color(.12f, .30f, .48f, 1);
    buttons.focused = Color(.25f, .38f, .55f, 1);
    buttonStyle = ui.createStyle(buttons);
    if (DUSKUI_SCENARIO == 3)
      setupGallery();
    else if (DUSKUI_SCENARIO == 4)
      setupInput();
    else {
      setupNavigation();
      if (DUSKUI_SCENARIO == 2)
        setupGameplayPanels();
      auto image = renderer.textures().findId("gameplay-image");
      if (!image || !setupGameplayImage(*image)) {
        SDL_Log("Failed to place gameplay image");
        return false;
      }
    }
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
    auto id = ui.createButton(std::move(text), action);
    ui.setButtonStyle(id, buttonStyle);
    ui.addButton(c, id, l, {x, y, w, h, ax, ay});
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
  void setupNavigation() {
    auto root = ui.rootContainer(menu);
    button(root, "Open Example Window", 11, 0, 0, 250, 52, Layer::Inner,
           Alignment::Center, Alignment::Center);
    button(root, "Gameplay", 10, 16, 16, 150, 44, Layer::Outer);
    auto gameplay = ui.rootContainer(game);
    label(gameplay, "Gameplay", 30, 25, 300, 40);
    button(gameplay, "Open Components Window", 13, 200, 16, 300, 44,
           Layer::Outer);
    button(gameplay, "Open Scroll Window", 18, 520, 16, 250, 44,
           Layer::Outer);
    button(gameplay, "Main Menu", 12, 16, 16, 150, 44, Layer::Outer,
           Alignment::End);
  }
  bool setupGameplayWindow() {
    auto win = ui.createContainer(700, 500);
    auto placement = ui.addInnerContainer(
        ui.rootContainer(game), win,
        {0, 0, 700, 500, Alignment::Center, Alignment::Center});
    if (!placement) {
      SDL_Log("Failed to place components window");
      return false;
    }
    gameplayWindowPlacement = placement.value;
    ui.setContainerStyle(win, windowStyle());
    ui.setMargins(win, {54, 20, 20, 20});
    ui.setResizable(win, true);
    ui.setDraggable(win, true);
    ui.setDragRegion(win, {0, 0, 0, 54});
    label(win, "UI Components", 24, 14, 350, 30, Layer::Outer);
    button(win, "X", 14, 18, 10, 42, 34, Layer::Outer, Alignment::End);

    label(win, "Label: static text", 20, 18, 300);
    button(win, "Click me", 15, 20, 60, 130, 38, Layer::Inner);
    auto disabled = ui.createButton("Disabled", 16);
    ui.setButtonStyle(disabled, buttonStyle);
    ui.setButtonEnabled(disabled, false);
    ui.addButton(win, disabled, Layer::Inner, {166, 60, 130, 38});
    gameplayButtonStatus = ui.createLabel("Button: ready");
    ui.addLabel(win, gameplayButtonStatus, Layer::Inner, {310, 66, 260, 28});

    label(win, "Input", 20, 118, 200);
    ui.addInput(win, ui.createInput("Type here"), Layer::Inner,
                {20, 150, 290, 42});
    label(win, "Combo", 20, 211, 200);
    ui.addCombo(win,
                ui.createCombo({"First", "Second", "Third", "Fourth", "Fifth",
                                "Sixth", "Seventh"},
                               17, 4),
                Layer::Inner, {20, 243, 290, 42});

    label(win, "Image", 460, 18, 160);
    if (gameplayImageResource.valid())
      ui.addImage(win, ui.createImage(gameplayImageResource), Layer::Inner,
                  {470, 54, 107, 204});

    auto panel = ui.createContainer(620, 94);
    ui.setContainerStyle(panel, panelStyle(Color(.12f, .18f, .24f, 1)));
    ui.addInnerContainer(win, panel, {20, 310, 620, 94});
    label(panel, "Container: a nested panel", 16, 14, 400);
    label(panel, "Drag the title bar or resize the window at its edges.", 16,
          48, 560);
    return true;
  }
  bool setupScrollWindow() {
    if (!gameplayImageResource.valid())
      return false;
    auto win = ui.createContainer(720, 520);
    auto placement = ui.addInnerContainer(
        ui.rootContainer(game), win,
        {0, 0, 720, 520, Alignment::Center, Alignment::Center});
    if (!placement) {
      SDL_Log("Failed to place scroll window");
      return false;
    }
    scrollWindowPlacement = placement.value;
    ui.setContainerStyle(win, windowStyle());
    ui.setMargins(win, {56, 20, 24, 24});
    ui.setScrollable(win, true);
    ui.setResizable(win, true);
    ui.setDraggable(win, true);
    ui.setDragRegion(win, {0, 0, 0, 56});
    label(win, "Scrollable Gallery", 24, 14, 420, 30, Layer::Outer);
    button(win, "X", 19, 18, 10, 42, 34, Layer::Outer, Alignment::End);

    constexpr const char *notes[] = {
        "A long list of labels and images.",
        "Each picture uses the same texture resource.",
        "The image positions change when reopened.",
        "Use the wheel to explore the content below.",
        "The title bar stays in place while scrolling.",
        "Drag this window or resize it at an edge.",
    };
    std::mt19937 random{std::random_device{}()};
    std::uniform_int_distribution<int> horizontalShift(-10, 10);
    std::uniform_int_distribution<int> verticalPosition(24, 42);
    std::uniform_int_distribution<int> imageCount(1, 2);
    for (int i = 0; i < 12; ++i) {
      auto row = ui.createContainer(640, 174);
      ui.setContainerStyle(
          row, panelStyle(Color(.11f, .15f + .015f * (i % 3), .21f, 1)));
      ui.addInnerContainer(win, row, {16, 16.f + i * 190.f, 640, 174});
      label(row, "Gallery entry " + std::to_string(i + 1), 20, 18, 390, 30);
      label(row, notes[i % 6], 20, 61, 405, 30);
      label(row, "Scroll down for the next entry.", 20, 105, 390, 30);
      for (int picture = 0, count = imageCount(random); picture < count;
           ++picture) {
        auto image = ui.createImage(gameplayImageResource);
        ui.addImage(row, image, Layer::Inner,
                    {float(440 + picture * 86 + horizontalShift(random)),
                     float(verticalPosition(random)), 60, 114});
      }
    }
    return true;
  }
  void setupGameplayPanels() {
    auto gameplay = ui.rootContainer(game);
    for (int i = 0; i < 3; ++i) {
      auto panel = ui.createContainer(230, 180);
      ui.setContainerStyle(panel,
                           panelStyle(Color(.12f, .16f + .04f * i, .22f, 1)));
      ui.addInnerContainer(gameplay, panel, {50.f + i * 260, 100, 230, 180});
      label(panel, "HUD panel " + std::to_string(i + 1), 15, 20, 180, 25);
      button(panel, "Action", 20 + i, 15, 70, 110, 36, Layer::Inner);
    }
  }
  bool setupGameplayImage(TextureId textureId) {
    auto &texture = gpu.renderer().textures().access(textureId);
    float width = float(texture.getWidth());
    float height = float(texture.getHeight());
    gameplayImageResource = ui.createResource(textureId, {});
    auto image = ui.createImage(gameplayImageResource);
    return bool(ui.addImage(
        ui.rootContainer(game), image, Layer::Inner,
        {0, 0, width, height, Alignment::Center, Alignment::Center}));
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
    auto combo = ui.createCombo({"First", "Second", "Third", "Fourth", "Fifth",
                                 "Sixth", "Seventh"},
                                40);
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
        else if (e.actionId == 11) {
          if (!windowPlacement.valid())
            setupWindow(DUSKUI_SCENARIO == 1);
        } else if (e.actionId == 12)
          ui.changeView(menu);
        else if (e.actionId == 13) {
          if (!gameplayWindowPlacement.valid())
            setupGameplayWindow();
        } else if (e.actionId == 14) {
          if (gameplayWindowPlacement.valid() &&
              ui.remove(gameplayWindowPlacement)) {
            gameplayWindowPlacement = {};
            gameplayButtonStatus = {};
          }
        } else if (e.actionId == 15)
          ui.setLabelText(gameplayButtonStatus, "Button: clicked!");
        else if (e.actionId == 18) {
          if (!scrollWindowPlacement.valid())
            setupScrollWindow();
        } else if (e.actionId == 19) {
          if (scrollWindowPlacement.valid() && ui.remove(scrollWindowPlacement))
            scrollWindowPlacement = {};
        } else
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
  app.ui.prepareStaticText(app.gpu.renderer(),
                           app.gpu.getDevice().getWindow(app.gpu.windowId()),
                           app.fontId);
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
