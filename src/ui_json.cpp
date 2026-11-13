#include <duskui/ui_json.hpp>

#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <variant>

namespace dusk::ui {
namespace {
struct JsonValue {
  using Array = std::vector<JsonValue>;
  using Object = std::unordered_map<std::string, JsonValue>;
  using Value = std::variant<std::nullptr_t, bool, double, std::string, Array,
                             Object>;
  Value value;

  const Object *object() const { return std::get_if<Object>(&value); }
  const Array *array() const { return std::get_if<Array>(&value); }
  const std::string *string() const { return std::get_if<std::string>(&value); }
  const double *number() const { return std::get_if<double>(&value); }
  const bool *boolean() const { return std::get_if<bool>(&value); }
};

class JsonParser {
public:
  explicit JsonParser(std::string_view input) : m_input(input) {}

  bool parse(JsonValue &value) {
    skipWhitespace();
    if (!parseValue(value, 0)) return false;
    skipWhitespace();
    if (m_position != m_input.size()) return fail("unexpected trailing data");
    return true;
  }

  const std::string &error() const { return m_error; }

private:
  bool fail(std::string_view message) {
    if (m_error.empty()) {
      m_error = std::string(message) + " at byte " +
                std::to_string(m_position);
    }
    return false;
  }

  void skipWhitespace() {
    while (m_position < m_input.size()) {
      const char c = m_input[m_position];
      if (c != ' ' && c != '\n' && c != '\r' && c != '\t') break;
      ++m_position;
    }
  }

  bool consume(char expected) {
    skipWhitespace();
    if (m_position >= m_input.size() || m_input[m_position] != expected) {
      return false;
    }
    ++m_position;
    return true;
  }

  static void appendUtf8(std::string &output, Uint32 codepoint) {
    if (codepoint <= 0x7F) {
      output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FF) {
      output.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else if (codepoint <= 0xFFFF) {
      output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
      output.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
  }

  bool parseHexQuad(Uint32 &value) {
    if (m_position + 4 > m_input.size()) return fail("incomplete unicode escape");
    value = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = m_input[m_position++];
      value <<= 4;
      if (c >= '0' && c <= '9') value |= static_cast<Uint32>(c - '0');
      else if (c >= 'a' && c <= 'f') value |= static_cast<Uint32>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') value |= static_cast<Uint32>(c - 'A' + 10);
      else return fail("invalid unicode escape");
    }
    return true;
  }

  bool parseString(std::string &output) {
    if (!consume('"')) return fail("expected string");
    while (m_position < m_input.size()) {
      const unsigned char c = static_cast<unsigned char>(m_input[m_position++]);
      if (c == '"') return true;
      if (c < 0x20) return fail("control character in string");
      if (c != '\\') {
        output.push_back(static_cast<char>(c));
        continue;
      }
      if (m_position >= m_input.size()) return fail("incomplete escape");
      switch (m_input[m_position++]) {
      case '"': output.push_back('"'); break;
      case '\\': output.push_back('\\'); break;
      case '/': output.push_back('/'); break;
      case 'b': output.push_back('\b'); break;
      case 'f': output.push_back('\f'); break;
      case 'n': output.push_back('\n'); break;
      case 'r': output.push_back('\r'); break;
      case 't': output.push_back('\t'); break;
      case 'u': {
        Uint32 codepoint = 0;
        if (!parseHexQuad(codepoint)) return false;
        if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
          if (m_position + 2 > m_input.size() || m_input[m_position] != '\\' ||
              m_input[m_position + 1] != 'u') {
            return fail("missing low surrogate");
          }
          m_position += 2;
          Uint32 low = 0;
          if (!parseHexQuad(low)) return false;
          if (low < 0xDC00 || low > 0xDFFF) return fail("invalid low surrogate");
          codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (low - 0xDC00);
        } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
          return fail("unexpected low surrogate");
        }
        appendUtf8(output, codepoint);
        break;
      }
      default: return fail("invalid string escape");
      }
    }
    return fail("unterminated string");
  }

