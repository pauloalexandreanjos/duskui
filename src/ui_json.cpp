#include <duskui/ui_json.hpp>

#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <variant>

namespace dusk::ui {
namespace {
struct JsonValue {
  using Array = std::vector<JsonValue>;
  using Object = std::unordered_map<std::string, JsonValue>;
  using Value =
      std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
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
    if (!parseValue(value, 0))
      return false;
    skipWhitespace();
    if (m_position != m_input.size())
      return fail("unexpected trailing data");
    return true;
  }

  const std::string &error() const { return m_error; }

private:
  bool fail(std::string_view message) {
    if (m_error.empty()) {
      m_error = std::string(message) + " at byte " + std::to_string(m_position);
    }
    return false;
  }

  void skipWhitespace() {
    while (m_position < m_input.size()) {
      const char c = m_input[m_position];
      if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
        break;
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
    if (m_position + 4 > m_input.size())
      return fail("incomplete unicode escape");
    value = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = m_input[m_position++];
      value <<= 4;
      if (c >= '0' && c <= '9')
        value |= static_cast<Uint32>(c - '0');
      else if (c >= 'a' && c <= 'f')
        value |= static_cast<Uint32>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F')
        value |= static_cast<Uint32>(c - 'A' + 10);
      else
        return fail("invalid unicode escape");
    }
    return true;
  }

  bool parseString(std::string &output) {
    if (!consume('"'))
      return fail("expected string");
    while (m_position < m_input.size()) {
      const unsigned char c = static_cast<unsigned char>(m_input[m_position++]);
      if (c == '"')
        return true;
      if (c < 0x20)
        return fail("control character in string");
      if (c != '\\') {
        output.push_back(static_cast<char>(c));
        continue;
      }
      if (m_position >= m_input.size())
        return fail("incomplete escape");
      switch (m_input[m_position++]) {
      case '"':
        output.push_back('"');
        break;
      case '\\':
        output.push_back('\\');
        break;
      case '/':
        output.push_back('/');
        break;
      case 'b':
        output.push_back('\b');
        break;
      case 'f':
        output.push_back('\f');
        break;
      case 'n':
        output.push_back('\n');
        break;
      case 'r':
        output.push_back('\r');
        break;
      case 't':
        output.push_back('\t');
        break;
      case 'u': {
        Uint32 codepoint = 0;
        if (!parseHexQuad(codepoint))
          return false;
        if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
          if (m_position + 2 > m_input.size() || m_input[m_position] != '\\' ||
              m_input[m_position + 1] != 'u') {
            return fail("missing low surrogate");
          }
          m_position += 2;
          Uint32 low = 0;
          if (!parseHexQuad(low))
            return false;
          if (low < 0xDC00 || low > 0xDFFF)
            return fail("invalid low surrogate");
          codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (low - 0xDC00);
        } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
          return fail("unexpected low surrogate");
        }
        appendUtf8(output, codepoint);
        break;
      }
      default:
        return fail("invalid string escape");
      }
    }
    return fail("unterminated string");
  }

  bool parseNumber(JsonValue &value) {
    const std::size_t start = m_position;
    if (m_input[m_position] == '-')
      ++m_position;
    if (m_position >= m_input.size())
      return fail("invalid number");
    if (m_input[m_position] == '0') {
      ++m_position;
    } else {
      if (m_input[m_position] < '1' || m_input[m_position] > '9')
        return fail("invalid number");
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9')
        ++m_position;
    }
    if (m_position < m_input.size() && m_input[m_position] == '.') {
      ++m_position;
      const std::size_t fractionStart = m_position;
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9')
        ++m_position;
      if (fractionStart == m_position)
        return fail("invalid number fraction");
    }
    if (m_position < m_input.size() &&
        (m_input[m_position] == 'e' || m_input[m_position] == 'E')) {
      ++m_position;
      if (m_position < m_input.size() &&
          (m_input[m_position] == '+' || m_input[m_position] == '-'))
        ++m_position;
      const std::size_t exponentStart = m_position;
      while (m_position < m_input.size() && m_input[m_position] >= '0' &&
             m_input[m_position] <= '9')
        ++m_position;
      if (exponentStart == m_position)
        return fail("invalid number exponent");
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
    if (depth > 64)
      return fail("maximum nesting depth exceeded");
    skipWhitespace();
    if (m_position >= m_input.size())
      return fail("unexpected end of input");
    const char c = m_input[m_position];
    if (c == '{') {
      ++m_position;
      JsonValue::Object object;
      skipWhitespace();
      if (consume('}')) {
        value.value = std::move(object);
        return true;
      }
      while (true) {
        std::string key;
        if (!parseString(key) || !consume(':'))
          return fail("invalid object member");
        JsonValue member;
        if (!parseValue(member, depth + 1))
          return false;
        if (!object.emplace(std::move(key), std::move(member)).second)
          return fail("duplicate object key");
        if (consume('}'))
          break;
        if (!consume(','))
          return fail("expected comma in object");
      }
      value.value = std::move(object);
      return true;
    }
    if (c == '[') {
      ++m_position;
      JsonValue::Array array;
      skipWhitespace();
      if (consume(']')) {
        value.value = std::move(array);
        return true;
      }
      while (true) {
        JsonValue element;
        if (!parseValue(element, depth + 1))
          return false;
        array.emplace_back(std::move(element));
        if (consume(']'))
          break;
        if (!consume(','))
          return fail("expected comma in array");
      }
      value.value = std::move(array);
      return true;
    }
    if (c == '"') {
      std::string string;
      if (!parseString(string))
        return false;
      value.value = std::move(string);
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9'))
      return parseNumber(value);
    if (m_input.substr(m_position, 4) == "true") {
      m_position += 4;
      value.value = true;
      return true;
    }
    if (m_input.substr(m_position, 5) == "false") {
      m_position += 5;
      value.value = false;
      return true;
    }
    if (m_input.substr(m_position, 4) == "null") {
      m_position += 4;
      value.value = nullptr;
      return true;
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
          name, std::filesystem::absolute(path).string(),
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
      auto id = options.renderer->sprites().load(name, path.string(),
                                                 options.renderer->textures());
      if (id == INVALID_SPRITE_ID)
        fail(where, "failed to load sprite definition '" + path.string() + "'");
      auto resource = ui.createSpriteResource(
          options.renderer->sprites().access(id), animation);
      if (!resource.valid())
        fail(where, "unknown or invalid animation '" + animation + "'");
      document.resources.emplace(name, resource);
    }
    if (!sprites.empty() && !options.renderer->textures().execute())
      fail("sprites", "texture upload failed");
  }
  void loadStyles(const JsonValue::Object &root) {
    auto *value = member(root, "styles");
    if (!value)
      return;
    const auto &groups = asObject(*value, "styles");
    checkKeys(groups,
              {"button", "window", "container", "label", "input", "combo",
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
                   "textColor", "states"},
                  where);
        Style result;
        if (category == "image" || category == "window" ||
            category == "container" || category == "scrollbar") {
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
        if (auto *states = member(object, "states")) {
          if (type != "solid" || (category != "button" && category != "input" &&
                                  category != "combo"))
            fail(where, "states require a solid control style");
          const auto &values = asObject(*states, where + ".states");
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
