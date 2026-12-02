#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_main.h>
#include <duskui/ui_json.hpp>
#include "json_value.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef DUSKUI_ASSET_ROOT
#define DUSKUI_ASSET_ROOT "."
#endif
#ifndef DUSKUI_SPRITE_ROOT
#define DUSKUI_SPRITE_ROOT "."
#endif

namespace {
using namespace dusk;
using namespace dusk::ui;
using dusk::ui::detail::JsonParser;
using dusk::ui::detail::JsonValue;
namespace fs = std::filesystem;

constexpr std::array<const char *, 9> categories{
    "button", "checkbox", "window", "container", "label", "input", "combo", "image", "scrollbar"};
constexpr int width = 1280, height = 800;
constexpr uint32_t openAction = 1, browseAction = 2, saveAction = 3,
                   backAction = 4, newAction = 5, fontsAction = 6,
                   modalConfirm = 7, modalCancel = 8, previousAction = 9,
                   nextAction = 10, applyFontAction = 11, newFontAction = 12,
                   deleteFontAction = 13, spritesAction = 14,
                   applySpriteAction = 15, newSpriteAction = 16,
                   deleteSpriteAction = 17, fontPreviousAction = 18,
                   fontNextAction = 19, spritePreviousAction = 20,
                   spriteNextAction = 21, newProjectAction = 22,
                   browseSpriteAction = 23, browseFontAction = 24,
                   pickerCancelAction = 25, confirmSaveAction = 26,
                   cancelSaveAction = 27;
constexpr uint32_t styleActionBase = 1000, propertyActionBase = 2000,
                   typeAction = 3000, spriteAction = 3001, fontAction = 3002,
                   categoryAction = 3003, indicatorSpriteAction = 3004,
                   glyphAction = 3005,
                   defaultFontAction = 3006, stateSpriteActionBase = 3010,
                   fontListActionBase = 4000,
                   spriteListActionBase = 5000;

JsonValue value(std::string s) { return JsonValue{std::move(s)}; }
JsonValue value(const char *s) { return JsonValue{std::string(s)}; }
JsonValue value(double n) { return JsonValue{n}; }
JsonValue value(bool b) { return JsonValue{b}; }
JsonValue::Object &object(JsonValue &v) { return *v.object(); }
const JsonValue::Object &object(const JsonValue &v) { return *v.object(); }
std::string string(const JsonValue::Object &o, std::string_view key,
                   std::string fallback = {}) {
  auto it = o.find(std::string(key));
  return it != o.end() && it->second.string() ? *it->second.string() : fallback;
}
double number(const JsonValue::Object &o, std::string_view key, double fallback = 0) {
  auto it = o.find(std::string(key));
  return it != o.end() && it->second.number() ? *it->second.number() : fallback;
}
JsonValue rgba(float r, float g, float b, float a) {
  return JsonValue{JsonValue::Array{value(double(r)), value(double(g)),
                                    value(double(b)), value(double(a))}};
}
Color color(const JsonValue &v, Color fallback = Color::white()) {
  auto *a = v.array();
  if (!a || a->size() != 4) return fallback;
  for (auto &c : *a) if (!c.number()) return fallback;
  return Color(float(*(*a)[0].number()), float(*(*a)[1].number()),
               float(*(*a)[2].number()), float(*(*a)[3].number()));
}
std::string numeric(double n) {
  std::ostringstream out;
  out << n;
  return out.str();
}
std::optional<double> parseNumber(std::string_view s) {
  double n = 0;
  auto result = std::from_chars(s.data(), s.data() + s.size(), n);
  if (result.ec != std::errc{} || result.ptr != s.data() + s.size() ||
      !std::isfinite(n)) return {};
  return n;
}
std::vector<std::string> sortedKeys(const JsonValue::Object &o) {
  std::vector<std::string> names;
  for (auto &[k, v] : o) names.push_back(k);
  std::sort(names.begin(), names.end());
  return names;
}
struct Selection { std::string category, name; };
struct Property { std::string key; int index = -1; InputId input{}; };
enum class DialogKind { OpenProject, NewProject, SpriteDefinition, FontFile };
struct PickerChoice { std::string path; DialogKind kind; };
struct PickerState { std::mutex mutex; std::optional<PickerChoice> choice; };
struct DialogRequest { std::shared_ptr<PickerState> state; DialogKind kind; };
struct SpriteDefinitionInfo {
  std::string textureName;
  std::vector<std::string> animations;
};

struct App {
  GraphicsContext gpu;
  UIContext ui;
  FontId chromeFont = INVALID_FONT;
  ResourceId placeholder{}, builtinPlaceholder{};
  ResourceId sourcePreviewResource{}, sourcePreviewFor{};
  Rect sourcePreviewFrame{};
  ImageId sliceSourceImage{};
  float viewportWidth = width, viewportHeight = height;
  JsonDocument document;
  JsonDocument chromeTheme;
  JsonValue root{JsonValue::Object{}};
  fs::path path;
  ViewId picker{}, editor{};
  InputId pathInput{}, newNameInput{}, fontNameInput{}, fontPathInput{}, fontSizeInput{};
  InputId spriteNameInput{};
  ComboId spriteAnimationCombo{};
  fs::path spriteDraftPath;
  std::string spriteDraftName, spriteDraftAnimation;
  std::vector<std::string> spriteDraftAnimations;
  LabelId modalStatusLabel{};
  ComboId newCategoryCombo{}, typeCombo{}, spriteCombo{}, indicatorSpriteCombo{},
      fontCombo{}, glyphCombo{}, defaultFontCombo{};
  std::array<ComboId, 4> stateSpriteCombos{};
  std::array<size_t, 4> standardStateChoices{}, hsvStateChoices{};
  std::vector<Property> properties;
  ContainerId propertyGroup{};
  float propertyGroupY = 0;
  size_t propertyGroupCount = 0;
  std::vector<Selection> entries;
  std::vector<std::string> spriteOptions, fontOptions, listedFonts, listedSprites;
  Selection selected{};
  size_t page = 0;
  bool showNew = false, showFonts = false, showSprites = false,
       showSaveConfirmation = false,
       dirty = false, creatingFont = false, creatingSprite = false,
       quitRequested = false;
  std::string status, modalStatus, selectedFont, selectedSprite;
  size_t fontPage = 0, spritePage = 0;
  std::shared_ptr<PickerState> pickerState = std::make_shared<PickerState>();
  Uint64 lastTick = 0;
  StyleId dark{}, panel{}, field{}, overlay{}, dialogStyle{},
          buttonStyle{}, inputStyle{}, comboStyle{}, accent{},
          selectedStyle{}, red{}, sliceGuide{};

  void setViewport(float w, float h) {
    viewportWidth = std::max(0.f, w);
    viewportHeight = std::max(0.f, h);
    ui.setViewport(viewportWidth, viewportHeight);
  }