  bool parseNumber(JsonValue &value) {
    const std::size_t start = m_position;
    if (m_input[m_position] == '-') ++m_position;
    if (m_position >= m_input.size()) return fail("invalid number");
    if (m_input[m_position] == '0') {
      ++m_position;
    } else {
      if (m_input[m_position] < '1' || m_input[m_position] > '9')
        return fail("invalid number");
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9') ++m_position;
    }
    if (m_position < m_input.size() && m_input[m_position] == '.') {
      ++m_position;
      const std::size_t fractionStart = m_position;
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9') ++m_position;
      if (fractionStart == m_position) return fail("invalid number fraction");
    }
    if (m_position < m_input.size() &&
        (m_input[m_position] == 'e' || m_input[m_position] == 'E')) {
      ++m_position;
      if (m_position < m_input.size() &&
          (m_input[m_position] == '+' || m_input[m_position] == '-')) ++m_position;
      const std::size_t exponentStart = m_position;
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9') ++m_position;
      if (exponentStart == m_position) return fail("invalid number exponent");
    }
    double number = 0.0;
    const auto parsed = std::from_chars(m_input.data() + start,
                                        m_input.data() + m_position, number);
    if (parsed.ec != std::errc{} || !std::isfinite(number))
      return fail("number out of range");
    value.value = number;
    return true;
  }

