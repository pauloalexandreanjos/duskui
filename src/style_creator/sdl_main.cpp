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

constexpr std::array<const char *, 8> categories{
    "button", "window", "container", "label", "input", "combo", "image", "scrollbar"};
constexpr int width = 1280, height = 800;
constexpr uint32_t openAction = 1, browseAction = 2, saveAction = 3,
                   backAction = 4, newAction = 5, fontsAction = 6,
                   modalConfirm = 7, modalCancel = 8, previousAction = 9,
                   nextAction = 10, applyFontAction = 11, newFontAction = 12,
                   deleteFontAction = 13;
constexpr uint32_t styleActionBase = 1000, propertyActionBase = 2000,
                   typeAction = 3000, spriteAction = 3001, fontAction = 3002,
                   categoryAction = 3003, fontSelectionAction = 3004,
                   glyphAction = 3005, defaultFontAction = 3006;

JsonValue value(std::string s) { return JsonValue{std::move(s)}; }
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
struct PickerState { std::mutex mutex; std::optional<std::string> path; };

struct App {
  GraphicsContext gpu;
  UIContext ui;
  FontId chromeFont = INVALID_FONT;
  ResourceId placeholder{}, builtinPlaceholder{};
  JsonDocument document;
  JsonValue root{JsonValue::Object{}};
  fs::path path;
  ViewId picker{}, editor{};
  InputId pathInput{}, newNameInput{}, fontNameInput{}, fontPathInput{}, fontSizeInput{};
  ComboId newCategoryCombo{}, typeCombo{}, spriteCombo{}, fontCombo{}, fontSelectionCombo{}, glyphCombo{}, defaultFontCombo{};
  std::vector<Property> properties;
  ContainerId propertyGroup{};
  float propertyGroupY = 0;
  size_t propertyGroupCount = 0;
  std::vector<Selection> entries;
  std::vector<std::string> spriteOptions, fontOptions, fontSelectionOptions;
  Selection selected{};
  size_t page = 0;
  bool showNew = false, showFonts = false, dirty = false, creatingFont = false;
  std::string status;
  std::string selectedFont;
  std::shared_ptr<PickerState> pickerState = std::make_shared<PickerState>();
  Uint64 lastTick = 0;
  StyleId dark{}, panel{}, field{}, accent{}, selectedStyle{}, red{};

