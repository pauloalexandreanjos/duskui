#include <duskui/ui_json.hpp>
#include "json_value.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace dusk::ui {
namespace {
using detail::JsonValue;
using detail::JsonParser;

const JsonValue *member(const JsonValue::Object &object, std::string_view key) {
  auto it = object.find(std::string(key));
  return it == object.end() ? nullptr : &it->second;
}

[[noreturn]] void fail(const std::string &where, const std::string &message) {
  throw std::runtime_error(where + ": " + message);
}
void checkKeys(const JsonValue::Object &object,
               std::initializer_list<std::string_view> allowed,
               const std::string &where) {
  for (const auto &[key, value] : object) {
    (void)value;
    if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
      fail(where, "unknown field '" + key + "'");
  }
}

const JsonValue &required(const JsonValue::Object &object, std::string_view key,
                          const std::string &where) {
  auto *value = member(object, key);
  if (!value)
    fail(where, "missing '" + std::string(key) + "'");
  return *value;
}

const JsonValue::Object &asObject(const JsonValue &value,
                                  const std::string &where) {
  if (auto *object = value.object())
    return *object;
  fail(where, "expected object");
}
const JsonValue::Array &asArray(const JsonValue &value,
                                const std::string &where) {
  if (auto *array = value.array())
    return *array;
  fail(where, "expected array");
}
std::string asString(const JsonValue &value, const std::string &where) {
  if (auto *string = value.string())
    return *string;
  fail(where, "expected string");
}
std::string named(const JsonValue::Object &object, std::string_view key,
                  const std::string &where) {
  auto text =
      asString(required(object, key, where), where + "." + std::string(key));
  if (text.empty())
    fail(where, "'" + std::string(key) + "' cannot be empty");
  return text;
}
float asFloat(const JsonValue &value, const std::string &where) {
  auto *number = value.number();
  if (!number || !std::isfinite(*number) ||
      *number < -std::numeric_limits<float>::max() ||
      *number > std::numeric_limits<float>::max())
    fail(where, "expected finite number");
  return static_cast<float>(*number);
}
bool asBool(const JsonValue &value, const std::string &where) {
  if (auto *boolean = value.boolean())
    return *boolean;
  fail(where, "expected boolean");
}
bool optionalBool(const JsonValue::Object &object, std::string_view key,
                  bool fallback, const std::string &where) {
  auto *value = member(object, key);
  return value ? asBool(*value, where + "." + std::string(key)) : fallback;
}
std::array<float, 4> fourNumbers(const JsonValue &value,
                                 const std::string &where) {
  auto &array = asArray(value, where);
  if (array.size() != 4)
    fail(where, "expected four numbers");
  return {asFloat(array[0], where), asFloat(array[1], where),
          asFloat(array[2], where), asFloat(array[3], where)};
}
Color color(const JsonValue &value, const std::string &where) {
  auto values = fourNumbers(value, where);
  for (float channel : values)
    if (channel < 0 || channel > 1)
      fail(where, "color channels must be between 0 and 1");
  return {values[0], values[1], values[2], values[3]};
}
HSVFilter hsvFilter(const JsonValue &value, const std::string &where) {
  const auto &object = asObject(value, where);
  checkKeys(object, {"type", "hueShift", "saturation", "brightness"}, where);
  if (named(object, "type", where) != "hsv")
    fail(where, "expected state filter type 'hsv'");
  HSVFilter filter;
  if (auto *hue = member(object, "hueShift"))
    filter.hueShift = asFloat(*hue, where + ".hueShift");
  if (auto *saturation = member(object, "saturation"))
    filter.saturation = asFloat(*saturation, where + ".saturation");
  if (auto *brightness = member(object, "brightness"))
    filter.brightness = asFloat(*brightness, where + ".brightness");
  if (filter.saturation < 0 || filter.brightness < 0)
    fail(where, "saturation and brightness must be nonnegative");
  return filter;
}
struct Builder {
  UIContext &ui;
  JsonLoadOptions options;
  std::filesystem::path file;
  JsonDocument document;
  FontId font(const JsonValue::Object &object, const std::string &where) {
    auto *value = member(object, "font");
    if (!value)
      return INVALID_FONT;
    auto name = asString(*value, where + ".font");
    auto it = document.fonts.find(name);
    if (it == document.fonts.end())
      fail(where, "unknown font '" + name + "'");
    return it->second;
  }
  void loadFonts(const JsonValue::Object &root) {
    auto *value = member(root, "fonts");
    if (!value) {
      if (member(root, "defaultFont"))
        fail("ui", "defaultFont requires fonts");
      return;
    }
    auto &fonts = asObject(*value, "fonts");
    if (fonts.empty())
      fail("fonts", "at least one font is required");
    std::string glyphName, defaultName;
    for (const auto &[name, definition] : fonts) {
      if (name.empty())
        fail("fonts", "font name cannot be empty");
      auto where = "fonts." + name;
      auto &object = asObject(definition, where);
      checkKeys(object, {"path", "fontsize", "generateGlyphs"}, where);
      named(object, "path", where);
      float size =
          asFloat(required(object, "fontsize", where), where + ".fontsize");
      if (size <= 0)
        fail(where, "fontsize must be positive");
      bool glyphs = optionalBool(object, "generateGlyphs", false, where);
      if (glyphs) {
        if (!glyphName.empty())
          fail(where, "only one font may generate glyphs");
        glyphName = name;
      } else if (defaultName.empty() || name < defaultName) {
        defaultName = name;
      }
    }
    if (!options.renderer)
      fail("fonts", "renderer is required to load fonts");
    for (const auto &[name, definition] : fonts) {
      auto where = "fonts." + name;
      auto &object = asObject(definition, where);
      auto path = file.parent_path() / named(object, "path", where);
      std::error_code error;
      if (!std::filesystem::is_regular_file(path, error))
        fail(where, "font file not found: '" + path.string() + "'");
      auto id = options.renderer->texts().loadFont(
          options.resourcePrefix + name, std::filesystem::absolute(path).string(),
          asFloat(required(object, "fontsize", where), where + ".fontsize"));
      if (id == INVALID_FONT)
        fail(where, "failed to load font '" + path.string() + "'");
      document.fonts.emplace(name, id);
    }
    if (defaultName.empty())
      defaultName = glyphName;
    if (auto *selected = member(root, "defaultFont"))
      defaultName = asString(*selected, "ui.defaultFont");
    auto selected = document.fonts.find(defaultName);
    if (selected == document.fonts.end())
      fail("ui", "unknown defaultFont '" + defaultName + "'");
    document.defaultFont = selected->second;
    if (!glyphName.empty()) {
      document.glyphFont = document.fonts.at(glyphName);
      if (!options.renderer->texts().createAtlas(document.glyphFont))
        fail("fonts." + glyphName, "failed to create glyph atlas");
    }
  }
  ResourceId sprite(const JsonValue::Object &object, const std::string &where) {
    auto name = named(object, "sprite", where);
    auto it = document.resources.find(name);
    if (it == document.resources.end())
      fail(where, "unknown sprite '" + name + "'");
    return it->second;
  }
  void loadSprites(const JsonValue::Object &root) {
    auto *value = member(root, "sprites");
    if (!value)
      return;
    auto &sprites = asObject(*value, "sprites");
    if (!sprites.empty() && !options.renderer)
      fail("sprites", "renderer is required to load sprites");
    bool needsUpload = false;
    for (const auto &[name, entry] : sprites) {
      if (name.empty())
        fail("sprites", "sprite name cannot be empty");
      auto where = "sprites." + name;
      auto &object = asObject(entry, where);
      checkKeys(object, {"definition", "animation"}, where);
      auto definition = named(object, "definition", where);
      auto animation = named(object, "animation", where);
      auto directory = options.spriteDirectory.empty()
                           ? file.parent_path()
                           : options.spriteDirectory;
      auto path = directory / definition;
      // DuskGPU returns false from execute() when no upload pass exists.
      // Reopening a file can reuse every texture, so only execute if a new
      // texture was requested by one of these sprite definitions.
      std::ifstream spriteStream(path, std::ios::binary);
      std::string spriteSource((std::istreambuf_iterator<char>(spriteStream)), {});
      JsonValue spriteRoot;
      JsonParser spriteParser(spriteSource);
      if (spriteParser.parse(spriteRoot) && spriteRoot.object()) {
        auto *texture = member(*spriteRoot.object(), "texture");
        auto *textureName = texture && texture->object()
                                ? member(*texture->object(), "name") : nullptr;
        if (textureName && textureName->string() &&
            !options.renderer->textures().findId(*textureName->string()))
          needsUpload = true;
      }
      auto id = options.renderer->sprites().load(options.resourcePrefix + name, path.string(),
                                                 options.renderer->textures());
      if (id == INVALID_SPRITE_ID)
        fail(where, "failed to load sprite definition '" + path.string() + "'");
      auto resource = ui.createSpriteResource(
          options.renderer->sprites().access(id), animation);
      if (!resource.valid())
        fail(where, "unknown or invalid animation '" + animation + "'");
      document.resources.emplace(name, resource);
    }
    if (needsUpload && !options.renderer->textures().execute())
      fail("sprites", "texture upload failed");
  }
  void loadStyles(const JsonValue::Object &root) {
    auto *value = member(root, "styles");
    if (!value)
      return;
    const auto &groups = asObject(*value, "styles");
    checkKeys(groups,
              {"button", "checkbox", "window", "container", "label", "input", "combo",
               "image", "scrollbar"},
              "styles");
    for (const auto &[category, definitions] : groups) {
      auto &namedStyles = document.styles[category];
      for (const auto &[name, entry] :
           asObject(definitions, "styles." + category)) {
        if (name.empty())
          fail("styles." + category, "style name cannot be empty");
        const auto where = "styles." + category + "." + name;
        const auto &object = asObject(entry, where);
        checkKeys(object,
                  {"type", "color", "sprite", "slice", "dest", "font",
                   "textColor", "states", "indicatorColor", "indicatorSprite",
                   "markColor", "markSprite", "iconColors"},
                  where);
        Style result;
        if (auto *icons = member(object, "iconColors")) {
          if (category != "button") fail(where, "iconColors requires a button style");
          result.iconColors.emplace();
          const auto &colors = asObject(*icons, where + ".iconColors");
          checkKeys(colors, {"normal", "hover", "pressed", "focused", "disabled"},
                    where + ".iconColors");
          for (const auto &[key, destination] :
               {std::pair{"normal", &result.iconColors->normal},
                {"hover", &result.iconColors->hover},
                {"pressed", &result.iconColors->pressed},
                {"focused", &result.iconColors->focused},
                {"disabled", &result.iconColors->disabled}})
            if (auto *value = member(colors, key))
              *destination = color(*value, where + ".iconColors." + key);
        }
        if (category != "checkbox" &&
            (member(object, "markColor") || member(object, "markSprite")))
          fail(where, "mark fields require a checkbox style");
        if (category != "combo" &&
            (member(object, "indicatorColor") || member(object, "indicatorSprite")))
          fail(where, "indicator fields require a combo style");
        if (category == "image" || category == "window" ||
            category == "container" || category == "scrollbar" || category == "checkbox") {
          if (member(object, "font") || member(object, "textColor"))
            fail(where, "font and textColor require a text component");
        }
        result.font = font(object, where);
        if (category == "input" && result.font != INVALID_FONT &&
            result.font != document.glyphFont)
          fail(where, "input font must be the generateGlyphs font");
        if (auto *text = member(object, "textColor"))
          result.text = color(*text, where + ".textColor");
        const auto type = named(object, "type", where);
        auto forbid = [&](std::string_view key) {
          if (member(object, key))
            fail(where, "'" + std::string(key) + "' is not valid for " + type);
        };
        if (type == "none") {
          result.noBackground = true;
          forbid("color");
          forbid("sprite");
          forbid("slice");
          forbid("dest");
        } else if (type == "solid") {
          result.backgroundType = BackgroundType::SolidColor;
          result.backgroundColor =
              color(required(object, "color", where), where + ".color");
          result.normal = result.hover = result.pressed = result.focused =
              result.disabled = result.backgroundColor;
          forbid("sprite");
          forbid("slice");
          forbid("dest");
        } else if (type == "sprite") {
          result.backgroundType = BackgroundType::Texture;
          result.resource = sprite(object, where);
          forbid("color");
          forbid("slice");
          forbid("dest");
        } else if (type == "nine_slice") {
          result.backgroundType = BackgroundType::NineSlice;
          result.nineSlice.resource = sprite(object, where);
          auto slice =
              fourNumbers(required(object, "slice", where), where + ".slice");
          auto dest =
              fourNumbers(required(object, "dest", where), where + ".dest");
          for (float number : slice)
            if (number < 0)
              fail(where, "negative slice size");
          for (float number : dest)
            if (number < 0)
              fail(where, "negative destination slice size");
          result.nineSlice.left = slice[0];
          result.nineSlice.right = slice[1];
          result.nineSlice.top = slice[2];
          result.nineSlice.bottom = slice[3];
          result.nineSlice.destLeft = dest[0];
          result.nineSlice.destRight = dest[1];
          result.nineSlice.destTop = dest[2];
          result.nineSlice.destBottom = dest[3];
          forbid("color");
        } else {
          fail(where, "unknown style type '" + type + "'");
        }
        if (auto *indicatorColor = member(object, "indicatorColor")) {
          if (type != "solid")
            fail(where, "indicatorColor requires a solid combo style");
          result.comboIndicatorColor =
              color(*indicatorColor, where + ".indicatorColor");
        }
        if (auto *markColor = member(object, "markColor")) {
          if (type != "solid") fail(where, "markColor requires a solid checkbox style");
          result.checkboxMarkColor = color(*markColor, where + ".markColor");
        }
        if (auto *markSprite = member(object, "markSprite")) {
          if (type != "sprite" && type != "nine_slice")
            fail(where, "markSprite requires a sprite or nine_slice checkbox style");
          auto name = asString(*markSprite, where + ".markSprite");
          auto sprite = document.resources.find(name);
          if (sprite == document.resources.end())
            fail(where + ".markSprite", "unknown sprite '" + name + "'");
          result.checkboxMarkResource = sprite->second;
        }
        if (auto *indicatorSprite = member(object, "indicatorSprite")) {
          if (type != "sprite" && type != "nine_slice")
            fail(where, "indicatorSprite requires a sprite or nine_slice combo style");
          const auto spriteName =
              asString(*indicatorSprite, where + ".indicatorSprite");
          auto sprite = document.resources.find(spriteName);
          if (sprite == document.resources.end())
            fail(where + ".indicatorSprite", "unknown sprite '" + spriteName + "'");
          result.comboIndicatorResource = sprite->second;
        }
        if (auto *states = member(object, "states")) {
          const auto &values = asObject(*states, where + ".states");
          if (type == "solid" && (category == "button" || category == "input" ||
                                   category == "combo" || category == "checkbox")) {
            checkKeys(values,
                      {"normal", "hover", "pressed", "focused", "disabled"},
                      where + ".states");
            for (const auto &[key, destination] :
                 {std::pair{"normal", &result.normal},
                  {"hover", &result.hover},
                  {"pressed", &result.pressed},
                  {"focused", &result.focused},
                  {"disabled", &result.disabled}}) {
              if (auto *value = member(values, key))
                *destination = color(*value, where + ".states." + key);
            }
          } else if (category == "button" &&
                     (type == "sprite" || type == "nine_slice")) {
            checkKeys(values, {"hover", "pressed", "focused", "disabled"},
                      where + ".states");
            auto state = [&](const char *key, ResourceId &destination,
                             std::optional<HSVFilter> &filter) {
              if (auto *value = member(values, key)) {
                const auto location = where + ".states." + key;
                if (value->object()) {
                  filter = hsvFilter(*value, location);
                } else {
                  auto name = asString(*value, location);
                  auto it = document.resources.find(name);
                  if (it == document.resources.end())
                    fail(location, "unknown sprite '" + name + "'");
                  destination = it->second;
                }
              }
            };
            state("hover", result.hoverResource, result.hoverHSV);
            state("pressed", result.pressedResource, result.pressedHSV);
            state("focused", result.focusedResource, result.focusedHSV);
            state("disabled", result.disabledResource, result.disabledHSV);
          } else {
            fail(where, "states require a button sprite or a solid control style");
          }
        }
        namedStyles.emplace(name, ui.createStyle(result));
      }
    }
  }
};
} // namespace

JsonLoadResult loadUIJson(UIContext &ui, const std::filesystem::path &file,
                          JsonLoadOptions options) {
  try {
    std::ifstream stream(file, std::ios::binary);
    if (!stream)
      fail(file.string(), "cannot open UI JSON");
    const std::string source((std::istreambuf_iterator<char>(stream)),
                             std::istreambuf_iterator<char>());
    if (!stream.good() && !stream.eof())
      fail(file.string(), "cannot read UI JSON");
    JsonValue root;
    JsonParser parser(source);
    if (!parser.parse(root))
      fail(file.string(), parser.error());
    Builder builder{ui, std::move(options), file};
    auto &object = asObject(root, "ui");
    checkKeys(object, {"sprites", "fonts", "defaultFont", "styles"}, "ui");
    builder.loadFonts(object);
    builder.loadSprites(object);
    builder.loadStyles(object);
    return {std::move(builder.document), {}};
  } catch (const std::exception &error) {
    return {{}, error.what()};
  }
}
} // namespace dusk::ui
