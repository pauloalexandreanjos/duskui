#pragma once

#include <duskui/ui.hpp>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace dusk::ui {
struct JsonLoadOptions {
  Renderer *renderer = nullptr;
  // Sprite definition paths in the JSON are relative to this directory when
  // provided, otherwise relative to the UI JSON file.
  std::filesystem::path spriteDirectory;
  // Prefix renderer-owned font and sprite names when loading multiple UI files
  // into the same renderer. Names in JsonDocument remain unchanged.
  std::string resourcePrefix;
};

struct JsonDocument {
  std::unordered_map<std::string, FontId> fonts;
  FontId defaultFont = INVALID_FONT;
  FontId glyphFont = INVALID_FONT;
  std::unordered_map<std::string, std::unordered_map<std::string, StyleId>>
      styles;
  std::unordered_map<std::string, ResourceId> resources;
};

struct JsonLoadResult {
  JsonDocument document;
  std::string error;
  explicit operator bool() const { return error.empty(); }
};

// On failure, the UI context may contain partially loaded resources. Build
// into a fresh context and discard it if loading fails.
JsonLoadResult loadUIJson(UIContext &ui, const std::filesystem::path &file,
                          JsonLoadOptions options = {});
} // namespace dusk::ui
