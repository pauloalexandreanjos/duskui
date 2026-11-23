#pragma once
#include <duskui/ui_json.hpp>
#include <unordered_map>

namespace dusk::ui::demo {
struct DemoViews {
  std::unordered_map<std::string, ViewId> views;
  std::unordered_map<std::string, ContainerId> containers;
  std::unordered_map<std::string, ElementId> elements;
  std::unordered_map<std::string, ButtonId> buttons;
  std::unordered_map<std::string, CheckboxId> checkboxes;
  std::unordered_map<std::string, LabelId> labels;
  std::unordered_map<std::string, InputId> inputs;
  std::unordered_map<std::string, TextboxId> textboxes;
  std::unordered_map<std::string, ComboId> combos;
  std::unordered_map<std::string, ImageId> images;
};

DemoViews buildViews(UIContext &ui, const JsonDocument &resources,
                     int scenario);
} // namespace dusk::ui::demo
