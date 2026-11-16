#pragma once
#include <SDL3/SDL.h>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace dusk::ui::detail {
struct JsonValue {
  using Array = std::vector<JsonValue>;
  using Object = std::unordered_map<std::string, JsonValue>;
  using Value =
      std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
  Value value;

  const Object *object() const { return std::get_if<Object>(&value); }
  Object *object() { return std::get_if<Object>(&value); }
  const Array *array() const { return std::get_if<Array>(&value); }
  Array *array() { return std::get_if<Array>(&value); }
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


std::string serializeJson(const JsonValue &value);
} // namespace dusk::ui::detail
