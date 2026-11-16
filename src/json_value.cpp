#include "json_value.hpp"
#include <algorithm>
#include <charconv>
#include <limits>
#include <stdexcept>

namespace dusk::ui::detail {
namespace {
void indent(std::string &out, int depth) {
  out.append(size_t(depth) * 2, ' ');
}
void quoted(std::string &out, std::string_view value) {
  out.push_back('"');
  for (unsigned char c : value) {
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    default:
      if (c < 0x20) {
        constexpr char hex[] = "0123456789abcdef";
        out += "\\u00";
        out.push_back(hex[c >> 4]);
        out.push_back(hex[c & 15]);
      } else out.push_back(char(c));
    }
  }
  out.push_back('"');
}
bool scalar(const JsonValue &value) {
  return !value.object() && !value.array();
}
void write(std::string &out, const JsonValue &value, int depth) {
  if (std::holds_alternative<std::nullptr_t>(value.value)) {
    out += "null";
  } else if (auto *b = value.boolean()) {
    out += *b ? "true" : "false";
  } else if (auto *n = value.number()) {
    if (!std::isfinite(*n)) throw std::runtime_error("Cannot serialize nonfinite number");
    char buffer[64];
    auto result = std::to_chars(buffer, buffer + sizeof(buffer), *n,
                                std::chars_format::general,
                                std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) throw std::runtime_error("Cannot serialize number");
    out.append(buffer, result.ptr);
  } else if (auto *s = value.string()) {
    quoted(out, *s);
  } else if (auto *array = value.array()) {
    out.push_back('[');
    if (!array->empty()) {
      bool compact = array->size() <= 8 &&
                     std::all_of(array->begin(), array->end(), scalar);
      for (size_t i = 0; i < array->size(); ++i) {
        if (i) out += compact ? ", " : ",\n";
        if (!compact) { if (!i) out.push_back('\n'); indent(out, depth + 1); }
        write(out, (*array)[i], depth + 1);
      }
      if (!compact) { out.push_back('\n'); indent(out, depth); }
    }
    out.push_back(']');
  } else if (auto *object = value.object()) {
    out.push_back('{');
    if (!object->empty()) {
      std::vector<std::string_view> keys;
      keys.reserve(object->size());
      for (const auto &[key, member] : *object) keys.push_back(key);
      std::sort(keys.begin(), keys.end());
      out.push_back('\n');
      for (size_t i = 0; i < keys.size(); ++i) {
        indent(out, depth + 1);
        quoted(out, keys[i]);
        out += ": ";
        write(out, object->at(std::string(keys[i])), depth + 1);
        out += i + 1 == keys.size() ? "\n" : ",\n";
      }
      indent(out, depth);
    }
    out.push_back('}');
  }
}
} // namespace
std::string serializeJson(const JsonValue &value) {
  std::string output;
  write(output, value, 0);
  output.push_back('\n');
  return output;
}
} // namespace dusk::ui::detail
