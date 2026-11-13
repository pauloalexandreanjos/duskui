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
  int scenario = 0;
};

struct JsonDocument {
  std::unordered_map<std::string, FontId> fonts;
  FontId defaultFont = INVALID_FONT;
  FontId glyphFont = INVALID_FONT;
  std::unordered_map<std::string, ViewId> views;
  std::unordered_map<std::string, ContainerId> containers;
  std::unordered_map<std::string, ElementId> elements;
  std::unordered_map<std::string, ButtonId> buttons;
  std::unordered_map<std::string, LabelId> labels;
  std::unordered_map<std::string, InputId> inputs;
  std::unordered_map<std::string, ComboId> combos;
  std::unordered_map<std::string, ImageId> images;
  std::unordered_map<std::string, StyleId> styles;
  std::unordered_map<std::string, ResourceId> resources;
};

struct JsonLoadResult {
  JsonDocument document;
  std::string error;
  explicit operator bool() const { return error.empty(); }
};

// On failure, the UI context may contain partially mounted components. Build
// into a fresh context and discard it if loading fails.
JsonLoadResult loadUIJson(UIContext &ui, const std::filesystem::path &file,
                          JsonLoadOptions options = {});
} // namespace dusk::ui