  static void dialogCallback(void *userdata, const char *const *files, int) {
    std::unique_ptr<std::shared_ptr<PickerState>> state(
        static_cast<std::shared_ptr<PickerState> *>(userdata));
    if (files && files[0]) {
      std::lock_guard lock((*state)->mutex);
      (*state)->path = files[0];
    }
  }
  void browse() {
    static const SDL_DialogFileFilter filter[] = {{"UI JSON", "json"}};
    auto *state = new std::shared_ptr<PickerState>(pickerState);
    SDL_ShowOpenFileDialog(dialogCallback, state,
        gpu.getDevice().getWindow(gpu.windowId()).pointer(), filter, 1, nullptr, false);
  }
  StyleId solid(Color c, Color text = Color::white()) {
    Style s;
    s.backgroundType = BackgroundType::SolidColor;
    s.backgroundColor = s.normal = s.hover = s.pressed = s.focused = s.disabled = c;
    s.text = text;
    s.font = chromeFont;
    return ui.createStyle(s);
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
  void label(ContainerId parent, std::string text, float x, float y,
             float w, float h, Color c = Color::white()) {
    auto id = ui.createLabel(std::move(text));
    ui.setLabelFont(id, chromeFont);
    ui.setLabelColor(id, c);
    ui.addLabel(parent, id, Layer::Inner, p(x, y, w, h));
  }
  void button(ContainerId parent, std::string text, uint32_t action,
              float x, float y, float w, float h, StyleId style = {}) {
    auto id = ui.createButton(std::move(text), action);
    ui.setButtonFont(id, chromeFont);
    ui.setButtonStyle(id, style.valid() ? style : field);
    ui.addButton(parent, id, Layer::Inner, p(x, y, w, h));
  }
  InputId input(ContainerId parent, std::string text, uint32_t action,
                float x, float y, float w, float h) {
    auto id = ui.createInput("", action);
    ui.setInputFont(id, chromeFont);
    ui.setInputStyle(id, field);
    ui.setInputText(id, std::move(text));
    ui.addInput(parent, id, Layer::Inner, p(x, y, w, h));
    return id;
  }
  ComboId combo(ContainerId parent, std::vector<std::string> items, uint32_t action,
                float x, float y, float w, float h) {
    if (items.empty()) items.push_back("(none)");
    auto id = ui.createCombo(std::move(items), action, 7);
    ui.setComboFont(id, chromeFont);
    ui.setComboStyle(id, field);
    ui.addCombo(parent, id, Layer::Inner, p(x, y, w, h));
    return id;
  }
  bool init() {
    if (!gpu.init(width, height, std::string(DUSKUI_ASSET_ROOT) +
                                   "/external/duskgpu/shaders")) return false;
    ui.setViewport(width, height);
    chromeFont = gpu.renderer().texts().loadFont("__style_creator_ui__",
        std::string(DUSKUI_ASSET_ROOT) + "/external/duskgpu/assets/AvQest.ttf", 18);
    if (chromeFont == INVALID_FONT || !gpu.renderer().texts().createAtlas(chromeFont)) return false;
    dark = solid(Color(.09f, .11f, .15f, 1));
    panel = solid(Color(.14f, .17f, .22f, 1));
    field = solid(Color(.21f, .25f, .32f, 1));
    accent = solid(Color(.14f, .38f, .54f, 1));
    selectedStyle = solid(Color(.19f, .42f, .60f, 1));
    red = solid(Color(.48f, .18f, .18f, 1));
    buildPicker();
    ui.changeView(picker);
    return true;
  }
  void buildPicker() {
    if (picker.valid()) ui.destroyView(picker);
    picker = ui.createView("Open UI file");
    auto rootBox = ui.rootContainer(picker);
    box(rootBox, 0, 0, width, height, dark);
    auto card = box(rootBox, 280, 190, 720, 420, panel);
    label(card, "DuskUI Style Creator", 36, 30, 640, 44);
    label(card, "Open a UI resource JSON file", 36, 100, 640, 32);
    pathInput = input(card, path.empty() ? "" : path.string(), 0, 36, 150, 500, 44);
    button(card, "Browse...", browseAction, 546, 150, 140, 44, accent);
    button(card, "Open", openAction, 36, 220, 200, 48, accent);
    label(card, status, 36, 300, 650, 80, Color(.95f, .7f, .65f, 1));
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
    // demo uses the configured build sprite directory.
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
      if (!builtinPlaceholder.valid()) {
        auto sprite = gpu.renderer().sprites().load("__style_creator_placeholder__",
            std::string(DUSKUI_SPRITE_ROOT) + "/gameplay_image.json",
            gpu.renderer().textures());
        if (sprite != INVALID_SPRITE_ID) {
          builtinPlaceholder = ui.createSpriteResource(
              gpu.renderer().sprites().access(sprite), "idle");
          gpu.renderer().textures().execute();
        }
      }
      placeholder = builtinPlaceholder;
    }
    root = std::move(parsed);
    path = std::move(target);
    dirty = false;
    showNew = showFonts = false;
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
      }
    }
    if (auto it = def->find("textColor"); it != def->end()) result.text = color(it->second);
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
      label(parent, "Sprite", 16, y, 108, 32);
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
    if (type == "solid" && (selected.category == "button" ||
                             selected.category == "input" || selected.category == "combo")) {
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
  }
  void buildPreview(ContainerId parent) {
    auto *def = selectedDefinition();
    if (!def) { label(parent, "Create a style to begin", 46, 80, 500, 40); return; }
    StyleId sid = document.styles.at(selected.category).at(selected.name);
    auto category = selected.category;
    label(parent, "Preview", 28, 20, 420, 36);
    auto stage = box(parent, 28, 72, 544, 420, field);
    if (category == "button") {
      auto id = ui.createButton("Example button", 0);
      ui.setButtonStyle(id, sid);
      ui.setButtonFont(id, ui.style(sid)->font);
      ui.addButton(stage, id, Layer::Inner, p(122, 165, 300, 68));
    } else if (category == "label") {
      auto id = ui.createLabel("Example label");
      ui.setLabelStyle(id, sid);
      ui.setLabelFont(id, ui.style(sid)->font);
      ui.addLabel(stage, id, Layer::Inner, p(112, 176, 320, 60));
    } else if (category == "input") {
      auto id = ui.createInput("Type here");
      ui.setInputStyle(id, sid);
      ui.setInputFont(id, document.glyphFont == INVALID_FONT ? chromeFont : document.glyphFont);
      ui.addInput(stage, id, Layer::Inner, p(112, 176, 320, 52));
    } else if (category == "combo") {
      auto id = ui.createCombo({"First option", "Second option", "Third option"}, 0);
      ui.setComboStyle(id, sid);
      ui.setComboFont(id, ui.style(sid)->font);
      ui.addCombo(stage, id, Layer::Inner, p(112, 176, 320, 52));
    } else if (category == "image") {
      if (placeholder.valid()) {
        auto sample = ui.createImage(placeholder);
        ui.setImageStyle(sample, sid);
        ui.addImage(stage, sample, Layer::Inner, p(118, 88, 150, 260));
        auto reference = ui.createImage(placeholder);
        ui.addImage(stage, reference, Layer::Inner, p(290, 88, 135, 260));
        label(stage, "Styled", 118, 356, 150, 32);
        label(stage, "Placeholder", 290, 356, 180, 32);
      } else label(stage, "Example image", 150, 176, 260, 48);
    } else if (category == "scrollbar") {
      auto sample = box(stage, 132, 82, 280, 260, panel);
      ui.setScrollable(sample, true);
      ui.setScrollbarStyles(sample, sid, sid);
      for (int i = 0; i < 10; ++i)
        label(sample, "Scrollable row " + std::to_string(i + 1), 12, float(i * 44), 220, 30);
    } else {
      auto sample = box(stage, 112, 105, 320, 210, sid);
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
    label(r, path.filename().string() + (dirty ? " *" : ""), 340, 12, 410, 42);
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
             14, 60 + float((i % perPage) * 46), 246, 40, active ? selectedStyle : field);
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
    ui.changeView(editor);
  }
  void buildNewModal(ContainerId r) {
    auto shield = box(r, 0, 0, width, height, dark);
    ui.setHitBackground(shield, true);
    auto dialog = box(r, 350, 205, 580, 350, dark);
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
    auto shield = box(r, 0, 0, width, height, dark);
    ui.setHitBackground(shield, true);
    auto dialog = box(r, 310, 120, 660, 560, dark);
    label(dialog, "Fonts", 24, 18, 500, 36);
    auto names = sortedKeys(fonts());
    if (selectedFont.empty() && !names.empty() && !creatingFont) selectedFont = names.front();
    fontSelectionOptions.clear();
    if (!selectedFont.empty()) fontSelectionOptions.push_back(selectedFont);
    for (auto &name : names) if (name != selectedFont) fontSelectionOptions.push_back(name);
    label(dialog, "Existing", 24, 70, 136, 32);
    fontSelectionCombo = combo(dialog, fontSelectionOptions, fontSelectionAction, 170, 70, 450, 36);
    auto it = fonts().find(selectedFont);
    JsonValue::Object *def = creatingFont || it == fonts().end() ? nullptr : it->second.object();
    label(dialog, "Name", 24, 126, 136, 32);
    fontNameInput = input(dialog, creatingFont ? "" : selectedFont, 0, 170, 126, 450, 36);
    label(dialog, "Path", 24, 178, 136, 32);
    fontPathInput = input(dialog, def ? string(*def, "path") : "", 0, 170, 178, 450, 36);
    label(dialog, "Size", 24, 230, 136, 32);
    fontSizeInput = input(dialog, def ? numeric(number(*def, "fontsize", 18)) : "18", 0,
                          170, 230, 450, 36);
    std::vector<std::string> glyphs{"No", "Yes"};
    if (def && def->contains("generateGlyphs") && def->at("generateGlyphs").boolean() &&
        *def->at("generateGlyphs").boolean()) std::swap(glyphs[0], glyphs[1]);
    label(dialog, "Editable glyphs", 24, 282, 136, 32);
    glyphCombo = combo(dialog, glyphs, glyphAction, 170, 282, 450, 36);
    std::vector<std::string> defaults;
    auto currentDefault = defaultFontName();
    if (!currentDefault.empty()) defaults.push_back(currentDefault);
    for (auto &name : names) if (name != currentDefault) defaults.push_back(name);
    label(dialog, "Default", 24, 334, 136, 32);
    defaultFontCombo = combo(dialog, defaults, defaultFontAction, 170, 334, 450, 36);
    button(dialog, "New", newFontAction, 24, 414, 105, 42);
    button(dialog, "Delete", deleteFontAction, 142, 414, 105, 42, red);
    button(dialog, "Apply", applyFontAction, 382, 414, 112, 42, accent);
    button(dialog, "Close", modalCancel, 506, 414, 112, 42);
    label(dialog, status, 24, 480, 590, 48, Color(.9f, .8f, .65f, 1));
  }
  void changePaint(std::string type) {
    auto *def = selectedDefinition();
    if (!def) return;
    def->erase("color"); def->erase("sprite"); def->erase("slice");
    def->erase("dest"); def->erase("states");
    (*def)["type"] = value(type);
    if (type == "solid") (*def)["color"] = rgba(0,0,0,1);
    if (type == "sprite" || type == "nine_slice") {
      std::vector<std::string> names;
      if (auto it = object(root).find("sprites"); it != object(root).end())
        names = sortedKeys(object(it->second));
      if (names.empty()) { status = "Add a sprite definition before using sprite paint";
        (*def)["type"] = value("solid"); (*def)["color"] = rgba(0,0,0,1); }
      else {
        (*def)["sprite"] = value(names.front());
        if (type == "nine_slice") {
          (*def)["slice"] = rgba(0,0,0,0);
          (*def)["dest"] = rgba(0,0,0,0);
        }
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
    if (!n || *n < 0 || (prop.key == "color" || prop.key == "textColor" ||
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
      if (!entry.array()) entry = rgba(0,0,0,0);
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
    if (newName.empty()) { status = "Font name is required"; return false; }
    auto parsedSize = parseNumber(size->text);
    if (!parsedSize || *parsedSize <= 0) { status = "Font size must be positive"; return false; }
    if ((creatingFont || newName != selectedFont) && fonts().contains(newName)) {
      status = "Font name already exists"; return false;
    }
    fs::path fontFile = path.parent_path() / fontPath->text;
    std::error_code ec;
    if (!fs::is_regular_file(fontFile, ec)) { status = "Font file not found"; return false; }
    bool glyph = ui.combo(glyphCombo)->items[ui.combo(glyphCombo)->selected] == "Yes";
    if (!glyph && !creatingFont && document.fonts.contains(selectedFont) &&
        document.glyphFont == document.fonts.at(selectedFont)) {
      for (auto &[styleName, entry] : object(styles()["input"]))
        if (string(object(entry), "font") == selectedFont) {
          status = "Input styles still use this editable font"; return false;
        }
    }
    if (glyph) for (auto &[other, def] : fonts()) if ((creatingFont || other != selectedFont) &&
        object(def).contains("generateGlyphs") && object(def).at("generateGlyphs").boolean() &&
        *object(def).at("generateGlyphs").boolean()) {
      status = "Only one font may generate glyphs"; return false;
    }
    static uint64_t serial = 0;
    auto id = gpu.renderer().texts().loadFont("__style_creator_edited_" + std::to_string(++serial),
                   fs::absolute(fontFile).string(), float(*parsedSize));
    if (id == INVALID_FONT || (glyph && !gpu.renderer().texts().createAtlas(id))) {
      status = "Could not load font"; return false;
    }
    auto oldName = creatingFont ? std::string{} : selectedFont;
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
      r["defaultFont"] = value(chosenName);
    }
    document.defaultFont = document.fonts.at(string(r, "defaultFont"));
    for (auto &[category, defs] : styles())
      for (auto &[styleName, entry] : object(defs)) makeStyle({category, styleName});
    selectedFont = newName;
    creatingFont = false;
    dirty = true;
    status = "Font updated";
    buildEditor();
    return true;
  }
  void deleteFont() {
    if (!fonts().contains(selectedFont)) return;
    if (fonts().size() <= 1) { status = "At least one font is required"; return; }
    for (auto &[category, defs] : styles()) for (auto &[styleName, entry] : object(defs))
      if (string(object(entry), "font") == selectedFont) {
        status = "Font is used by " + category + " / " + styleName; return;
      }
    auto fallback = sortedKeys(fonts());
    fallback.erase(std::remove(fallback.begin(), fallback.end(), selectedFont), fallback.end());
    if (string(object(root), "defaultFont") == selectedFont) {
      object(root)["defaultFont"] = value(fallback.front());
      document.defaultFont = document.fonts.at(fallback.front());
    }
    if (document.glyphFont == document.fonts.at(selectedFont)) document.glyphFont = INVALID_FONT;
    fonts().erase(selectedFont);
    document.fonts.erase(selectedFont);
    for (auto &[category, defs] : styles())
      for (auto &[styleName, entry] : object(defs)) makeStyle({category, styleName});
    selectedFont = fallback.front();
    dirty = true;
    status = "Font removed";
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
        if (a == fontAction) {
          auto c = ui.combo(fontCombo); auto *d = selectedDefinition();
          if (c && d) { (*d)["font"] = value(c->items[c->selected]); makeStyle(selected); dirty = true; buildEditor(); }
          continue;
        }
        if (a == fontSelectionAction) {
          auto c = ui.combo(fontSelectionCombo); if (c) {
            selectedFont = c->items[c->selected]; creatingFont = false; buildEditor(); }
          continue;
        }
        if (a == defaultFontAction) {
          auto c = ui.combo(defaultFontCombo);
          if (c) { object(root)["defaultFont"] = value(c->items[c->selected]);
            document.defaultFont = document.fonts.at(c->items[c->selected]);
            for (auto &[category, defs] : styles())
              for (auto &[styleName, entry] : object(defs)) makeStyle({category, styleName});
            dirty = true; status = "Default font updated"; buildEditor(); }
          continue;
        }
      }
      if (event.type != UIEventType::Click) continue;
      if (a >= styleActionBase && a < propertyActionBase) {
        size_t i = a - styleActionBase;
        if (i < entries.size()) { selected = entries[i]; buildEditor(); }
      } else if (a == browseAction) browse();
      else if (a == openAction) { auto in = ui.input(pathInput); if (in) openFile(in->text); }
      else if (a == saveAction) save();
      else if (a == backAction) { buildPicker(); ui.changeView(picker); }
      else if (a == newAction) { showNew = true; showFonts = false; buildEditor(); }
      else if (a == fontsAction) { showFonts = true; showNew = false; creatingFont = false; buildEditor(); }
      else if (a == modalCancel) { showNew = showFonts = false; buildEditor(); }
      else if (a == modalConfirm) { if (!createNewStyle()) buildEditor(); }
      else if (a == previousAction) { if (page) --page; buildEditor(); }
      else if (a == nextAction) { if ((page + 1) * 13 < entries.size()) ++page; buildEditor(); }
      else if (a == applyFontAction) { if (!applyFont()) buildEditor(); }
      else if (a == newFontAction) { creatingFont = true; buildEditor(); }
      else if (a == deleteFontAction) deleteFont();
    }
  }
  void pollDialog() {
    std::optional<std::string> chosen;
    {
      std::lock_guard lock(pickerState->mutex);
      chosen.swap(pickerState->path);
    }
    if (chosen) openFile(*chosen);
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
    target.endPass();
    if (!gpu.renderer().render(*frame)) return SDL_APP_FAILURE;
    events();
    return SDL_APP_CONTINUE;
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
    app.ui.setViewport(float(event->window.data1), float(event->window.data2));
  app.ui.processEvent(*event, app.gpu.getDevice().getWindow(app.gpu.windowId()).pointer());
  app.events();
  return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppIterate(void *state) { return static_cast<App *>(state)->iterate(); }
void SDL_AppQuit(void *state, SDL_AppResult) { delete static_cast<App *>(state); }
