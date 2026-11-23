#define SDL_MAIN_USE_CALLBACKS 1
#include "views.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <duskui/ui_json.hpp>
#include <memory>
#include <random>
#include <string>
#include <vector>

#ifndef DUSKUI_SCENARIO
#define DUSKUI_SCENARIO 0
#endif
#ifndef DUSKUI_ASSET_ROOT
#define DUSKUI_ASSET_ROOT "."
#endif
#ifndef DUSKUI_SPRITE_ROOT
#define DUSKUI_SPRITE_ROOT "."
#endif

namespace {
using namespace dusk;
using namespace dusk::ui;
struct App {
  GraphicsContext gpu;
  UIContext ui;
  JsonDocument document;
  demo::DemoViews views;
  Uint64 lastAnimationTick = 0;
  std::mt19937 random{std::random_device{}()};
  std::vector<std::pair<ElementId, Placement>> scrollImages;

  bool init() {
    if (!gpu.init(1000, 700,
                  std::string(DUSKUI_ASSET_ROOT) + "/external/duskgpu/shaders"))
      return false;
    auto &renderer = gpu.renderer();
    ui.setViewport(1000, 700);
    JsonLoadOptions options;
    options.renderer = &renderer;
    options.spriteDirectory = DUSKUI_SPRITE_ROOT;
    auto loaded = loadUIJson(
        ui, std::string(DUSKUI_ASSET_ROOT) + "/assets/ui/demo.json", options);
    if (!loaded) {
      SDL_Log("Failed to load UI: %s", loaded.error.c_str());
      return false;
    }
    document = std::move(loaded.document);
    try {
      views = demo::buildViews(ui, document, DUSKUI_SCENARIO);
    } catch (const std::exception &error) {
      SDL_Log("Failed to mount UI: %s", error.what());
      return false;
    }
    if (DUSKUI_SCENARIO == 4) {
      auto &textures = renderer.textures();
      textures.load("duskui-input-demo-icon",
                    std::string(DUSKUI_ASSET_ROOT) + "/assets/icon.webp");
      auto textureId = textures.findId("duskui-input-demo-icon");
      if (!textureId || !textures.execute()) {
        SDL_Log("Failed to load input demo icon");
        return false;
      }
      const auto &texture = textures.access(*textureId);
      auto icon = ui.createResource(*textureId,
                                    {0, 0, float(texture.getWidth()),
                                     float(texture.getHeight())});
      if (!ui.setButtonIcon(views.buttons.at("icon_button"), icon))
        return false;
    }
    for (const auto &[name, id] : views.elements)
      if (name.starts_with("scroll_image_") && ui.element(id))
        scrollImages.emplace_back(id, ui.element(id)->placement);
    return true;
  }

  ElementId element(const char *name) const {
    auto it = views.elements.find(name);
    return it == views.elements.end() ? ElementId{} : it->second;
  }
  void show(const char *name, bool visible) {
    if (auto id = element(name); id.valid())
      ui.setVisible(id, visible);
  }
  void randomizeScrollImages() {
    std::uniform_int_distribution<int> horizontal(-10, 10);
    std::uniform_int_distribution<int> vertical(0, 18);
    std::uniform_int_distribution<int> visible(0, 1);
    for (const auto &[id, base] : scrollImages) {
      auto place = base;
      place.x += float(horizontal(random));
      place.y += float(vertical(random));
      ui.setPlacement(id, place);
      ui.setVisible(id, base.visible || visible(random));
    }
  }
  void events() {
    for (const auto &event : ui.drainEvents()) {
      if (event.type == UIEventType::Click) {
        switch (event.actionId) {
        case 1:
          show(DUSKUI_SCENARIO == 1 ? "inventory_window" : "basic_window",
               false);
          break;
        case 10:
          ui.changeView(views.views.at("game"));
          break;
        case 11:
          show(DUSKUI_SCENARIO == 1 ? "inventory_window" : "basic_window",
               true);
          break;
        case 12:
          ui.changeView(views.views.at("menu"));
          break;
        case 13:
          show("components_window", true);
          break;
        case 14:
          show("components_window", false);
          break;
        case 15:
          ui.setLabelText(views.labels.at("button_status"), "Button: clicked!");
          break;
        case 18:
          randomizeScrollImages();
          show("scroll_window", true);
          break;
        case 19:
          show("scroll_window", false);
          break;
        default:
          SDL_Log("Action %u", event.actionId);
          break;
        }
      } else if (event.type == UIEventType::ValueChanged) {
        if (event.actionId == 45 && event.source.type == ComponentType::Checkbox) {
          auto *checkbox = ui.checkbox({event.source.index, event.source.generation});
          auto label = views.labels.find("checkbox_status");
          if (checkbox && label != views.labels.end())
            ui.setLabelText(label->second, checkbox->checked
                                              ? "Checkbox: checked"
                                              : "Checkbox: unchecked");
        }
        SDL_Log("Value changed: action %u", event.actionId);
      } else if (event.type == UIEventType::Submit) {
        SDL_Log("Submitted: action %u", event.actionId);
      }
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
  if (event->type == SDL_EVENT_WINDOW_RESIZED)
    app.ui.setViewport(float(event->window.data1), float(event->window.data2));
  app.ui.processEvent(
      *event, app.gpu.getDevice().getWindow(app.gpu.windowId()).pointer());
  app.events();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppIterate(void *state) {
  auto &app = *static_cast<App *>(state);
  const Uint64 now = SDL_GetTicks();
  app.ui.update(app.lastAnimationTick
                    ? float(now - app.lastAnimationTick) / 1000.f
                    : 0.f);
  app.lastAnimationTick = now;
  app.ui.prepareStaticText(app.gpu.renderer(),
                           app.gpu.getDevice().getWindow(app.gpu.windowId()),
                           app.document.defaultFont);
  auto frame = app.gpu.renderer().begin();
  if (!frame)
    return SDL_APP_CONTINUE;
  auto &target = frame->getSwapchainTarget();
  target.clear().color(Color(.035f, .045f, .06f, 1)).beginPass();
  app.ui.buildRenderCommands();
  app.ui.submitRenderCommands(app.gpu.renderer(), *frame, target,
                              app.gpu.renderer().textures());
  target.endPass();
  if (!app.gpu.renderer().render(*frame))
    return SDL_APP_FAILURE;
  app.events();
  return SDL_APP_CONTINUE;
}
void SDL_AppQuit(void *state, SDL_AppResult) {
  delete static_cast<App *>(state);
}