  static void dialogCallback(void *userdata, const char *const *files, int) {
    std::unique_ptr<DialogRequest> request(static_cast<DialogRequest *>(userdata));
    if (files && files[0]) {
      std::lock_guard lock(request->state->mutex);
      request->state->choice = PickerChoice{files[0], request->kind};
    }
  }
  void browse() {
    static const SDL_DialogFileFilter filter[] = {{"UI JSON", "json"}};
    auto *request = new DialogRequest{pickerState, DialogKind::OpenProject};
    SDL_ShowOpenFileDialog(dialogCallback, request,
        gpu.getDevice().getWindow(gpu.windowId()).pointer(), filter, 1, nullptr, false);
  }
  void browseNewProject() {
    static const SDL_DialogFileFilter filter[] = {{"UI JSON", "json"}};
    auto *request = new DialogRequest{pickerState, DialogKind::NewProject};
    SDL_ShowSaveFileDialog(dialogCallback, request,
        gpu.getDevice().getWindow(gpu.windowId()).pointer(), filter, 1, nullptr);
  }
  void browseSpriteDefinition() {
    static const SDL_DialogFileFilter filter[] = {{"Sprite JSON", "json"}};
    auto *request = new DialogRequest{pickerState, DialogKind::SpriteDefinition};
    SDL_ShowOpenFileDialog(dialogCallback, request,
        gpu.getDevice().getWindow(gpu.windowId()).pointer(), filter, 1,
        DUSKUI_SPRITE_ROOT, false);
  }
  void browseFontFile() {
    static const SDL_DialogFileFilter filter[] = {{"Font files", "ttf;otf;ttc"}};
    fs::path directory = fs::path(DUSKUI_ASSET_ROOT) / "assets/fonts";
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec) { setModalStatus("Cannot create assets/fonts: " + ec.message()); return; }
    auto *request = new DialogRequest{pickerState, DialogKind::FontFile};
    SDL_ShowOpenFileDialog(dialogCallback, request,
        gpu.getDevice().getWindow(gpu.windowId()).pointer(), filter, 1,
        directory.string().c_str(), false);
  }
  ResourceId loadBuiltinPlaceholder() {
    if (builtinPlaceholder.valid()) return builtinPlaceholder;
    auto sprite = gpu.renderer().sprites().load("__style_creator_placeholder__",
        std::string(DUSKUI_SPRITE_ROOT) + "/gameplay_image.json",
        gpu.renderer().textures());
    if (sprite != INVALID_SPRITE_ID) {
      builtinPlaceholder = ui.createSpriteResource(
          gpu.renderer().sprites().access(sprite), "idle");
      // A previously loaded project may already own this texture.
      gpu.renderer().textures().execute();
    }
    return builtinPlaceholder;
  }
  Placement p(float x, float y, float w, float h) {
    return Placement{x, y, w, h, Alignment::Start, Alignment::Start, true, true};
  }
  ContainerId box(ContainerId parent, float x, float y, float w, float h,
                  StyleId style = {}) {
    auto id = ui.createContainer(w, h);
    if (style.valid()) ui.setContainerStyle(id, style);
    ui.addInnerContainer(parent, id, p(x, y, w, h));
    return id;
  }
  LabelId label(ContainerId parent, std::string text, float x, float y,
                float w, float h, Color c = Color::white()) {
    auto id = ui.createLabel(std::move(text));
    ui.setLabelFont(id, chromeFont);
    ui.setLabelColor(id, c);
    ui.addLabel(parent, id, Layer::Inner, p(x, y, w, h));
    return id;
  }
  void setModalStatus(std::string message) {
    modalStatus = std::move(message);
    if (ui.label(modalStatusLabel))
      ui.setLabelText(modalStatusLabel, modalStatus);
  }
  void button(ContainerId parent, std::string text, uint32_t action,
              float x, float y, float w, float h, StyleId style = {}) {
    auto id = ui.createButton(std::move(text), action);
    ui.setButtonFont(id, chromeFont);
    ui.setButtonStyle(id, style.valid() ? style : buttonStyle);
    ui.addButton(parent, id, Layer::Inner, p(x, y, w, h));
  }
  InputId input(ContainerId parent, std::string text, uint32_t action,
                float x, float y, float w, float h) {
    auto id = ui.createInput("", action);
    ui.setInputFont(id, chromeFont);
    ui.setInputStyle(id, inputStyle);
    ui.setInputText(id, std::move(text));
    ui.addInput(parent, id, Layer::Inner, p(x, y, w, h));
    return id;
  }
  ComboId combo(ContainerId parent, std::vector<std::string> items, uint32_t action,
                float x, float y, float w, float h) {
    if (items.empty()) items.push_back("(none)");
    auto id = ui.createCombo(std::move(items), action, 7);
    ui.setComboFont(id, chromeFont);
    ui.setComboStyle(id, comboStyle);
    ui.addCombo(parent, id, Layer::Inner, p(x, y, w, h));
    return id;
  }
  bool init() {
    if (!gpu.init(width, height, std::string(DUSKUI_ASSET_ROOT) +
                                   "/external/duskgpu/shaders")) return false;
    gpu.getDevice().getWindow(gpu.windowId())
                                   .setWindowTitle("DuskUI Style Creator");
    setViewport(width, height);
    auto theme = loadUIJson(ui, fs::path(DUSKUI_ASSET_ROOT) /
                            "assets/ui/style_creator_theme.json",
                            {.renderer = &gpu.renderer(),
                             .resourcePrefix = "__style_creator_theme__"});
    if (!theme) {
      SDL_Log("Cannot load style creator theme: %s", theme.error.c_str());
      return false;
    }
    chromeTheme = std::move(theme.document);
    chromeFont = chromeTheme.fonts.at("chrome");
    const auto &containers = chromeTheme.styles.at("container");
    const auto &buttons = chromeTheme.styles.at("button");
    dark = containers.at("background");
    panel = containers.at("panel");
    field = containers.at("stage");
    overlay = containers.at("overlay");
    dialogStyle = containers.at("dialog");
    sliceGuide = containers.at("sliceGuide");
    buttonStyle = buttons.at("standard");
    accent = buttons.at("accent");
    selectedStyle = buttons.at("selected");
    red = buttons.at("danger");
    inputStyle = chromeTheme.styles.at("input").at("field");
    comboStyle = chromeTheme.styles.at("combo").at("field");
    buildPicker();
    ui.changeView(picker);
    return true;
  }
  void buildPicker() {
    if (picker.valid()) ui.destroyView(picker);
    picker = ui.createView("Open or create UI file");
    auto rootBox = ui.rootContainer(picker);
    box(rootBox, 0, 0, width, height, dark);
    auto card = box(rootBox, 280, 190, 720, 420, panel);
    label(card, "DuskUI Style Creator", 36, 30, 640, 44);
    label(card, "Open a UI resource JSON file or create a new project", 36, 100, 640, 32);
    pathInput = input(card, path.empty() ? "" : path.string(), 0, 36, 150, 500, 44);
    button(card, "Browse...", browseAction, 546, 150, 140, 44, accent);
    button(card, "Open", openAction, 36, 220, 200, 48, accent);
    button(card, "New Project", newProjectAction, 252, 220, 220, 48, accent);
    button(card, "Cancel", pickerCancelAction, 486, 220, 200, 48);
    label(card, status, 36, 300, 650, 80, Color(.95f, .7f, .65f, 1));
  }
  void createProject(fs::path target) {
    std::error_code ec;
    if (target.extension().empty()) target += ".json";
    if (target.extension() != ".json") {
      status = "Choose a .json file for the new project";
      buildPicker();
      return;
    }
    target = fs::absolute(target, ec);
    if (ec) { status = ec.message(); buildPicker(); return; }
    if (fs::exists(target, ec)) {
      status = "File already exists: " + target.string();
      buildPicker();
      return;
    }
    if (ec) { status = ec.message(); buildPicker(); return; }
    {
      std::ofstream out(target, std::ios::binary);
      if (!out || !(out << "{\n  \"styles\": {}\n}\n") || !out.flush()) {
        out.close();
        fs::remove(target, ec);
        status = "Cannot create " + target.string();
        buildPicker();
        return;
      }
    }
    openFile(target);
  }
  bool openFile(fs::path target) {
    std::error_code ec;
    target = fs::absolute(target, ec);
    if (ec) { status = ec.message(); buildPicker(); return false; }
    std::ifstream stream(target, std::ios::binary);
    if (!stream) { status = "Cannot open " + target.string(); buildPicker(); return false; }
    std::string text((std::istreambuf_iterator<char>(stream)), {});
    JsonValue parsed;
    JsonParser parser(text);
    if (!parser.parse(parsed) || !parsed.object()) {
      status = "Invalid JSON: " + parser.error(); buildPicker(); return false;
    }
    JsonLoadOptions options;
    options.renderer = &gpu.renderer();
    static uint64_t loadSerial = 0;
    options.resourcePrefix = "__style_creator_document_" + std::to_string(++loadSerial) + "__";
    // UI JSON sprite definitions resolve relative to the file. The bundled
    // demo uses the source sprite directory.
    if (target == fs::path(DUSKUI_ASSET_ROOT) / "assets/ui/demo.json")
      options.spriteDirectory = DUSKUI_SPRITE_ROOT;
    auto loaded = loadUIJson(ui, target, options);
    if (!loaded) { status = loaded.error; buildPicker(); return false; }
    if (editor.valid()) ui.destroyView(editor);
    document = std::move(loaded.document);
    if (auto example = document.resources.find("gameplay");
        example != document.resources.end()) {
      placeholder = example->second;
    } else {
      placeholder = loadBuiltinPlaceholder();
    }
    root = std::move(parsed);
    path = std::move(target);
    dirty = false;
    showNew = showFonts = showSprites = showSaveConfirmation = false;
    selectedFont.clear();
    selectedSprite.clear();
    modalStatus.clear();
    fontPage = spritePage = 0;
    selected = {};
    page = 0;
    refreshEntries();
    if (!entries.empty()) selected = entries.front();
    status = "Loaded " + path.filename().string();
    buildEditor();
    ui.changeView(editor);
    return true;
  }
  JsonValue::Object &styles() {
    auto &r = object(root);
    auto it = r.find("styles");
    if (it == r.end()) it = r.emplace("styles", JsonValue{JsonValue::Object{}}).first;
    return object(it->second);
  }
  JsonValue::Object &fonts() {
    auto &r = object(root);
    auto it = r.find("fonts");
    if (it == r.end()) it = r.emplace("fonts", JsonValue{JsonValue::Object{}}).first;
    return object(it->second);
  }
  JsonValue::Object &sprites() {
    auto &r = object(root);
    auto it = r.find("sprites");
    if (it == r.end()) it = r.emplace("sprites", JsonValue{JsonValue::Object{}}).first;
    return object(it->second);
  }
  fs::path spriteDirectory() const {
    return path == fs::path(DUSKUI_ASSET_ROOT) / "assets/ui/demo.json"
               ? fs::path(DUSKUI_SPRITE_ROOT) : path.parent_path();
  }
  bool readSpriteDefinition(const fs::path &file, SpriteDefinitionInfo &info,
                            std::string &error) {
    std::ifstream source(file, std::ios::binary);
    if (!source) { error = "Sprite definition file not found"; return false; }
    std::string contents((std::istreambuf_iterator<char>(source)), {});
    JsonValue config;
    JsonParser parser(contents);
    if (!parser.parse(config) || !config.object()) {
      error = "Invalid sprite definition JSON";
      return false;
    }
    auto texture = config.object()->find("texture");
    info.textureName = texture != config.object()->end() && texture->second.object()
                           ? string(object(texture->second), "name") : std::string{};
    if (info.textureName.empty()) {
      error = "Sprite definition has no texture name";
      return false;
    }
    auto states = config.object()->find("states");
    if (states == config.object()->end() || !states->second.object() ||
        states->second.object()->empty()) {
      error = "Sprite definition has no animation states";
      return false;
    }
    info.animations = sortedKeys(object(states->second));
    return true;
  }
  void resetSpriteDraft() {
    spriteDraftPath.clear();
    spriteDraftName.clear();
    spriteDraftAnimation.clear();
    spriteDraftAnimations.clear();
  }
  void loadSpriteDraft() {
    resetSpriteDraft();
    if (creatingSprite) return;
    auto it = sprites().find(selectedSprite);
    if (it == sprites().end()) return;
    spriteDraftName = selectedSprite;
    spriteDraftPath = spriteDirectory() / string(object(it->second), "definition");
    spriteDraftAnimation = string(object(it->second), "animation");
    SpriteDefinitionInfo info;
    std::string error;
    if (readSpriteDefinition(spriteDraftPath, info, error))
      spriteDraftAnimations = std::move(info.animations);
    else setModalStatus(error);
  }
  void selectSpriteDefinition(fs::path source) {
    if (!showSprites) return;
    SpriteDefinitionInfo info;
    std::string error;
    if (!readSpriteDefinition(source, info, error)) {
      setModalStatus(error);
      return;
    }
    if (auto *name = ui.input(spriteNameInput)) spriteDraftName = name->text;
    if (auto *animation = ui.combo(spriteAnimationCombo);
        animation && !spriteDraftAnimations.empty())
      spriteDraftAnimation = animation->items[animation->selected];

    std::error_code ec;
    source = fs::canonical(source, ec);
    if (ec) { setModalStatus(ec.message()); return; }
    auto destinationDirectory = fs::path(DUSKUI_SPRITE_ROOT);
    fs::create_directories(destinationDirectory, ec);
    if (ec) { setModalStatus(ec.message()); return; }
    destinationDirectory = fs::canonical(destinationDirectory, ec);
    if (ec) { setModalStatus(ec.message()); return; }
    auto relativeToSprites = fs::relative(source, destinationDirectory, ec);
    bool inSprites = !ec && !relativeToSprites.empty() &&
                     !relativeToSprites.is_absolute() &&
                     relativeToSprites.begin()->string() != "..";
    bool copied = false;
    if (!inSprites) {
      auto destination = destinationDirectory / source.filename();
      for (int suffix = 2; fs::exists(destination); ++suffix) {
        std::ifstream original(source, std::ios::binary);
        std::ifstream existing(destination, std::ios::binary);
        if (std::equal(std::istreambuf_iterator<char>(original),
                       std::istreambuf_iterator<char>(),
                       std::istreambuf_iterator<char>(existing),
                       std::istreambuf_iterator<char>())) break;
        destination = destinationDirectory /
            (source.stem().string() + "_" + std::to_string(suffix) +
             source.extension().string());
      }
      if (!fs::exists(destination)) {
        fs::copy_file(source, destination, ec);
        if (ec) { setModalStatus("Cannot copy sprite definition: " + ec.message()); return; }
        copied = true;
      }
      source = std::move(destination);
    }
    spriteDraftPath = std::move(source);
    spriteDraftAnimations = std::move(info.animations);
    if (std::find(spriteDraftAnimations.begin(), spriteDraftAnimations.end(),
                  spriteDraftAnimation) == spriteDraftAnimations.end())
      spriteDraftAnimation = spriteDraftAnimations.front();
    if (spriteDraftName.empty()) spriteDraftName = info.textureName;
    setModalStatus(copied ? "Copied definition to assets/sprites" :
                            "Selected " + spriteDraftPath.filename().string());
    buildEditor();
  }
  void selectFontFile(fs::path source) {
    if (!showFonts) return;
    std::error_code ec;
    source = fs::canonical(source, ec);
    if (ec || !fs::is_regular_file(source)) {
      setModalStatus("Font file not found");
      return;
    }
    auto directory = fs::canonical(fs::path(DUSKUI_ASSET_ROOT) / "assets/fonts", ec);
    if (ec) { setModalStatus("Cannot open assets/fonts: " + ec.message()); return; }
    auto within = fs::relative(source, directory, ec);
    bool inFonts = !ec && !within.empty() && !within.is_absolute() &&
                   within.begin()->string() != "..";
    bool copied = false;
    if (!inFonts) {
      auto destination = directory / source.filename();
      for (int suffix = 2; fs::exists(destination); ++suffix) {
        std::error_code sizeError;
        auto sourceSize = fs::file_size(source, sizeError);
        auto destinationSize = fs::file_size(destination, sizeError);
        if (!sizeError && sourceSize == destinationSize) {
          std::ifstream original(source, std::ios::binary);
          std::ifstream existing(destination, std::ios::binary);
          if (std::equal(std::istreambuf_iterator<char>(original),
                         std::istreambuf_iterator<char>(),
                         std::istreambuf_iterator<char>(existing),
                         std::istreambuf_iterator<char>())) break;
        }
        destination = directory /
            (source.stem().string() + "_" + std::to_string(suffix) +
             source.extension().string());
      }
      if (!fs::exists(destination)) {
        fs::copy_file(source, destination, ec);
        if (ec) { setModalStatus("Cannot copy font: " + ec.message()); return; }
        copied = true;
      }
      source = std::move(destination);
    }
    auto relative = fs::relative(source, path.parent_path(), ec);
    ui.setInputText(fontPathInput, ec ? source.string() : relative.string());
    setModalStatus(copied ? "Copied font to assets/fonts" :
                            "Selected " + source.filename().string());
  }
  JsonValue::Object *selectedDefinition() {
    auto group = styles().find(selected.category);
    if (group == styles().end()) return nullptr;
    auto def = object(group->second).find(selected.name);
    return def == object(group->second).end() ? nullptr : def->second.object();
  }
  void refreshEntries() {
    entries.clear();
    auto &all = styles();
    for (auto category : categories) {
      auto group = all.find(category);
      if (group == all.end()) continue;
      for (auto &name : sortedKeys(object(group->second)))
        entries.push_back({category, name});
    }
  }
  std::string defaultFontName(bool glyph = false) {
    auto &r = object(root);
    if (glyph) {
      for (auto &[name, def] : fonts()) {
        auto &o = object(def);
        auto it = o.find("generateGlyphs");
        if (it != o.end() && it->second.boolean() && *it->second.boolean()) return name;
      }
    }
    auto it = r.find("defaultFont");
    if (it != r.end() && it->second.string()) return *it->second.string();
    auto names = sortedKeys(fonts());
    return names.empty() ? "" : names.front();
  }
  std::string ensureFont(bool glyph) {
    auto existing = defaultFontName(glyph);
    if (!existing.empty() && (!glyph || document.glyphFont != INVALID_FONT))
      return existing;
    std::string name = glyph ? "editable" : "body";
    for (int suffix = 2; fonts().contains(name); ++suffix)
      name = (glyph ? "editable" : "body") + std::to_string(suffix);
    fs::path source = fs::path(DUSKUI_ASSET_ROOT) / "external/duskgpu/assets/AvQest.ttf";
    std::error_code ec;
    auto relative = fs::relative(source, path.parent_path(), ec);
    fonts()[name] = JsonValue{JsonValue::Object{
        {"path", value(ec ? source.string() : relative.string())},
        {"fontsize", value(18.0)}, {"generateGlyphs", value(glyph)}}};
    document.fonts[name] = chromeFont;
    if (glyph) document.glyphFont = chromeFont;
    if (!object(root).contains("defaultFont")) {
      object(root)["defaultFont"] = value(name);
      document.defaultFont = chromeFont;
    }
    dirty = true;
    return name;
  }
  void makeStyle(const Selection &s) {
    auto group = styles().find(s.category);
    if (group == styles().end()) return;
    auto found = object(group->second).find(s.name);
    if (found == object(group->second).end()) return;
    auto *def = found->second.object();
    Style result;
    if (auto it = def->find("iconColors"); it != def->end() && it->second.object()) {
      result.iconColors.emplace();
      for (const auto &[name, destination] :
           {std::pair{"normal", &result.iconColors->normal},
            {"hover", &result.iconColors->hover}, {"pressed", &result.iconColors->pressed},
            {"focused", &result.iconColors->focused}, {"disabled", &result.iconColors->disabled}}) {
        auto found = object(it->second).find(name);
        if (found != object(it->second).end()) *destination = color(found->second);
      }
    }
    std::string type = string(*def, "type", "solid");
    if (type == "none") result.noBackground = true;
    else if (type == "solid") {
      result.backgroundType = BackgroundType::SolidColor;
      auto it = def->find("color");
      result.backgroundColor = it == def->end() ? Color::black() : color(it->second);
      result.normal = result.hover = result.pressed = result.focused = result.disabled = result.backgroundColor;
      if (auto states = def->find("states"); states != def->end() && states->second.object()) {
        for (auto [name, dest] : {std::pair{"normal", &result.normal},
             {"hover", &result.hover}, {"pressed", &result.pressed},
             {"focused", &result.focused}, {"disabled", &result.disabled}}) {
          auto it = object(states->second).find(name);
          if (it != object(states->second).end()) *dest = color(it->second);
        }
      }
    } else {
      auto resource = document.resources.find(string(*def, "sprite"));
      if (resource != document.resources.end()) {
        if (type == "sprite") {
          result.backgroundType = BackgroundType::Texture;
          result.resource = resource->second;
        } else if (type == "nine_slice") {
          result.backgroundType = BackgroundType::NineSlice;
          result.nineSlice.resource = resource->second;
          auto read = [&](std::string key, float *out) {
            auto it = def->find(key);
            if (it == def->end() || !it->second.array() || it->second.array()->size() != 4) return;
            for (int i = 0; i < 4; ++i) if (auto n = (*it->second.array())[i].number()) out[i] = float(*n);
          };
          float src[4]{}, dst[4]{};
          read("slice", src); read("dest", dst);
          result.nineSlice.left = src[0]; result.nineSlice.right = src[1];
          result.nineSlice.top = src[2]; result.nineSlice.bottom = src[3];
          result.nineSlice.destLeft = dst[0]; result.nineSlice.destRight = dst[1];
          result.nineSlice.destTop = dst[2]; result.nineSlice.destBottom = dst[3];
        }
        if (s.category == "button") {
          auto states = def->find("states");
          if (states != def->end() && states->second.object()) {
            auto readState = [&](const char *name, ResourceId &destination,
                                 std::optional<HSVFilter> &filter) {
              auto state = object(states->second).find(name);
              if (state == object(states->second).end()) return;
              if (state->second.object()) {
                const auto &values = object(state->second);
                filter = HSVFilter{float(number(values, "hueShift", 0)),
                                   float(number(values, "saturation", 1)),
                                   float(number(values, "brightness", 1))};
              } else if (state->second.string()) {
                auto sprite = document.resources.find(*state->second.string());
                if (sprite != document.resources.end()) destination = sprite->second;
              }
            };
            readState("hover", result.hoverResource, result.hoverHSV);
            readState("pressed", result.pressedResource, result.pressedHSV);
            readState("focused", result.focusedResource, result.focusedHSV);
            readState("disabled", result.disabledResource, result.disabledHSV);
          }
        }
      }
    }
    if (auto it = def->find("textColor"); it != def->end()) result.text = color(it->second);
    if (s.category == "combo") {
      if (type == "solid") {
        if (auto it = def->find("indicatorColor"); it != def->end())
          result.comboIndicatorColor = color(it->second);
      } else if (type == "sprite" || type == "nine_slice") {
        auto sprite = document.resources.find(string(*def, "indicatorSprite"));
        if (sprite != document.resources.end())
          result.comboIndicatorResource = sprite->second;
      }
    }
    if (s.category == "checkbox") {
      if (auto it = def->find("markColor"); it != def->end())
        result.checkboxMarkColor = color(it->second);
      auto mark = document.resources.find(string(*def, "markSprite"));
      if (mark != document.resources.end()) result.checkboxMarkResource = mark->second;
    }
    auto font = document.fonts.find(string(*def, "font"));
    result.font = font == document.fonts.end() ? document.defaultFont : font->second;
    ui.setStyle(document.styles.at(s.category).at(s.name), result);
  }
  void property(ContainerId parent, std::string caption, std::string key,
                int index, std::string text, float y) {
    if (propertyGroupCount == 0 || propertyGroupCount == 8) {
      propertyGroup = box(parent, 0, y, 340, 400);
      propertyGroupY = y;
      propertyGroupCount = 0;
    }
    float localY = y - propertyGroupY;
    label(propertyGroup, caption, 16, localY, 110, 32);
    auto id = input(propertyGroup, std::move(text),
                    propertyActionBase + uint32_t(properties.size()),
                    128, localY, 188, 34);
    properties.push_back({std::move(key), index, id});
    ++propertyGroupCount;
  }
  void buildProperties(ContainerId parent) {
    properties.clear();
    stateSpriteCombos = {};
    indicatorSpriteCombo = {};
    propertyGroupCount = 0;
    auto *def = selectedDefinition();
    if (!def) return;
    label(parent, selected.category + " / " + selected.name, 16, 18, 300, 34);
    auto type = string(*def, "type", "solid");
    std::vector<std::string> types{type};
    for (auto name : {"solid", "none", "sprite", "nine_slice"})
      if (name != type) types.push_back(name);
    label(parent, "Paint", 16, 62, 108, 32);
    typeCombo = combo(parent, types, typeAction, 128, 62, 188, 34);
    float y = 108;
    if (type == "solid") {
      auto it = def->find("color");
      auto c = it != def->end() && it->second.array() ? *it->second.array() : *rgba(0,0,0,1).array();
      for (int i = 0; i < 4; ++i, y += 40)
        property(parent, std::string(1, "RGBA"[i]), "color", i,
                 numeric(*c[i].number()), y);
    } else if (type == "sprite" || type == "nine_slice") {
      spriteOptions.clear();
      auto current = string(*def, "sprite");
      if (!current.empty()) spriteOptions.push_back(current);
      if (auto spriteDefs = object(root).find("sprites"); spriteDefs != object(root).end())
        for (auto &name : sortedKeys(object(spriteDefs->second)))
          if (name != current) spriteOptions.push_back(name);
      label(parent, selected.category == "button" ? "Standard" : "Sprite",
            16, y, 108, 32);
      spriteCombo = combo(parent, spriteOptions, spriteAction, 128, y, 188, 34);
      y += 46;
      if (type == "nine_slice") {
        for (auto key : {"slice", "dest"}) {
          auto &a = *def->at(key).array();
          for (int i = 0; i < 4; ++i, y += 40)
            property(parent, std::string(key) + " " + "LRTB"[i], key, i,
                     numeric(*a[i].number()), y);
        }
      }
    }
    bool textComponent = selected.category == "button" || selected.category == "label" ||
                         selected.category == "input" || selected.category == "combo";
    if (textComponent) {
      fontOptions.clear();
      auto current = string(*def, "font", defaultFontName(selected.category == "input"));
      if (!current.empty()) fontOptions.push_back(current);
      for (auto &name : sortedKeys(fonts())) if (name != current &&
          (selected.category != "input" || name == defaultFontName(true)))
        fontOptions.push_back(name);
      label(parent, "Font", 16, y, 108, 32);
      fontCombo = combo(parent, fontOptions, fontAction, 128, y, 188, 34);
      y += 46;
      auto it = def->find("textColor");
      auto c = it != def->end() && it->second.array() ? *it->second.array() : *rgba(1,1,1,1).array();
      for (int i = 0; i < 4; ++i, y += 40)
        property(parent, std::string("Text ") + "RGBA"[i], "textColor", i,
                 numeric(*c[i].number()), y);
    }
    if (selected.category == "button") {
      for (auto state : {"normal", "hover", "pressed", "focused", "disabled"}) {
        auto c = *rgba(1,1,1,1).array();
        if (auto it = def->find("iconColors"); it != def->end() && it->second.object()) {
          auto found = object(it->second).find(state);
          if (found != object(it->second).end()) c = *found->second.array();
        }
        for (int i = 0; i < 4; ++i, y += 40)
          property(parent, std::string("Icon ") + state + " " + "RGBA"[i],
                   std::string("iconColors.") + state, i, numeric(*c[i].number()), y);
      }
    }
    if (type == "solid" && (selected.category == "button" ||
                             selected.category == "input" || selected.category == "combo" ||
                             selected.category == "checkbox")) {
      for (auto state : {"normal", "hover", "pressed", "focused", "disabled"}) {
        JsonValue::Array c = *def->at("color").array();
        if (auto it = def->find("states"); it != def->end() && it->second.object()) {
          auto stateIt = object(it->second).find(state);
          if (stateIt != object(it->second).end()) c = *stateIt->second.array();
        }
        for (int i = 0; i < 4; ++i, y += 40)
          property(parent, std::string(state) + " " + "RGBA"[i],
                   std::string("states.") + state, i, numeric(*c[i].number()), y);
      }
    }
    if (selected.category == "combo" && type == "solid") {
      auto it = def->find("indicatorColor");
      auto c = it != def->end() && it->second.array()
                   ? *it->second.array() : *rgba(1,1,1,1).array();
      for (int i = 0; i < 4; ++i, y += 40)
        property(parent, std::string("Arrow ") + "RGBA"[i], "indicatorColor", i,
                 numeric(*c[i].number()), y);
    } else if (selected.category == "combo" &&
               (type == "sprite" || type == "nine_slice")) {
      std::string current = string(*def, "indicatorSprite");
      std::vector<std::string> choices{current.empty() ? "(none)" : current};
      if (!current.empty()) choices.push_back("(none)");
      for (const auto &name : sortedKeys(sprites()))
        if (name != current) choices.push_back(name);
      label(parent, "Indicator", 16, y, 108, 32);
      indicatorSpriteCombo = combo(parent, choices, indicatorSpriteAction,
                                   128, y, 188, 34);
      y += 46;
    }
    if (selected.category == "checkbox" && type == "solid") {
      auto it = def->find("markColor");
      auto c = it != def->end() && it->second.array()
                   ? *it->second.array() : *rgba(1,1,1,1).array();
      for (int i = 0; i < 4; ++i, y += 40)
        property(parent, std::string("Mark ") + "RGBA"[i], "markColor", i,
                 numeric(*c[i].number()), y);
    } else if (selected.category == "checkbox" &&
               (type == "sprite" || type == "nine_slice")) {
      std::string current = string(*def, "markSprite");
      std::vector<std::string> choices{current.empty() ? "(none)" : current};
      if (!current.empty()) choices.push_back("(none)");
      for (const auto &name : sortedKeys(sprites()))
        if (name != current) choices.push_back(name);
      label(parent, "Check mark", 16, y, 108, 32);
      indicatorSpriteCombo = combo(parent, choices, indicatorSpriteAction,
                                   128, y, 188, 34);
      y += 46;
    }
    if (selected.category == "button" &&
        (type == "sprite" || type == "nine_slice")) {
      constexpr std::array states{"hover", "pressed", "focused", "disabled"};
      for (size_t i = 0; i < states.size(); ++i) {
        const JsonValue *current = nullptr;
        if (auto it = def->find("states"); it != def->end() && it->second.object())
          if (auto state = object(it->second).find(states[i]);
              state != object(it->second).end()) current = &state->second;
        const bool hsv = current && current->object();
        std::string sprite = current && current->string() ? *current->string() : "";
        std::vector<std::string> choices;
        if (hsv) choices.push_back("(HSV filter)");
        else if (!sprite.empty()) choices.push_back(sprite);
        standardStateChoices[i] = choices.size();
        choices.push_back("(standard)");
        hsvStateChoices[i] = hsv ? 0 : choices.size();
        if (!hsv) choices.push_back("(HSV filter)");
        for (const auto &name : sortedKeys(sprites()))
          if (name != sprite) choices.push_back(name);
        label(parent, states[i], 16, y, 108, 32);
        stateSpriteCombos[i] = combo(parent, choices,
                                     stateSpriteActionBase + uint32_t(i),
                                     128, y, 188, 34);
        y += 46;
        if (hsv) {
          propertyGroupCount = 0;
          for (const auto *key : {"hueShift", "saturation", "brightness"}) {
            property(parent, key, std::string("states.") + states[i] + "." + key,
                     -1, numeric(number(object(*current), key,
                                        std::string_view(key) == "hueShift" ? 0 : 1)), y);
            y += 40;
          }
          propertyGroupCount = 0;
        }
      }
    }
  }
  void drawSliceGuides(Target &target) {
    if (!editor.valid() || ui.activeView() != editor || showNew || showFonts ||
        showSprites || showSaveConfirmation || viewportWidth <= 0 ||
        viewportHeight <= 0 || target.width() <= 0 || target.height() <= 0)
      return;
    auto *definition = selectedDefinition();
    if (!definition || string(*definition, "type") != "nine_slice")
      return;
    const Style *style = ui.style(document.styles.at(selected.category).at(selected.name));
    const Image *image = ui.image(sliceSourceImage);
    const Element *imageElement = image ? ui.element(image->placement) : nullptr;
    if (!style || !imageElement || imageElement->clip.w <= 0 ||
        imageElement->clip.h <= 0 || sourcePreviewFrame.w <= 0 ||
        sourcePreviewFrame.h <= 0)
      return;
    const NineSlice &slice = style->nineSlice;
    const Rect &imageRect = imageElement->rect;
    const float imageX = imageRect.x, imageY = imageRect.y;
    const float imageW = imageRect.w, imageH = imageRect.h;
    const float scaleX = imageW / sourcePreviewFrame.w;
    const float scaleY = imageH / sourcePreviewFrame.h;
    const float left = std::clamp(slice.left, 0.f, sourcePreviewFrame.w);
    const float right = std::clamp(slice.right, 0.f, sourcePreviewFrame.w - left);
    const float top = std::clamp(slice.top, 0.f, sourcePreviewFrame.h);
    const float bottom = std::clamp(slice.bottom, 0.f, sourcePreviewFrame.h - top);
    auto guidePosition = [](float position, float origin, float length) {
      return std::clamp(position - 1.f, origin,
                        origin + std::max(0.f, length - 2.f));
    };
    const std::array<Rect, 4> guides{
        Rect{guidePosition(imageX + left * scaleX, imageX, imageW), imageY, 2, imageH},
        Rect{guidePosition(imageX + (sourcePreviewFrame.w - right) * scaleX,
                           imageX, imageW), imageY, 2, imageH},
        Rect{imageX, guidePosition(imageY + top * scaleY, imageY, imageH), imageW, 2},
        Rect{imageX, guidePosition(imageY + (sourcePreviewFrame.h - bottom) * scaleY,
                                   imageY, imageH), imageW, 2}};
    const float targetScaleX = float(target.width()) / viewportWidth;
    const float targetScaleY = float(target.height()) / viewportHeight;
    auto toPixels = [&](Rect rect) {
      return Rect{rect.x * targetScaleX, rect.y * targetScaleY,
                  rect.w * targetScaleX, rect.h * targetScaleY};
    };
    target.scissor(toPixels(imageElement->clip));
    const Style *guideStyle = ui.style(sliceGuide);
    const Color guideColor = guideStyle ? guideStyle->backgroundColor
                                        : Color(1, .49f, .19f, 1);
    for (Rect guide : guides)
      gpu.renderer().drawRect(target, toPixels(guide), guideColor);
    target.disableScissor();
  }
  void buildNineSliceSource(ContainerId stage, const Style &style) {
    label(stage, "Source sprite and slice lines", 20, 12, 500, 32);
    auto sourcePanel = box(stage, 20, 50, 504, 230, panel);
    const Resource *resource = ui.resource(style.nineSlice.resource);
    const SpriteFrame *frame = resource ? resource->spriteState.currentFrame() : nullptr;
    if (!frame || frame->source.w <= 0 || frame->source.h <= 0) {
      label(sourcePanel, "Sprite preview unavailable", 120, 95, 300, 36);
      return;
    }
    if (sourcePreviewFor != style.nineSlice.resource ||
        !sourcePreviewResource.valid()) {
      try {
        auto &sprite = gpu.renderer().sprites().access(resource->sprite);
        sourcePreviewResource = ui.createResource(sprite.textureId(), frame->source);
        sourcePreviewFor = style.nineSlice.resource;
        sourcePreviewFrame = frame->source;
      } catch (...) {
        label(sourcePanel, "Sprite preview unavailable", 120, 95, 300, 36);
        return;
      }
    }
    const float scale = std::min(480.f / sourcePreviewFrame.w,
                                 210.f / sourcePreviewFrame.h);
    const float imageW = sourcePreviewFrame.w * scale;
    const float imageH = sourcePreviewFrame.h * scale;
    const float imageX = (504.f - imageW) * .5f;
    const float imageY = (230.f - imageH) * .5f;
    sliceSourceImage = ui.createImage(sourcePreviewResource);
    ui.addImage(sourcePanel, sliceSourceImage, Layer::Inner,
                p(imageX, imageY, imageW, imageH));
  }
  void buildPreview(ContainerId parent) {
    sliceSourceImage = {};
    auto *def = selectedDefinition();
    if (!def) { label(parent, "Create a style to begin", 46, 80, 500, 40); return; }
    StyleId sid = document.styles.at(selected.category).at(selected.name);
    auto category = selected.category;
    label(parent, "Preview", 28, 20, 420, 36);
    bool nineSlice = string(*def, "type") == "nine_slice";
    auto stage = box(parent, 28, 72, 544, nineSlice ? 590 : 420, field);
    float resultOffset = nineSlice ? 240.f : 0.f;
    if (nineSlice) {
      buildNineSliceSource(stage, *ui.style(sid));
      label(stage, "Result", 20, 294, 300, 32);
    }
    if (category == "button") {
      auto id = ui.createButton("Example button", 0);
      ui.setButtonStyle(id, sid);
      ui.setButtonFont(id, ui.style(sid)->font);
      ui.addButton(stage, id, Layer::Inner, p(122, 165 + resultOffset, 300, 68));
    } else if (category == "checkbox") {
      auto id = ui.createCheckbox(true);
      ui.setCheckboxStyle(id, sid);
      ui.addCheckbox(stage, id, Layer::Inner, p(240, 165 + resultOffset, 64, 64));
    } else if (category == "label") {
      auto id = ui.createLabel("Example label");
      ui.setLabelStyle(id, sid);
      ui.setLabelFont(id, ui.style(sid)->font);
      ui.addLabel(stage, id, Layer::Inner, p(112, 176 + resultOffset, 320, 60));
    } else if (category == "input") {
      auto id = ui.createInput("Type here");
      ui.setInputStyle(id, sid);
      ui.setInputFont(id, document.glyphFont == INVALID_FONT ? chromeFont : document.glyphFont);
      ui.addInput(stage, id, Layer::Inner, p(112, 176 + resultOffset, 320, 52));
    } else if (category == "combo") {
      auto id = ui.createCombo({"First option", "Second option", "Third option"}, 0);
      ui.setComboStyle(id, sid);
      ui.setComboFont(id, ui.style(sid)->font);
      ui.addCombo(stage, id, Layer::Inner, p(112, 176 + resultOffset, 320, 52));
    } else if (category == "image") {
      if (placeholder.valid()) {
        auto sample = ui.createImage(placeholder);
        ui.setImageStyle(sample, sid);
        ui.addImage(stage, sample, Layer::Inner,
                    p(118, nineSlice ? 342 : 88, 150, nineSlice ? 200 : 260));
        auto reference = ui.createImage(placeholder);
        ui.addImage(stage, reference, Layer::Inner,
                    p(290, nineSlice ? 342 : 88, 135, nineSlice ? 200 : 260));
        label(stage, "Styled", 118, nineSlice ? 548 : 356, 150, 32);
        label(stage, "Placeholder", 290, nineSlice ? 548 : 356, 180, 32);
      } else label(stage, "Example image", 150, 176 + resultOffset, 260, 48);
    } else if (category == "scrollbar") {
      auto sample = box(stage, 132, 82 + resultOffset, 280, 260, panel);
      ui.setScrollable(sample, true);
      ui.setScrollbarStyles(sample, sid, sid);
      for (int i = 0; i < 10; ++i)
        label(sample, "Scrollable row " + std::to_string(i + 1), 12, float(i * 44), 220, 30);
    } else {
      auto sample = box(stage, 112, 105 + resultOffset, 320, 210, sid);
      label(sample, category == "window" ? "Example window" : "Example container",
            20, 22, 280, 34);
    }
  }
  void buildEditor() {
    if (editor.valid()) ui.destroyView(editor);
    editor = ui.createView("Style editor");
    auto r = ui.rootContainer(editor);
    box(r, 0, 0, width, height, dark);
    label(r, "DuskUI Style Creator", 20, 12, 310, 42);
    label(r, path.filename().string() + (dirty ? " *" : ""), 340, 12, 400, 42);
    button(r, "Sprites", spritesAction, 758, 14, 100, 38);
    button(r, "Fonts", fontsAction, 870, 14, 100, 38);
    button(r, "Open", backAction, 980, 14, 100, 38);
    button(r, "Save", saveAction, 1090, 14, 170, 38, accent);
    auto left = box(r, 12, 66, 274, 710, panel);
    label(left, "Styles", 14, 14, 140, 36);
    button(left, "+ New", newAction, 156, 12, 105, 38, accent);
    constexpr size_t perPage = 13;
    if (page * perPage >= entries.size()) page = entries.empty() ? 0 : (entries.size() - 1) / perPage;
    for (size_t i = page * perPage; i < std::min(entries.size(), (page + 1) * perPage); ++i) {
      auto &item = entries[i];
      bool active = item.category == selected.category && item.name == selected.name;
      button(left, item.category + " / " + item.name, styleActionBase + uint32_t(i),
             14, 60 + float((i % perPage) * 46), 246, 40,
             active ? selectedStyle : buttonStyle);
    }
    button(left, "<", previousAction, 14, 666, 62, 32);
    label(left, std::to_string(page + 1) + " / " +
          std::to_string(std::max<size_t>(1, (entries.size() + perPage - 1) / perPage)),
          91, 666, 100, 30);
    button(left, ">", nextAction, 198, 666, 62, 32);
    auto middle = box(r, 298, 66, 600, 710, panel);
    buildPreview(middle);
    auto right = box(r, 910, 66, 358, 710, panel);
    ui.setScrollable(right, true);
    buildProperties(right);
    label(r, status, 308, 735, 590, 30, Color(.9f, .8f, .65f, 1));
    if (showNew) buildNewModal(r);
    if (showFonts) buildFontModal(r);
    if (showSprites) buildSpriteModal(r);
    if (showSaveConfirmation) buildSaveModal(r);
    ui.changeView(editor);
  }
  void buildSaveModal(ContainerId r) {
    auto shield = box(r, 0, 0, width, height, overlay);
    ui.setHitBackground(shield, true);
    auto dialog = box(r, 350, 245, 580, 310, dialogStyle);
    label(dialog, "Save project?", 26, 28, 520, 40);
    label(dialog, "Write changes to " + path.filename().string() + "?",
          26, 100, 528, 64);
    button(dialog, "Cancel", cancelSaveAction, 188, 224, 150, 44);
    button(dialog, "Save", confirmSaveAction, 352, 224, 176, 44, accent);
  }
  void buildNewModal(ContainerId r) {
    auto shield = box(r, 0, 0, width, height, overlay);
    ui.setHitBackground(shield, true);
    auto dialog = box(r, 350, 205, 580, 350, dialogStyle);
    label(dialog, "New style", 26, 20, 520, 38);
    label(dialog, "Component", 26, 82, 160, 32);
    newCategoryCombo = combo(dialog, {categories.begin(), categories.end()}, categoryAction,
                             188, 82, 340, 38);
    label(dialog, "Name", 26, 143, 150, 32);
    newNameInput = input(dialog, "", 0, 188, 143, 340, 38);
    button(dialog, "Cancel", modalCancel, 188, 240, 150, 44);
    button(dialog, "Create", modalConfirm, 352, 240, 176, 44, accent);
  }
  void buildFontModal(ContainerId r) {
    auto shield = box(r, 0, 0, width, height, overlay);
    ui.setHitBackground(shield, true);
    auto dialog = box(r, 170, 88, 940, 624, dialogStyle);
    label(dialog, "Project fonts", 24, 18, 500, 36);
    listedFonts = sortedKeys(fonts());
    if ((selectedFont.empty() || !fonts().contains(selectedFont)) &&
        !listedFonts.empty() && !creatingFont) selectedFont = listedFonts.front();
    auto list = box(dialog, 20, 70, 250, 472, panel);
    label(list, "Fonts (" + std::to_string(listedFonts.size()) + ")", 12, 10, 220, 30);
    constexpr size_t perPage = 8;
    if (fontPage * perPage >= listedFonts.size())
      fontPage = listedFonts.empty() ? 0 : (listedFonts.size() - 1) / perPage;
    for (size_t i = fontPage * perPage;
         i < std::min(listedFonts.size(), (fontPage + 1) * perPage); ++i)
      button(list, listedFonts[i], fontListActionBase + uint32_t(i),
             12, 46 + float((i % perPage) * 45), 226, 38,
             !creatingFont && listedFonts[i] == selectedFont ? selectedStyle : buttonStyle);
    button(list, "<", fontPreviousAction, 12, 422, 50, 34);
    label(list, std::to_string(fontPage + 1) + " / " +
          std::to_string(std::max<size_t>(1, (listedFonts.size() + perPage - 1) / perPage)),
          82, 425, 100, 30);
    button(list, ">", fontNextAction, 188, 422, 50, 34);
    auto form = box(dialog, 286, 70, 634, 472, panel);
    label(form, creatingFont ? "Add font" : "Edit font", 18, 10, 580, 34);
    auto it = fonts().find(selectedFont);
    JsonValue::Object *def = creatingFont || it == fonts().end() ? nullptr : it->second.object();
    label(form, "Name", 18, 62, 136, 32);
    fontNameInput = input(form, creatingFont ? "" : selectedFont, 0, 166, 62, 442, 36);
    label(form, "Path", 18, 116, 136, 32);
    fontPathInput = input(form, def ? string(*def, "path") : "", 0, 166, 116, 328, 36);
    button(form, "Browse...", browseFontAction, 504, 116, 104, 36, accent);
    label(form, "Size", 18, 170, 136, 32);
    fontSizeInput = input(form, def ? numeric(number(*def, "fontsize", 18)) : "18", 0,
                          166, 170, 442, 36);
    std::vector<std::string> glyphs{"No", "Yes"};
    if (def && def->contains("generateGlyphs") && def->at("generateGlyphs").boolean() &&
        *def->at("generateGlyphs").boolean()) std::swap(glyphs[0], glyphs[1]);
    label(form, "Editable glyphs", 18, 224, 144, 32);
    glyphCombo = combo(form, glyphs, glyphAction, 166, 224, 442, 36);
    std::vector<std::string> defaults;
    auto currentDefault = defaultFontName();
    if (!currentDefault.empty()) defaults.push_back(currentDefault);
    for (auto &name : listedFonts) if (name != currentDefault) defaults.push_back(name);
    label(form, "Default", 18, 278, 136, 32);
    defaultFontCombo = combo(form, defaults, defaultFontAction, 166, 278, 442, 36);
    modalStatusLabel = label(form, modalStatus, 18, 344, 590, 76,
                             Color(.95f, .78f, .60f, 1));
    button(dialog, "+ Add font", newFontAction, 20, 558, 150, 42, accent);
    button(dialog, "Delete", deleteFontAction, 616, 558, 92, 42, red);
    button(dialog, "Apply", applyFontAction, 720, 558, 92, 42, accent);
    button(dialog, "Close", modalCancel, 824, 558, 92, 42);
  }
  void buildSpriteModal(ContainerId r) {
    auto shield = box(r, 0, 0, width, height, overlay);
    ui.setHitBackground(shield, true);
    auto dialog = box(r, 170, 88, 940, 624, dialogStyle);
    label(dialog, "Project sprites", 24, 18, 500, 36);
    listedSprites = sortedKeys(sprites());
    if ((selectedSprite.empty() || !sprites().contains(selectedSprite)) &&
        !listedSprites.empty() && !creatingSprite) selectedSprite = listedSprites.front();
    auto list = box(dialog, 20, 70, 250, 472, panel);
    label(list, "Sprites (" + std::to_string(listedSprites.size()) + ")", 12, 10, 220, 30);
    constexpr size_t perPage = 8;
    if (spritePage * perPage >= listedSprites.size())
      spritePage = listedSprites.empty() ? 0 : (listedSprites.size() - 1) / perPage;
    for (size_t i = spritePage * perPage;
         i < std::min(listedSprites.size(), (spritePage + 1) * perPage); ++i)
      button(list, listedSprites[i], spriteListActionBase + uint32_t(i),
             12, 46 + float((i % perPage) * 45), 226, 38,
             !creatingSprite && listedSprites[i] == selectedSprite ? selectedStyle : buttonStyle);
    button(list, "<", spritePreviousAction, 12, 422, 50, 34);
    label(list, std::to_string(spritePage + 1) + " / " +
          std::to_string(std::max<size_t>(1, (listedSprites.size() + perPage - 1) / perPage)),
          82, 425, 100, 30);
    button(list, ">", spriteNextAction, 188, 422, 50, 34);
    auto form = box(dialog, 286, 70, 634, 472, panel);
    label(form, creatingSprite ? "Add sprite" : "Edit sprite", 18, 10, 580, 34);
    label(form, "Name", 18, 62, 136, 32);
    spriteNameInput = input(form, spriteDraftName, 0, 166, 62, 442, 36);
    label(form, "Definition", 18, 116, 136, 32);
    label(form, spriteDraftPath.empty() ? "Choose a sprite JSON file"
                                        : spriteDraftPath.filename().string(),
          166, 116, 328, 36);
    button(form, "Browse...", browseSpriteAction, 504, 116, 104, 36, accent);
    label(form, "Animation", 18, 170, 136, 32);
    auto animationOptions = spriteDraftAnimations;
    if (auto it = std::find(animationOptions.begin(), animationOptions.end(),
                            spriteDraftAnimation); it != animationOptions.end())
      std::rotate(animationOptions.begin(), it, it + 1);
    spriteAnimationCombo = combo(form, animationOptions, 0, 166, 170, 442, 36);
    if (spriteDraftAnimations.empty())
      ui.setEnabled(ui.combo(spriteAnimationCombo)->placement, false);
    label(form, "Sprite files are stored in " + std::string(DUSKUI_SPRITE_ROOT),
          18, 234, 590, 62, Color(.8f, .84f, .9f, 1));
    modalStatusLabel = label(form, modalStatus, 18, 344, 590, 76,
                             Color(.95f, .78f, .60f, 1));
    button(dialog, "+ Add sprite", newSpriteAction, 20, 558, 150, 42, accent);
    button(dialog, "Delete", deleteSpriteAction, 616, 558, 92, 42, red);
    button(dialog, "Apply", applySpriteAction, 720, 558, 92, 42, accent);
    button(dialog, "Close", modalCancel, 824, 558, 92, 42);
  }
  void changePaint(std::string type) {
    auto *def = selectedDefinition();
    if (!def) return;
    std::vector<std::string> names;
    if (type == "sprite" || type == "nine_slice") {
      if (auto it = object(root).find("sprites"); it != object(root).end())
        names = sortedKeys(object(it->second));
      if (names.empty()) {
        status = "Add a sprite definition before using sprite paint";
        buildEditor();
        return;
      }
    }
    def->erase("color"); def->erase("sprite"); def->erase("slice");
    def->erase("dest"); def->erase("states");
    def->erase("indicatorColor"); def->erase("indicatorSprite");
    def->erase("markColor"); def->erase("markSprite");
    (*def)["type"] = value(type);
    if (type == "solid") (*def)["color"] = rgba(0,0,0,1);
    if (type == "sprite" || type == "nine_slice") {
      (*def)["sprite"] = value(names.front());
      if (type == "nine_slice") {
        (*def)["slice"] = rgba(0,0,0,0);
        (*def)["dest"] = rgba(0,0,0,0);
      }
    }
    makeStyle(selected); dirty = true; buildEditor();
  }
  void updateProperty(uint32_t action) {
    size_t index = action - propertyActionBase;
    if (index >= properties.size()) return;
    auto &prop = properties[index];
    auto *in = ui.input(prop.input);
    auto *def = selectedDefinition();
    if (!in || !def) return;
    auto n = parseNumber(in->text);
    if (prop.index == -1 && prop.key.starts_with("states.")) {
      const auto separator = prop.key.find('.', 7);
      const auto state = prop.key.substr(7, separator - 7);
      const auto field = prop.key.substr(separator + 1);
      if (!n || std::abs(*n) > std::numeric_limits<float>::max() ||
          (field != "hueShift" && *n < 0)) {
        status = "Use a finite hue shift or a nonnegative multiplier";
        return;
      }
      auto &filter = object(object(def->at("states")).at(state));
      filter[field] = value(*n);
      makeStyle(selected);
      dirty = true;
      status = "Unsaved changes";
      return;
    }
    if (!n || *n < 0 || (prop.key == "color" || prop.key == "textColor" ||
          prop.key == "indicatorColor" || prop.key == "markColor" ||
          prop.key.starts_with("states.") ? *n > 1 : false)) {
      status = "Enter a number in the allowed range";
      return;
    }
    JsonValue::Array *a = nullptr;
    if (prop.key.starts_with("states.")) {
      auto it = def->find("states");
      if (it == def->end()) it = def->emplace("states", JsonValue{JsonValue::Object{}}).first;
      auto &states = object(it->second);
      auto &entry = states[prop.key.substr(7)];
      if (!entry.array()) entry = def->at("color");
      a = entry.array();
    } else {
      auto &entry = (*def)[prop.key];
      if (!entry.array())
        entry = (prop.key == "indicatorColor" || prop.key == "markColor") ? rgba(1,1,1,1)
                                               : rgba(0,0,0,0);
      a = entry.array();
    }
    (*a)[prop.index] = value(*n);
    makeStyle(selected);
    dirty = true;
    status = "Unsaved changes";
  }
  bool createNewStyle() {
    auto *name = ui.input(newNameInput);
    auto *category = ui.combo(newCategoryCombo);
    if (!name || !category) return false;
    std::string n = name->text;
    if (n.empty()) { status = "Enter a style name"; return false; }
    std::string c = category->items[category->selected];
    auto &all = styles();
    auto it = all.find(c);
    if (it == all.end()) it = all.emplace(c, JsonValue{JsonValue::Object{}}).first;
    auto &group = object(it->second);
    if (group.contains(n)) { status = "That style name already exists in " + c; return false; }
    JsonValue::Object def{{"type", value("solid")},
                          {"color", c == "label" ? rgba(0,0,0,0) : rgba(0,0,0,1)}};
    if (c == "button" || c == "label" || c == "input" || c == "combo") {
      def.emplace("font", value(ensureFont(c == "input")));
      def.emplace("textColor", rgba(1,1,1,1));
    }
    group.emplace(n, JsonValue{std::move(def)});
    selected = {c, n};
    document.styles[c][n] = ui.createStyle();
    makeStyle(selected);
    refreshEntries();
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].category == c && entries[i].name == n) page = i / 13;
    showNew = false;
    dirty = true;
    status = "Created " + c + " / " + n;
    buildEditor();
    return true;
  }
  bool applyFont() {
    auto *name = ui.input(fontNameInput);
    auto *fontPath = ui.input(fontPathInput);
    auto *size = ui.input(fontSizeInput);
    if (!name || !fontPath || !size) return false;
    std::string newName = name->text;
    if (newName.empty()) { setModalStatus("Font name is required"); return false; }
    auto parsedSize = parseNumber(size->text);
    if (!parsedSize || *parsedSize <= 0) { setModalStatus("Font size must be positive"); return false; }
    if ((creatingFont || newName != selectedFont) && fonts().contains(newName)) {
      setModalStatus("Font name already exists"); return false;
    }
    fs::path fontFile = path.parent_path() / fontPath->text;
    std::error_code ec;
    if (!fs::is_regular_file(fontFile, ec)) { setModalStatus("Font file not found"); return false; }
    bool glyph = ui.combo(glyphCombo)->items[ui.combo(glyphCombo)->selected] == "Yes";
    if (!glyph && !creatingFont && document.fonts.contains(selectedFont) &&
        document.glyphFont == document.fonts.at(selectedFont)) {
      for (auto &[styleName, entry] : object(styles()["input"]))
        if (string(object(entry), "font") == selectedFont) {
          setModalStatus("Input styles still use this editable font"); return false;
        }
    }
    if (glyph) for (auto &[other, def] : fonts()) if ((creatingFont || other != selectedFont) &&
        object(def).contains("generateGlyphs") && object(def).at("generateGlyphs").boolean() &&
        *object(def).at("generateGlyphs").boolean()) {
      setModalStatus("Only one font may generate glyphs"); return false;
    }
    static uint64_t serial = 0;
    auto id = gpu.renderer().texts().loadFont("__style_creator_edited_" + std::to_string(++serial),
                   fs::absolute(fontFile).string(), float(*parsedSize));
    if (id == INVALID_FONT || (glyph && !gpu.renderer().texts().createAtlas(id))) {
      setModalStatus("Could not load font"); return false;
    }
    bool wasCreating = creatingFont;
    auto oldName = wasCreating ? std::string{} : selectedFont;
    auto oldId = oldName.empty() ? INVALID_FONT : document.fonts.at(oldName);
    if (!oldName.empty()) fonts().erase(oldName);
    fonts()[newName] = JsonValue{JsonValue::Object{
        {"path", value(fontPath->text)}, {"fontsize", value(*parsedSize)},
        {"generateGlyphs", value(glyph)}}};
    document.fonts.erase(oldName);
    document.fonts[newName] = id;
    if (glyph) document.glyphFont = id;
    else if (!oldName.empty() && document.glyphFont == oldId)
      document.glyphFont = INVALID_FONT;
    for (auto &[category, defs] : styles()) for (auto &[styleName, entry] : object(defs)) {
      auto &o = object(entry);
      if (!oldName.empty() && string(o, "font") == oldName) o["font"] = value(newName);
    }
    auto &r = object(root);
    if (string(r, "defaultFont") == oldName || !r.contains("defaultFont"))
      r["defaultFont"] = value(newName);
    auto chosen = ui.combo(defaultFontCombo);
    if (chosen && !chosen->items.empty()) {
      auto chosenName = chosen->items[chosen->selected];
      if (chosenName == oldName) chosenName = newName;
      if (document.fonts.contains(chosenName)) r["defaultFont"] = value(chosenName);
    }
    document.defaultFont = document.fonts.at(string(r, "defaultFont"));
    for (auto &[category, defs] : styles())
      for (auto &[styleName, entry] : object(defs)) makeStyle({category, styleName});
    selectedFont = newName;
    creatingFont = false;
    auto fontNames = sortedKeys(fonts());
    if (auto it = std::find(fontNames.begin(), fontNames.end(), newName);
        it != fontNames.end())
      fontPage = size_t(it - fontNames.begin()) / 8;
    dirty = true;
    setModalStatus(wasCreating ? "Font added" : "Font updated");
    buildEditor();
    return true;
  }
  void deleteFont() {
    if (creatingFont || !fonts().contains(selectedFont)) {
      setModalStatus("Select a font to delete"); return;
    }
    for (auto &[category, defs] : styles()) for (auto &[styleName, entry] : object(defs))
      if (string(object(entry), "font") == selectedFont) {
        setModalStatus("Font is used by " + category + " / " + styleName); return;
      }
    auto fallback = sortedKeys(fonts());
    fallback.erase(std::remove(fallback.begin(), fallback.end(), selectedFont), fallback.end());
    if (fallback.empty()) {
      object(root).erase("defaultFont");
      object(root).erase("fonts");
      document.defaultFont = INVALID_FONT;
    } else if (string(object(root), "defaultFont") == selectedFont ||
               document.defaultFont == document.fonts.at(selectedFont)) {
      object(root)["defaultFont"] = value(fallback.front());
      document.defaultFont = document.fonts.at(fallback.front());
    }
    if (document.glyphFont == document.fonts.at(selectedFont)) document.glyphFont = INVALID_FONT;
    fonts().erase(selectedFont);
    document.fonts.erase(selectedFont);
    for (auto &[category, defs] : styles())
      for (auto &[styleName, entry] : object(defs)) makeStyle({category, styleName});
    selectedFont = fallback.empty() ? "" : fallback.front();
    creatingFont = fallback.empty();
    fontPage = 0;
    dirty = true;
    setModalStatus("Font removed");
    buildEditor();
  }
  bool applySprite() {
    auto *name = ui.input(spriteNameInput);
    auto *animation = ui.combo(spriteAnimationCombo);
    if (!name || !animation) return false;
    if (spriteDraftPath.empty() || spriteDraftAnimations.empty()) {
      setModalStatus("Choose a sprite definition file"); return false;
    }
    SpriteDefinitionInfo info;
    std::string error;
    if (!readSpriteDefinition(spriteDraftPath, info, error)) {
      setModalStatus(error); return false;
    }
    std::string newName = name->text;
    if (newName.empty()) newName = info.textureName;
    std::string animationName = animation->items[animation->selected];
    if (std::find(info.animations.begin(), info.animations.end(), animationName) ==
        info.animations.end()) {
      setModalStatus("Animation was not found in the sprite definition"); return false;
    }
    if ((creatingSprite || newName != selectedSprite) && sprites().contains(newName)) {
      setModalStatus("Sprite name already exists"); return false;
    }
    bool needsUpload = !gpu.renderer().textures().findId(info.textureName);
    static uint64_t serial = 0;
    auto id = gpu.renderer().sprites().load(
        "__style_creator_sprite_" + std::to_string(++serial),
        fs::absolute(spriteDraftPath).string(), gpu.renderer().textures());
    if (id == INVALID_SPRITE_ID) {
      setModalStatus("Could not load sprite definition"); return false;
    }
    if (needsUpload && !gpu.renderer().textures().execute()) {
      setModalStatus("Could not upload sprite texture"); return false;
    }
    auto resource = ui.createSpriteResource(gpu.renderer().sprites().access(id),
                                            animationName);
    if (!resource.valid()) {
      setModalStatus("Animation was not found in the sprite definition"); return false;
    }
    std::string oldName = creatingSprite ? std::string{} : selectedSprite;
    ResourceId oldResource{};
    if (!oldName.empty()) {
      auto old = document.resources.find(oldName);
      if (old != document.resources.end()) oldResource = old->second;
      sprites().erase(oldName);
      document.resources.erase(oldName);
    }
    std::error_code ec;
    auto definitionReference = fs::relative(spriteDraftPath, spriteDirectory(), ec);
    if (ec || definitionReference.empty())
      definitionReference = fs::absolute(spriteDraftPath);
    sprites()[newName] = JsonValue{JsonValue::Object{
        {"definition", value(definitionReference.string())},
        {"animation", value(animationName)}}};
    document.resources[newName] = resource;
    for (auto &[category, defs] : styles())
      for (auto &[styleName, entry] : object(defs)) {
        auto &styleDefinition = object(entry);
        if (!oldName.empty() && string(styleDefinition, "sprite") == oldName)
          styleDefinition["sprite"] = value(newName);
        if (!oldName.empty() &&
            string(styleDefinition, "indicatorSprite") == oldName)
          styleDefinition["indicatorSprite"] = value(newName);
        if (!oldName.empty() && string(styleDefinition, "markSprite") == oldName)
          styleDefinition["markSprite"] = value(newName);
        if (!oldName.empty()) {
          auto states = styleDefinition.find("states");
          if (states != styleDefinition.end() && states->second.object())
            for (auto &[state, sprite] : object(states->second))
              if (sprite.string() && *sprite.string() == oldName)
                sprite = value(newName);
        }
        makeStyle({category, styleName});
      }
    if (newName == "gameplay") placeholder = resource;
    else if (oldResource.valid() && placeholder == oldResource)
      placeholder = loadBuiltinPlaceholder();
    selectedSprite = newName;
    creatingSprite = false;
    spriteDraftName = newName;
    spriteDraftAnimation = animationName;
    spriteDraftAnimations = std::move(info.animations);
    auto spriteNames = sortedKeys(sprites());
    if (auto it = std::find(spriteNames.begin(), spriteNames.end(), newName);
        it != spriteNames.end())
      spritePage = size_t(it - spriteNames.begin()) / 8;
    dirty = true;
    setModalStatus(oldName.empty() ? "Sprite added" : "Sprite updated");
    buildEditor();
    return true;
  }
  void deleteSprite() {
    if (creatingSprite || !sprites().contains(selectedSprite)) {
      setModalStatus("Select a sprite to delete"); return;
    }
    for (auto &[category, defs] : styles())
      for (auto &[styleName, entry] : object(defs)) {
        auto &definition = object(entry);
        bool inUse = string(definition, "sprite") == selectedSprite ||
                     string(definition, "indicatorSprite") == selectedSprite ||
                     string(definition, "markSprite") == selectedSprite;
        if (auto states = definition.find("states");
            states != definition.end() && states->second.object())
          for (const auto &[state, sprite] : object(states->second))
            inUse |= sprite.string() && *sprite.string() == selectedSprite;
        if (inUse) {
          setModalStatus("Sprite is used by " + category + " / " + styleName);
          return;
        }
      }
    auto old = document.resources.find(selectedSprite);
    if (old != document.resources.end() && placeholder == old->second)
      placeholder = loadBuiltinPlaceholder();
    document.resources.erase(selectedSprite);
    sprites().erase(selectedSprite);
    auto remaining = sortedKeys(sprites());
    selectedSprite = remaining.empty() ? "" : remaining.front();
    loadSpriteDraft();
    spritePage = 0;
    dirty = true;
    setModalStatus("Sprite removed");
    buildEditor();
  }
  void save() {
    try {
      JsonValue saved = root;
      auto &savedRoot = object(saved);
      if (auto it = savedRoot.find("fonts"); it != savedRoot.end() &&
          it->second.object() && it->second.object()->empty()) {
        savedRoot.erase(it);
        savedRoot.erase("defaultFont");
      }
      auto contents = dusk::ui::detail::serializeJson(saved);
      JsonValue check;
      JsonParser parser(contents);
      if (!parser.parse(check)) throw std::runtime_error(parser.error());
      auto temp = path;
      temp += ".tmp";
      {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out || !(out << contents)) throw std::runtime_error("Cannot write temporary file");
      }
      JsonLoadOptions options;
      options.renderer = &gpu.renderer();
      static uint64_t validationSerial = 0;
      options.resourcePrefix = "__style_creator_validation_" +
                               std::to_string(++validationSerial) + "__";
      if (path == fs::path(DUSKUI_ASSET_ROOT) / "assets/ui/demo.json")
        options.spriteDirectory = DUSKUI_SPRITE_ROOT;
      UIContext validation;
      auto checked = loadUIJson(validation, temp, options);
      if (!checked) {
        fs::remove(temp);
        throw std::runtime_error("Cannot save: " + checked.error);
      }
      std::error_code ec;
      fs::rename(temp, path, ec);
      if (ec) { fs::remove(temp); throw std::runtime_error(ec.message()); }
      dirty = false;
      status = "Saved " + path.filename().string();
      buildEditor();
    } catch (const std::exception &e) { status = e.what(); buildEditor(); }
  }
  void events() {
    for (auto event : ui.drainEvents()) {
      uint32_t a = event.actionId;
      if (event.type == UIEventType::ValueChanged) {
        if (a >= propertyActionBase && a < typeAction) { updateProperty(a); continue; }
        if (a == typeAction) {
          auto c = ui.combo(typeCombo); if (c) changePaint(c->items[c->selected]); continue;
        }
        if (a == spriteAction) {
          auto c = ui.combo(spriteCombo); auto *d = selectedDefinition();
          if (c && d) { (*d)["sprite"] = value(c->items[c->selected]); makeStyle(selected); dirty = true; buildEditor(); }
          continue;
        }
        if (a == indicatorSpriteAction) {
          auto *c = ui.combo(indicatorSpriteCombo);
          auto *d = selectedDefinition();
          if (c && d) {
            const std::string &chosen = c->items[c->selected];
            const char *key = selected.category == "checkbox" ? "markSprite" : "indicatorSprite";
            if (chosen == "(none)") d->erase(key);
            else (*d)[key] = value(chosen);
            makeStyle(selected); dirty = true; buildEditor();
          }
          continue;
        }
        if (a >= stateSpriteActionBase && a < stateSpriteActionBase + 4) {
          size_t index = a - stateSpriteActionBase;
          auto *c = ui.combo(stateSpriteCombos[index]);
          auto *d = selectedDefinition();
          if (c && d) {
            constexpr std::array states{"hover", "pressed", "focused", "disabled"};
            auto it = d->find("states");
            if (it == d->end())
              it = d->emplace("states", JsonValue{JsonValue::Object{}}).first;
            auto &values = object(it->second);
            std::string chosen = c->items[c->selected];
            if (c->selected == standardStateChoices[index])
              values.erase(states[index]);
            else if (c->selected == hsvStateChoices[index])
              values[states[index]] = JsonValue{JsonValue::Object{
                  {"type", value("hsv")}, {"hueShift", value(0.0)},
                  {"saturation", value(1.0)}, {"brightness", value(1.0)}}};
            else values[states[index]] = value(chosen);
            if (values.empty()) d->erase("states");
            makeStyle(selected);
            dirty = true;
            buildEditor();
          }
          continue;
        }
        if (a == fontAction) {
          auto c = ui.combo(fontCombo); auto *d = selectedDefinition();
          if (c && d) { (*d)["font"] = value(c->items[c->selected]); makeStyle(selected); dirty = true; buildEditor(); }
          continue;
        }
        if (a == defaultFontAction) {
          auto c = ui.combo(defaultFontCombo);
          if (c && document.fonts.contains(c->items[c->selected])) {
            object(root)["defaultFont"] = value(c->items[c->selected]);
            document.defaultFont = document.fonts.at(c->items[c->selected]);
            for (auto &[category, defs] : styles())
              for (auto &[styleName, entry] : object(defs)) makeStyle({category, styleName});
            dirty = true; setModalStatus("Default font updated"); }
          continue;
        }
      }
      if (event.type != UIEventType::Click) continue;
      if (a >= styleActionBase && a < propertyActionBase) {
        size_t i = a - styleActionBase;
        if (i < entries.size()) { selected = entries[i]; buildEditor(); }
      } else if (a >= fontListActionBase && a < spriteListActionBase) {
        size_t i = a - fontListActionBase;
        if (i < listedFonts.size()) {
          selectedFont = listedFonts[i]; creatingFont = false;
          setModalStatus(""); buildEditor();
        }
      } else if (a >= spriteListActionBase && a < spriteListActionBase + 1000) {
        size_t i = a - spriteListActionBase;
        if (i < listedSprites.size()) {
          selectedSprite = listedSprites[i]; creatingSprite = false;
          setModalStatus(""); loadSpriteDraft(); buildEditor();
        }
      } else if (a == browseAction) browse();
      else if (a == browseSpriteAction) browseSpriteDefinition();
      else if (a == browseFontAction) browseFontFile();
      else if (a == newProjectAction) browseNewProject();
      else if (a == pickerCancelAction) {
        if (editor.valid() && !path.empty()) ui.changeView(editor);
        else quitRequested = true;
      }
      else if (a == openAction) { auto in = ui.input(pathInput); if (in) openFile(in->text); }
      else if (a == saveAction) { showSaveConfirmation = true; buildEditor(); }
      else if (a == confirmSaveAction) { showSaveConfirmation = false; save(); }
      else if (a == cancelSaveAction) { showSaveConfirmation = false; buildEditor(); }
      else if (a == backAction) { buildPicker(); ui.changeView(picker); }
      else if (a == newAction) { showNew = true; showFonts = showSprites = false; buildEditor(); }
      else if (a == fontsAction) {
        showFonts = true; showNew = showSprites = false; creatingFont = false;
        setModalStatus(""); buildEditor();
      }
      else if (a == spritesAction) {
        showSprites = true; showNew = showFonts = false; creatingSprite = false;
        setModalStatus(""); loadSpriteDraft(); buildEditor();
      }
      else if (a == modalCancel) { showNew = showFonts = showSprites = false; buildEditor(); }
      else if (a == modalConfirm) { if (!createNewStyle()) buildEditor(); }
      else if (a == previousAction) { if (page) --page; buildEditor(); }
      else if (a == nextAction) { if ((page + 1) * 13 < entries.size()) ++page; buildEditor(); }
      else if (a == applyFontAction) applyFont();
      else if (a == newFontAction) {
        creatingFont = true; setModalStatus(""); buildEditor();
      }
      else if (a == deleteFontAction) deleteFont();
      else if (a == applySpriteAction) applySprite();
      else if (a == newSpriteAction) {
        creatingSprite = true; resetSpriteDraft(); setModalStatus(""); buildEditor();
      }
      else if (a == deleteSpriteAction) deleteSprite();
      else if (a == fontPreviousAction) { if (fontPage) --fontPage; buildEditor(); }
      else if (a == fontNextAction) {
        if ((fontPage + 1) * 8 < listedFonts.size()) ++fontPage;
        buildEditor();
      }
      else if (a == spritePreviousAction) { if (spritePage) --spritePage; buildEditor(); }
      else if (a == spriteNextAction) {
        if ((spritePage + 1) * 8 < listedSprites.size()) ++spritePage;
        buildEditor();
      }
    }
  }
  void pollDialog() {
    std::optional<PickerChoice> chosen;
    {
      std::lock_guard lock(pickerState->mutex);
      chosen.swap(pickerState->choice);
    }
    if (chosen) {
      switch (chosen->kind) {
      case DialogKind::OpenProject: openFile(chosen->path); break;
      case DialogKind::NewProject: createProject(chosen->path); break;
      case DialogKind::SpriteDefinition: selectSpriteDefinition(chosen->path); break;
      case DialogKind::FontFile: selectFontFile(chosen->path); break;
      }
    }
  }
  SDL_AppResult iterate() {
    pollDialog();
    Uint64 now = SDL_GetTicks();
    ui.update(lastTick ? float(now - lastTick) / 1000.f : 0.f);
    lastTick = now;
    ui.prepareStaticText(gpu.renderer(), gpu.getDevice().getWindow(gpu.windowId()), chromeFont);
    auto frame = gpu.renderer().begin();
    if (!frame) return SDL_APP_CONTINUE;
    auto &target = frame->getSwapchainTarget();
    target.clear().color(Color(.06f, .07f, .10f, 1)).beginPass();
    ui.buildRenderCommands();
    ui.submitRenderCommands(gpu.renderer(), *frame, target, gpu.renderer().textures());
    drawSliceGuides(target);
    target.endPass();
    if (!gpu.renderer().render(*frame)) return SDL_APP_FAILURE;
    events();
    return quitRequested ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
  }
};
} // namespace

SDL_AppResult SDL_AppInit(void **state, int argc, char **argv) {
  auto app = std::make_unique<App>();
  if (!app->init()) return SDL_APP_FAILURE;
  if (argc > 1) app->openFile(argv[1]);
  *state = app.release();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppEvent(void *state, SDL_Event *event) {
  auto &app = *static_cast<App *>(state);
  if (event->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
  if (event->type == SDL_EVENT_WINDOW_RESIZED)
    app.setViewport(float(event->window.data1), float(event->window.data2));
  app.ui.processEvent(*event, app.gpu.getDevice().getWindow(app.gpu.windowId()).pointer());
  app.events();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppIterate(void *state) { return static_cast<App *>(state)->iterate(); }
void SDL_AppQuit(void *state, SDL_AppResult) { delete static_cast<App *>(state); }