  bool parseValue(JsonValue &value, std::size_t depth) {
    if (depth > 64) return fail("maximum nesting depth exceeded");
    skipWhitespace();
    if (m_position >= m_input.size()) return fail("unexpected end of input");
    const char c = m_input[m_position];
    if (c == '{') {
      ++m_position;
      JsonValue::Object object;
      skipWhitespace();
      if (consume('}')) { value.value = std::move(object); return true; }
      while (true) {
        std::string key;
        if (!parseString(key) || !consume(':')) return fail("invalid object member");
        JsonValue member;
        if (!parseValue(member, depth + 1)) return false;
        if (!object.emplace(std::move(key), std::move(member)).second)
          return fail("duplicate object key");
        if (consume('}')) break;
        if (!consume(',')) return fail("expected comma in object");
      }
      value.value = std::move(object);
      return true;
    }
    if (c == '[') {
      ++m_position;
      JsonValue::Array array;
      skipWhitespace();
      if (consume(']')) { value.value = std::move(array); return true; }
      while (true) {
        JsonValue element;
        if (!parseValue(element, depth + 1)) return false;
        array.emplace_back(std::move(element));
        if (consume(']')) break;
        if (!consume(',')) return fail("expected comma in array");
      }
      value.value = std::move(array);
      return true;
    }
    if (c == '"') {
      std::string string;
      if (!parseString(string)) return false;
      value.value = std::move(string);
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(value);
    if (m_input.substr(m_position, 4) == "true") {
      m_position += 4; value.value = true; return true;
    }
    if (m_input.substr(m_position, 5) == "false") {
      m_position += 5; value.value = false; return true;
    }
    if (m_input.substr(m_position, 4) == "null") {
      m_position += 4; value.value = nullptr; return true;
    }
    return fail("invalid value");
  }

  std::string_view m_input;
  std::size_t m_position = 0;
  std::string m_error;
};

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

const JsonValue &required(const JsonValue::Object &object,
                          std::string_view key, const std::string &where) {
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
  auto text = asString(required(object, key, where), where + "." +
                                                          std::string(key));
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
uint32_t asUint(const JsonValue &value, const std::string &where) {
  auto *number = value.number();
  if (!number || *number < 0 || *number > UINT32_MAX ||
      std::floor(*number) != *number)
    fail(where, "expected unsigned integer");
  return static_cast<uint32_t>(*number);
}
bool asBool(const JsonValue &value, const std::string &where) {
  if (auto *boolean = value.boolean())
    return *boolean;
  fail(where, "expected boolean");
}
std::string optionalString(const JsonValue::Object &object,
                           std::string_view key, std::string fallback,
                           const std::string &where) {
  auto *value = member(object, key);
  return value ? asString(*value, where + "." + std::string(key)) : fallback;
}
bool optionalBool(const JsonValue::Object &object, std::string_view key,
                  bool fallback, const std::string &where) {
  auto *value = member(object, key);
  return value ? asBool(*value, where + "." + std::string(key)) : fallback;
}
uint32_t optionalUint(const JsonValue::Object &object, std::string_view key,
                      uint32_t fallback, const std::string &where) {
  auto *value = member(object, key);
  return value ? asUint(*value, where + "." + std::string(key)) : fallback;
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
Alignment alignment(std::string text, const std::string &where) {
  if (text == "start") return Alignment::Start;
  if (text == "center") return Alignment::Center;
  if (text == "end") return Alignment::End;
  fail(where, "unknown alignment '" + text + "'");
}
Placement placement(const JsonValue &value, const std::string &where) {
  auto &object = asObject(value, where);
  checkKeys(object, {"x", "y", "width", "height", "align_x", "align_y",
                     "visible", "enabled"}, where);
  Placement result;
  result.x = asFloat(required(object, "x", where), where + ".x");
  result.y = asFloat(required(object, "y", where), where + ".y");
  result.width = asFloat(required(object, "width", where), where + ".width");
  result.height = asFloat(required(object, "height", where), where + ".height");
  if (result.width < 0 || result.height < 0)
    fail(where, "width and height must be nonnegative");
  result.alignX = alignment(optionalString(object, "align_x", "start", where),
                            where + ".align_x");
  result.alignY = alignment(optionalString(object, "align_y", "start", where),
                            where + ".align_y");
  result.visible = optionalBool(object, "visible", true, where);
  result.enabled = optionalBool(object, "enabled", true, where);
  return result;
}
Layer layer(const JsonValue::Object &object, const std::string &where) {
  auto text = optionalString(object, "layer", "inner", where);
  if (text == "inner") return Layer::Inner;
  if (text == "outer") return Layer::Outer;
  fail(where, "unknown layer '" + text + "'");
}
bool included(const JsonValue::Object &object, int scenario,
              const std::string &where) {
  auto *value = member(object, "scenarios");
  if (!value) return true;
  auto &array = asArray(*value, where + ".scenarios");
  if (array.empty()) fail(where, "scenarios cannot be empty");
  bool found = false;
  for (const auto &entry : array)
    found |= asUint(entry, where + ".scenarios") ==
             static_cast<uint32_t>(scenario);
  return found;
}

struct Builder {
  UIContext &ui;
  JsonLoadOptions options;
  std::filesystem::path file;
  JsonDocument document;
  std::unordered_set<std::string> ids;

  void registerId(const std::string &id, const std::string &where) {
    if (!ids.insert(id).second)
      fail(where, "duplicate component id '" + id + "'");
  }
  FontId font(const JsonValue::Object &object, const std::string &where) {
    auto *value = member(object, "font");
    if (!value) return INVALID_FONT;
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
    if (fonts.empty()) fail("fonts", "at least one font is required");
    std::string glyphName, defaultName;
    for (const auto &[name, definition] : fonts) {
      if (name.empty()) fail("fonts", "font name cannot be empty");
      auto where = "fonts." + name;
      auto &object = asObject(definition, where);
      checkKeys(object, {"path", "fontsize", "generateGlyphs"}, where);
      named(object, "path", where);
      float size = asFloat(required(object, "fontsize", where),
                           where + ".fontsize");
      if (size <= 0) fail(where, "fontsize must be positive");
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
          name, std::filesystem::absolute(path).string(),
          asFloat(required(object, "fontsize", where), where + ".fontsize"));
      if (id == INVALID_FONT)
        fail(where, "failed to load font '" + path.string() + "'");
      document.fonts.emplace(name, id);
    }
    if (defaultName.empty()) defaultName = glyphName;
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
  StyleId style(const JsonValue::Object &object, const std::string &where) {
    auto *value = member(object, "style");
    if (!value) return {};
    auto name = asString(*value, where + ".style");
    auto it = document.styles.find(name);
    if (it == document.styles.end())
      fail(where, "unknown style '" + name + "'");
    return it->second;
  }
  ResourceId sprite(const JsonValue::Object &object,
                    const std::string &where) {
    auto name = named(object, "sprite", where);
    auto it = document.resources.find(name);
    if (it == document.resources.end())
      fail(where, "unknown sprite '" + name + "'");
    return it->second;
  }
  void loadSprites(const JsonValue::Object &root) {
    auto *value = member(root, "sprites");
    if (!value) return;
    auto &sprites = asObject(*value, "sprites");
    if (!sprites.empty() && !options.renderer)
      fail("sprites", "renderer is required to load sprites");
    for (const auto &[name, entry] : sprites) {
      if (name.empty()) fail("sprites", "sprite name cannot be empty");
      auto where = "sprites." + name;
      auto &object = asObject(entry, where);
      checkKeys(object, {"definition", "animation"}, where);
      auto definition = named(object, "definition", where);
      auto animation = named(object, "animation", where);
      auto directory = options.spriteDirectory.empty()
                           ? file.parent_path() : options.spriteDirectory;
      auto path = directory / definition;
      auto id = options.renderer->sprites().load(name, path.string(),
                                                  options.renderer->textures());
      if (id == INVALID_SPRITE_ID)
        fail(where, "failed to load sprite definition '" + path.string() + "'");
      auto resource = ui.createSpriteResource(options.renderer->sprites().access(id),
                                               animation);
      if (!resource.valid())
        fail(where, "unknown or invalid animation '" + animation + "'");
      document.resources.emplace(name, resource);
    }
    if (!sprites.empty() && !options.renderer->textures().execute())
      fail("sprites", "texture upload failed");
  }
  void loadStyles(const JsonValue::Object &root) {
    auto *value = member(root, "styles");
    if (!value) return;
    for (const auto &[name, entry] : asObject(*value, "styles")) {
      if (name.empty()) fail("styles", "style name cannot be empty");
      auto where = "styles." + name;
      auto &object = asObject(entry, where);
      checkKeys(object, {"normal", "hover", "pressed", "focused",
                         "disabled", "text", "background", "font"}, where);
      Style result;
      result.font = font(object, where);
      for (const auto &[key, destination] : {
               std::pair{"normal", &result.normal},
               {"hover", &result.hover}, {"pressed", &result.pressed},
               {"focused", &result.focused}, {"disabled", &result.disabled},
               {"text", &result.text}}) {
        if (auto *channel = member(object, key))
          *destination = color(*channel, where + "." + key);
      }
      if (auto *background = member(object, "background")) {
        auto &bg = asObject(*background, where + ".background");
        checkKeys(bg, {"type", "color", "sprite", "slice", "dest"},
                  where + ".background");
        auto type = named(bg, "type", where + ".background");
        if (type == "solid") {
          result.backgroundType = BackgroundType::SolidColor;
          result.backgroundColor = color(required(bg, "color", where),
                                          where + ".background.color");
        } else if (type == "texture") {
          result.backgroundType = BackgroundType::Texture;
          result.resource = sprite(bg, where + ".background");
        } else if (type == "nine_slice") {
          result.backgroundType = BackgroundType::NineSlice;
          result.nineSlice.resource = sprite(bg, where + ".background");
          auto slice = fourNumbers(required(bg, "slice", where),
                                   where + ".background.slice");
          auto dest = fourNumbers(required(bg, "dest", where),
                                  where + ".background.dest");
          for (float number : slice)
            if (number < 0) fail(where, "negative slice size");
          for (float number : dest)
            if (number < 0) fail(where, "negative destination slice size");
          result.nineSlice.left = slice[0];
          result.nineSlice.right = slice[1];
          result.nineSlice.top = slice[2];
          result.nineSlice.bottom = slice[3];
          result.nineSlice.destLeft = dest[0];
          result.nineSlice.destRight = dest[1];
          result.nineSlice.destTop = dest[2];
          result.nineSlice.destBottom = dest[3];
        } else if (type != "none") {
          fail(where, "unknown background type '" + type + "'");
        }
      }
      document.styles.emplace(name, ui.createStyle(result));
    }
  }
  void properties(ContainerId id, const JsonValue::Object &object,
                  const std::string &where) {
    ui.setContainerAction(id, optionalUint(object, "action", 0, where));
    auto s = style(object, where);
    if (s.valid()) ui.setContainerStyle(id, s);
    if (auto *value = member(object, "margins")) {
      auto numbers = fourNumbers(*value, where + ".margins");
      Insets m;
      for (float number : numbers)
        if (number < 0 || double(number) > double(INT32_MAX) ||
            std::floor(number) != number)
          fail(where, "margins must be nonnegative integers");
      m.top = static_cast<int32_t>(numbers[0]);
      m.bottom = static_cast<int32_t>(numbers[1]);
      m.left = static_cast<int32_t>(numbers[2]);
      m.right = static_cast<int32_t>(numbers[3]);
      ui.setMargins(id, m);
    }
    ui.setScrollable(id, optionalBool(object, "scrollable", false, where));
    ui.setResizable(id, optionalBool(object, "resizable", false, where));
    ui.setFollowParentResize(
        id, optionalBool(object, "follow_parent_resize", false, where));
    ui.setDraggable(id, optionalBool(object, "draggable", false, where));
    ui.setHitBackground(id, optionalBool(object, "hit_background", false, where));
    if (auto *value = member(object, "drag_region")) {
      auto numbers = fourNumbers(*value, where + ".drag_region");
      if (numbers[2] < 0 || numbers[3] < 0 ||
          !ui.setDragRegion(id, {numbers[0], numbers[1], numbers[2], numbers[3]}))
        fail(where, "invalid drag region");
    }
    if (auto *value = member(object, "size_limits")) {
      auto numbers = fourNumbers(*value, where + ".size_limits");
      for (float number : numbers)
        if (number < 0) fail(where, "negative size limit");
      if (!ui.setSizeLimits(id, numbers[0], numbers[1], numbers[2], numbers[3]))
        fail(where, "invalid size limits");
    }
  }
  void validateChildren(const JsonValue::Object &parent,
                        const std::string &where, int depth) {
    if (depth > 64) fail(where, "component nesting too deep");
    auto *value = member(parent, "children");
    if (!value) return;
    auto &items = asArray(*value, where + ".children");
    for (size_t i = 0; i < items.size(); ++i) {
      auto location = where + ".children[" + std::to_string(i) + "]";
      auto &node = asObject(items[i], location);
      checkKeys(node, {"id", "type", "placement", "layer", "scenarios",
                       "style", "margins", "scrollable", "resizable",
                       "draggable", "follow_parent_resize", "hit_background", "drag_region",
                       "size_limits", "children", "text", "action",
                       "enabled", "color", "placeholder", "items",
                       "visible_lines", "sprite", "font"}, location);
      registerId(named(node, "id", location), location);
      auto type = named(node, "type", location);
      placement(required(node, "placement", location), location + ".placement");
      layer(node, location);
      included(node, options.scenario, location);
      auto s = style(node, location);
      auto selectedFont = font(node, location);
      if (type == "container") {
        if (selectedFont != INVALID_FONT)
          fail(location, "containers do not use fonts");
        optionalUint(node, "action", 0, location);
        for (const auto &key : {"scrollable", "resizable", "draggable",
                                "follow_parent_resize", "hit_background"})
          optionalBool(node, key, false, location);
        if (auto *m = member(node, "margins")) {
          for (float number : fourNumbers(*m, location + ".margins"))
            if (number < 0 || double(number) > double(INT32_MAX) ||
                std::floor(number) != number)
              fail(location, "invalid margins");
        }
        if (auto *r = member(node, "drag_region")) {
          auto numbers = fourNumbers(*r, location + ".drag_region");
          if (numbers[2] < 0 || numbers[3] < 0)
            fail(location, "invalid drag region");
        }
        if (auto *limits = member(node, "size_limits"))
          for (float number : fourNumbers(*limits, location + ".size_limits"))
            if (number < 0) fail(location, "negative size limit");
        validateChildren(node, location, depth + 1);
      } else {
        if (member(node, "children"))
          fail(location, "only containers may have children");
        if (member(node, "follow_parent_resize"))
          fail(location, "only containers may follow parent resize");
        if (type == "button") {
          asString(required(node, "text", location), location + ".text");
          optionalUint(node, "action", 0, location);
          optionalBool(node, "enabled", true, location);
        } else if (type == "label") {
          asString(required(node, "text", location), location + ".text");
          if (member(node, "action")) fail(location, "labels do not emit actions");
          if (auto *c = member(node, "color")) color(*c, location + ".color");
        } else if (type == "input") {
          optionalString(node, "placeholder", "", location);
          optionalUint(node, "action", 0, location);
          if (auto *t = member(node, "text")) asString(*t, location + ".text");
          if (!document.fonts.empty()) {
            FontId effective = selectedFont != INVALID_FONT
                                   ? selectedFont
                                   : s.valid() && ui.style(s)->font != INVALID_FONT
                                         ? ui.style(s)->font
                                         : document.glyphFont;
            if (document.glyphFont == INVALID_FONT ||
                effective != document.glyphFont)
              fail(location, "inputs require the generateGlyphs font");
          }
        } else if (type == "combo") {
          auto &values = asArray(required(node, "items", location), location + ".items");
          if (values.empty()) fail(location, "combo items cannot be empty");
          for (const auto &entry : values) asString(entry, location + ".items");
          optionalUint(node, "action", 0, location);
          if (optionalUint(node, "visible_lines", 5, location) == 0)
            fail(location, "visible_lines must be positive");
        } else if (type == "image") {
          if (s.valid() || member(node, "action") ||
              selectedFont != INVALID_FONT)
            fail(location, "images do not accept styles, fonts or emit actions");
          sprite(node, location);
        } else {
          fail(location, "unknown component type '" + type + "'");
        }
      }
    }
  }
  void children(ContainerId parent, const JsonValue::Object &object,
                const std::string &where, int depth) {
    if (depth > 64) fail(where, "component nesting too deep");
    auto *value = member(object, "children");
    if (!value) return;
    auto &items = asArray(*value, where + ".children");
    for (size_t i = 0; i < items.size(); ++i) {
      auto itemWhere = where + ".children[" + std::to_string(i) + "]";
      auto &node = asObject(items[i], itemWhere);
      bool active = included(node, options.scenario, itemWhere);
      auto id = named(node, "id", itemWhere);
      if (!active) continue;
      auto type = named(node, "type", itemWhere);
      auto p = placement(required(node, "placement", itemWhere),
                         itemWhere + ".placement");
      auto l = layer(node, itemWhere);
      Result<ElementId> attached;
      if (type == "container") {
        auto container = ui.createContainer(p.width, p.height);
        document.containers.emplace(id, container);
        properties(container, node, itemWhere);
        attached = ui.add(parent, componentRef(ComponentType::Container, container), l, p);
        if (!attached) fail(itemWhere, "could not attach container");
        document.elements.emplace(id, attached.value);
        children(container, node, itemWhere, depth + 1);
        continue;
      }
      auto s = style(node, itemWhere);
      auto selectedFont = font(node, itemWhere);
      if (type == "button") {
        auto button = ui.createButton(asString(required(node, "text", itemWhere),
                                                itemWhere + ".text"),
                                      optionalUint(node, "action", 0, itemWhere));
        if (s.valid()) ui.setButtonStyle(button, s);
        if (selectedFont != INVALID_FONT) ui.setButtonFont(button, selectedFont);
        ui.setButtonEnabled(button, optionalBool(node, "enabled", true, itemWhere));
        document.buttons.emplace(id, button);
        attached = ui.addButton(parent, button, l, p);
      } else if (type == "label") {
        if (member(node, "action"))
          fail(itemWhere, "labels do not emit actions");
        auto label = ui.createLabel(asString(required(node, "text", itemWhere),
                                              itemWhere + ".text"));
        if (s.valid()) ui.setLabelColor(label, ui.style(s)->text);
        if (s.valid() && ui.style(s)->font != INVALID_FONT)
          ui.setLabelFont(label, ui.style(s)->font);
        if (selectedFont != INVALID_FONT) ui.setLabelFont(label, selectedFont);
        if (auto *value = member(node, "color"))
          ui.setLabelColor(label, color(*value, itemWhere + ".color"));
        document.labels.emplace(id, label);
        attached = ui.addLabel(parent, label, l, p);
      } else if (type == "input") {
        auto input = ui.createInput(optionalString(node, "placeholder", "", itemWhere),
                                     optionalUint(node, "action", 0, itemWhere));
        if (s.valid()) ui.setInputStyle(input, s);
        if (document.glyphFont != INVALID_FONT)
          ui.setInputFont(input, document.glyphFont);
        if (auto *text = member(node, "text"))
          ui.setInputText(input, asString(*text, itemWhere + ".text"));
        document.inputs.emplace(id, input);
        attached = ui.addInput(parent, input, l, p);
      } else if (type == "combo") {
        auto &values = asArray(required(node, "items", itemWhere), itemWhere + ".items");
        std::vector<std::string> texts;
        for (const auto &entry : values)
          texts.push_back(asString(entry, itemWhere + ".items"));
        if (texts.empty()) fail(itemWhere, "combo items cannot be empty");
        auto lines = optionalUint(node, "visible_lines", 5, itemWhere);
        if (lines == 0) fail(itemWhere, "visible_lines must be positive");
        auto combo = ui.createCombo(std::move(texts),
                                    optionalUint(node, "action", 0, itemWhere), lines);
        if (s.valid()) ui.setComboStyle(combo, s);
        if (selectedFont != INVALID_FONT) ui.setComboFont(combo, selectedFont);
        document.combos.emplace(id, combo);
        attached = ui.addCombo(parent, combo, l, p);
      } else if (type == "image") {
        if (s.valid() || member(node, "action"))
          fail(itemWhere, "images do not accept styles or emit actions");
        auto resource = sprite(node, itemWhere);
        auto image = ui.createImage(resource);
        document.images.emplace(id, image);
        attached = ui.addImage(parent, image, l, p);
      } else {
        fail(itemWhere, "unknown component type '" + type + "'");
      }
      if (!attached) fail(itemWhere, "could not attach " + type);
      document.elements.emplace(id, attached.value);
    }
  }
  void loadViews(const JsonValue::Object &root) {
    auto &views = asArray(required(root, "views", "ui"), "views");
    if (views.empty()) fail("views", "at least one view is required");
    for (size_t i = 0; i < views.size(); ++i) {
      auto where = "views[" + std::to_string(i) + "]";
      auto &object = asObject(views[i], where);
      checkKeys(object, {"id", "name", "action", "children", "style", "margins",
                         "scrollable", "resizable", "draggable",
                         "hit_background", "drag_region", "size_limits"}, where);
      registerId(named(object, "id", where), where);
      validateChildren(object, where, 0);
    }
    for (size_t i = 0; i < views.size(); ++i) {
      auto where = "views[" + std::to_string(i) + "]";
      auto &object = asObject(views[i], where);
      auto id = named(object, "id", where);
      auto name = optionalString(object, "name", id, where);
      auto view = ui.createView(name);
      document.views.emplace(id, view);
      document.containers.emplace(id, ui.rootContainer(view));
      properties(ui.rootContainer(view), object, where);
      children(ui.rootContainer(view), object, where, 0);
    }
    auto active = named(root, "initial_view", "ui");
    auto found = document.views.find(active);
    if (found == document.views.end()) fail("ui", "unknown initial view '" + active + "'");
    ui.changeView(found->second);
  }
};
} // namespace

JsonLoadResult loadUIJson(UIContext &ui, const std::filesystem::path &file,
                          JsonLoadOptions options) {
  try {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) fail(file.string(), "cannot open UI JSON");
    const std::string source((std::istreambuf_iterator<char>(stream)),
                             std::istreambuf_iterator<char>());
    if (!stream.good() && !stream.eof()) fail(file.string(), "cannot read UI JSON");
    JsonValue root;
    JsonParser parser(source);
    if (!parser.parse(root)) fail(file.string(), parser.error());
    Builder builder{ui, std::move(options), file};
    auto &object = asObject(root, "ui");
    checkKeys(object, {"sprites", "fonts", "defaultFont", "styles",
                       "initial_view", "views"}, "ui");
    builder.loadFonts(object);
    builder.loadSprites(object);
    builder.loadStyles(object);
    builder.loadViews(object);
    return {std::move(builder.document), {}};
  } catch (const std::exception &error) {
    return {{}, error.what()};
  }
}
} // namespace dusk::ui
