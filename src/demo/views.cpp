#include "views.hpp"
#include <stdexcept>
#include <string_view>
#include <utility>

namespace dusk::ui::demo {
namespace {
struct Builder {
  UIContext &ui;
  const JsonDocument &resources;
  DemoViews result;

  void check(bool ok, std::string_view name) {
    if (!ok)
      throw std::runtime_error("Could not mount " + std::string(name));
  }
  StyleId style(std::string_view category, std::string_view name) const {
    if (name.empty())
      return {};
    return resources.styles.at(std::string(category)).at(std::string(name));
  }
  FontId font(std::string_view name) const {
    if (name.empty())
      return INVALID_FONT;
    return resources.fonts.at(std::string(name));
  }
  ContainerId container(ContainerId parent, std::string_view name, Placement p,
                        Layer layer, std::string_view styleName) {
    auto id = ui.createContainer(p.width, p.height);
    if (!styleName.empty())
      check(ui.setContainerStyle(
                id, style(styleName == "window" ? "window" : "container",
                          styleName)),
            name);
    if (resources.styles.contains("scrollbar"))
      check(ui.setScrollbarStyles(id, style("scrollbar", "track"),
                                  style("scrollbar", "thumb")),
            name);
    auto attached =
        ui.add(parent, componentRef(ComponentType::Container, id), layer, p);
    check(bool(attached), name);
    result.containers.emplace(name, id);
    result.elements.emplace(name, attached.value);
    return id;
  }
  void button(ContainerId parent, std::string_view name, std::string text,
              uint32_t action, Placement p, Layer layer,
              std::string_view styleName, std::string_view fontName,
              bool enabled) {
    auto id = ui.createButton(std::move(text), action);
    if (!styleName.empty())
      check(ui.setButtonStyle(id, style("button", styleName)), name);
    if (!fontName.empty())
      check(ui.setButtonFont(id, font(fontName)), name);
    if (!enabled)
      check(ui.setButtonEnabled(id, false), name);
    auto attached = ui.addButton(parent, id, layer, p);
    check(bool(attached), name);
    result.buttons.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
  void label(ContainerId parent, std::string_view name, std::string text,
             Placement p, Layer layer, std::string_view styleName,
             std::string_view fontName) {
    auto id = ui.createLabel(std::move(text));
    if (!styleName.empty()) {
      check(ui.setLabelStyle(id, style("label", styleName)), name);
    }
    if (!fontName.empty())
      check(ui.setLabelFont(id, font(fontName)), name);
    auto attached = ui.addLabel(parent, id, layer, p);
    check(bool(attached), name);
    result.labels.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
  void checkbox(ContainerId parent, std::string_view name, uint32_t action,
                Placement p, Layer layer, std::string_view styleName) {
    auto id = ui.createCheckbox(false, action);
    check(ui.setCheckboxStyle(id, style("checkbox", styleName)), name);
    auto attached = ui.addCheckbox(parent, id, layer, p);
    check(bool(attached), name);
    result.checkboxes.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
  void input(ContainerId parent, std::string_view name, std::string placeholder,
             uint32_t action, Placement p, Layer layer,
             std::string_view styleName, std::string_view fontName,
             std::string initialText) {
    auto id = ui.createInput(std::move(placeholder), action);
    if (!styleName.empty())
      check(ui.setInputStyle(id, style("input", styleName)), name);
    if (resources.glyphFont != INVALID_FONT)
      check(ui.setInputFont(id, resources.glyphFont), name);
    if (!fontName.empty())
      check(ui.setInputFont(id, font(fontName)), name);
    if (!initialText.empty())
      check(ui.setInputText(id, std::move(initialText)), name);
    auto attached = ui.addInput(parent, id, layer, p);
    check(bool(attached), name);
    result.inputs.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
  void textbox(ContainerId parent, std::string_view name,
               std::string placeholder, uint32_t action, Placement p,
               Layer layer, std::string_view styleName,
               std::string initialText) {
    auto id = ui.createTextbox(std::move(placeholder), action);
    if (!styleName.empty())
      check(ui.setTextboxStyle(id, style("input", styleName)), name);
    if (resources.glyphFont != INVALID_FONT)
      check(ui.setTextboxFont(id, resources.glyphFont), name);
    if (!initialText.empty())
      check(ui.setTextboxText(id, std::move(initialText)), name);
    auto attached = ui.addTextbox(parent, id, layer, p);
    check(bool(attached), name);
    result.textboxes.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
  void combo(ContainerId parent, std::string_view name,
             std::vector<std::string> items, uint32_t action, size_t lines,
             Placement p, Layer layer, std::string_view styleName,
             std::string_view fontName) {
    auto id = ui.createCombo(std::move(items), action, lines);
    if (!styleName.empty())
      check(ui.setComboStyle(id, style("combo", styleName)), name);
    if (resources.styles.contains("scrollbar"))
      check(ui.setComboScrollbarStyles(id, style("scrollbar", "track"),
                                       style("scrollbar", "thumb")),
            name);
    if (!fontName.empty())
      check(ui.setComboFont(id, font(fontName)), name);
    auto attached = ui.addCombo(parent, id, layer, p);
    check(bool(attached), name);
    result.combos.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
  void image(ContainerId parent, std::string_view name,
             std::string_view resource, Placement p, Layer layer) {
    auto id = ui.createImage(resources.resources.at(std::string(resource)));
    auto attached = ui.addImage(parent, id, layer, p);
    check(bool(attached), name);
    result.images.emplace(name, id);
    result.elements.emplace(name, attached.value);
  }
};
} // namespace

DemoViews buildViews(UIContext &ui, const JsonDocument &resources,
                     int scenario) {
  Builder b{ui, resources};
  auto menu = b.ui.createView("MainMenu");
  b.result.views.emplace("menu", menu);
  auto menuRoot = b.ui.rootContainer(menu);
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.button(menuRoot, "open_example", "Open Example Window", 11,
             Placement{0, 0, 250, 52, Alignment::Center, Alignment::Center,
                       true, true},
             Layer::Inner, "button", "", true);
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.button(menuRoot, "go_game", "Gameplay", 10,
             Placement{16, 16, 150, 44, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Outer, "button", "", true);
  }
  if (scenario == 0 || scenario == 2) {
    auto c1 = b.container(menuRoot, "basic_window",
                          Placement{90, 65, 650, 470, Alignment::Start,
                                    Alignment::Start, false, true},
                          Layer::Inner, "window");
    b.check(b.ui.setMargins(c1, Insets{58, 60, 26, 26}), "basic_window");
    b.check(b.ui.setScrollable(c1, false), "basic_window");
    b.check(b.ui.setResizable(c1, true), "basic_window");
    b.check(b.ui.setDraggable(c1, true), "basic_window");
    b.check(b.ui.setDragRegion(c1, Rect{0, 0, 0, 58}), "basic_window");
    b.label(c1, "basic_window_title", "Basic Window",
            Placement{26, 18, 350, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Outer, "label", "");
    b.button(
        c1, "basic_window_close", "X", 1,
        Placement{18, 14, 42, 36, Alignment::End, Alignment::Start, true, true},
        Layer::Outer, "button", "", true);
    b.label(c1, "basic_hint_1",
            "Drag the top bar to move; drag an edge to resize.",
            Placement{20, 24, 470, 28, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c1, "basic_hint_2", "Outer controls stay anchored to the border.",
            Placement{20, 62, 460, 28, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.button(c1, "basic_disabled", "Disabled", 4,
             Placement{20, 110, 140, 36, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "disabled_button", "", false);
    b.button(
        c1, "basic_window_confirm", "Confirm", 2,
        Placement{142, 14, 120, 36, Alignment::End, Alignment::End, true, true},
        Layer::Outer, "button", "", true);
    b.button(
        c1, "basic_window_cancel", "Cancel", 3,
        Placement{16, 14, 110, 36, Alignment::End, Alignment::End, true, true},
        Layer::Outer, "button", "", true);
  }
  if (scenario == 1) {
    auto c2 = b.container(menuRoot, "inventory_window",
                          Placement{90, 65, 650, 470, Alignment::Start,
                                    Alignment::Start, false, true},
                          Layer::Inner, "window");
    b.check(b.ui.setMargins(c2, Insets{58, 60, 26, 26}), "inventory_window");
    b.check(b.ui.setScrollable(c2, true), "inventory_window");
    b.check(b.ui.setResizable(c2, true), "inventory_window");
    b.check(b.ui.setDraggable(c2, true), "inventory_window");
    b.check(b.ui.setDragRegion(c2, Rect{0, 0, 0, 58}), "inventory_window");
    b.label(c2, "inventory_window_title", "Scrollable Inventory",
            Placement{26, 18, 350, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Outer, "label", "");
    b.button(
        c2, "inventory_window_close", "X", 1,
        Placement{18, 14, 42, 36, Alignment::End, Alignment::Start, true, true},
        Layer::Outer, "button", "", true);
    auto c3 = b.container(c2, "inventory_row_0",
                          Placement{0, 0, 570, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "");
    auto c4 = b.container(c3, "inventory_item_0",
                          Placement{0, 0, 170, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "inventory_item_0");
    b.label(c4, "inventory_label_0", "Item 1",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c5 = b.container(c3, "inventory_item_1",
                          Placement{190, 0, 170, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "inventory_item_1");
    b.label(c5, "inventory_label_1", "Item 2",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c6 = b.container(c3, "inventory_item_2",
                          Placement{380, 0, 170, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "inventory_item_2");
    b.label(c6, "inventory_label_2", "Item 3",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c7 = b.container(c2, "inventory_row_1",
                          Placement{0, 62, 570, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "");
    auto c8 = b.container(c7, "inventory_item_3",
                          Placement{0, 0, 170, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "inventory_item_0");
    b.label(c8, "inventory_label_3", "Item 4",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c9 = b.container(c7, "inventory_item_4",
                          Placement{190, 0, 170, 48, Alignment::Start,
                                    Alignment::Start, true, true},
                          Layer::Inner, "inventory_item_1");
    b.label(c9, "inventory_label_4", "Item 5",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c10 = b.container(c7, "inventory_item_5",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c10, "inventory_label_5", "Item 6",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c11 = b.container(c2, "inventory_row_2",
                           Placement{0, 124, 570, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "");
    auto c12 = b.container(c11, "inventory_item_6",
                           Placement{0, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_0");
    b.label(c12, "inventory_label_6", "Item 7",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c13 = b.container(c11, "inventory_item_7",
                           Placement{190, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_1");
    b.label(c13, "inventory_label_7", "Item 8",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c14 = b.container(c11, "inventory_item_8",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c14, "inventory_label_8", "Item 9",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c15 = b.container(c2, "inventory_row_3",
                           Placement{0, 186, 570, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "");
    auto c16 = b.container(c15, "inventory_item_9",
                           Placement{0, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_0");
    b.label(c16, "inventory_label_9", "Item 10",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c17 = b.container(c15, "inventory_item_10",
                           Placement{190, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_1");
    b.label(c17, "inventory_label_10", "Item 11",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c18 = b.container(c15, "inventory_item_11",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c18, "inventory_label_11", "Item 12",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c19 = b.container(c2, "inventory_row_4",
                           Placement{0, 248, 570, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "");
    auto c20 = b.container(c19, "inventory_item_12",
                           Placement{0, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_0");
    b.label(c20, "inventory_label_12", "Item 13",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c21 = b.container(c19, "inventory_item_13",
                           Placement{190, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_1");
    b.label(c21, "inventory_label_13", "Item 14",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c22 = b.container(c19, "inventory_item_14",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c22, "inventory_label_14", "Item 15",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c23 = b.container(c2, "inventory_row_5",
                           Placement{0, 310, 570, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "");
    auto c24 = b.container(c23, "inventory_item_15",
                           Placement{0, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_0");
    b.label(c24, "inventory_label_15", "Item 16",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c25 = b.container(c23, "inventory_item_16",
                           Placement{190, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_1");
    b.label(c25, "inventory_label_16", "Item 17",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c26 = b.container(c23, "inventory_item_17",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c26, "inventory_label_17", "Item 18",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c27 = b.container(c2, "inventory_row_6",
                           Placement{0, 372, 570, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "");
    auto c28 = b.container(c27, "inventory_item_18",
                           Placement{0, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_0");
    b.label(c28, "inventory_label_18", "Item 19",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c29 = b.container(c27, "inventory_item_19",
                           Placement{190, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_1");
    b.label(c29, "inventory_label_19", "Item 20",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c30 = b.container(c27, "inventory_item_20",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c30, "inventory_label_20", "Item 21",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c31 = b.container(c2, "inventory_row_7",
                           Placement{0, 434, 570, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "");
    auto c32 = b.container(c31, "inventory_item_21",
                           Placement{0, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_0");
    b.label(c32, "inventory_label_21", "Item 22",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c33 = b.container(c31, "inventory_item_22",
                           Placement{190, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_1");
    b.label(c33, "inventory_label_22", "Item 23",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    auto c34 = b.container(c31, "inventory_item_23",
                           Placement{380, 0, 170, 48, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "inventory_item_2");
    b.label(c34, "inventory_label_23", "Item 24",
            Placement{12, 10, 140, 24, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.button(
        c2, "inventory_window_confirm", "Confirm", 2,
        Placement{142, 14, 120, 36, Alignment::End, Alignment::End, true, true},
        Layer::Outer, "button", "", true);
    b.button(
        c2, "inventory_window_cancel", "Cancel", 3,
        Placement{16, 14, 110, 36, Alignment::End, Alignment::End, true, true},
        Layer::Outer, "button", "", true);
  }
  if (scenario == 3) {
    auto c35 = b.container(menuRoot, "alignment_gallery",
                           Placement{130, 90, 600, 420, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "gallery_panel");
    b.check(b.ui.setResizable(c35, true), "alignment_gallery");
    b.button(c35, "align_0_0", "Start / Start", 100,
             Placement{12, 12, 155, 35, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_1_0", "Center / Start", 101,
             Placement{12, 12, 155, 35, Alignment::Center, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_2_0", "End / Start", 102,
             Placement{12, 12, 155, 35, Alignment::End, Alignment::Start, true,
                       true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_0_1", "Start / Center", 103,
             Placement{12, 12, 155, 35, Alignment::Start, Alignment::Center,
                       true, true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_1_1", "Center / Center", 104,
             Placement{12, 12, 155, 35, Alignment::Center, Alignment::Center,
                       true, true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_2_1", "End / Center", 105,
             Placement{12, 12, 155, 35, Alignment::End, Alignment::Center, true,
                       true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_0_2", "Start / End", 106,
             Placement{12, 12, 155, 35, Alignment::Start, Alignment::End, true,
                       true},
             Layer::Inner, "button", "", true);
    b.button(c35, "align_1_2", "Center / End", 107,
             Placement{12, 12, 155, 35, Alignment::Center, Alignment::End, true,
                       true},
             Layer::Inner, "button", "", true);
    b.button(
        c35, "align_2_2", "End / End", 108,
        Placement{12, 12, 155, 35, Alignment::End, Alignment::End, true, true},
        Layer::Inner, "button", "", true);
  }
  if (scenario == 4) {
    b.label(menuRoot, "input_heading", "Input Demo - click the field and type",
            Placement{80, 70, 700, 36, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
  }
  if (scenario == 4) {
    b.input(menuRoot, "main_input", "Type here", 42,
            Placement{80, 140, 380, 44, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "control", "", "");
    b.check(ui.addHint(b.result.inputs.at("main_input"),
                       "Type a message here"), "input hint");
  }
  if (scenario == 4) {
    b.combo(menuRoot, "main_combo",
            {"First", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh"},
            40, 5,
            Placement{80, 215, 210, 42, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "control", "");
    b.checkbox(menuRoot, "main_checkbox", 45,
               Placement{350, 220, 32, 32, Alignment::Start, Alignment::Start,
                         true, true},
               Layer::Inner, "basic");
    b.check(ui.addHint(b.result.checkboxes.at("main_checkbox"),
                       "Click to toggle the checkbox"), "checkbox hint");
    b.label(menuRoot, "checkbox_status", "Checkbox: unchecked",
            Placement{395, 220, 280, 32, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
  }
  if (scenario == 4) {
    b.button(menuRoot, "main_submit", "Submit", 41,
             Placement{80, 285, 130, 42, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
    b.button(menuRoot, "icon_button", "", 46,
             Placement{240, 280, 52, 52, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
    b.label(menuRoot, "icon_button_hint", "Icon button",
            Placement{305, 285, 200, 42, Alignment::Start, Alignment::Start,
                      true, true}, Layer::Inner, "label", "");
    b.label(menuRoot, "textbox_heading", "Textbox - Enter adds a line; Ctrl+Enter submits",
            Placement{80, 350, 700, 32, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.textbox(menuRoot, "main_textbox", "Write multiple lines here", 44,
              Placement{80, 390, 520, 170, Alignment::Start, Alignment::Start,
                        true, true},
              Layer::Inner, "control", "First line\nSecond line");
    b.label(menuRoot, "selection_hint",
            "Drag to select; Ctrl/Cmd+A, C, X, V for clipboard",
            Placement{80, 580, 800, 32, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
  }
  auto game = b.ui.createView("Gameplay");
  b.result.views.emplace("game", game);
  auto gameRoot = b.ui.rootContainer(game);
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.label(gameRoot, "game_heading", "Gameplay",
            Placement{30, 25, 300, 40, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.button(gameRoot, "open_components", "Open Components Window", 13,
             Placement{200, 16, 300, 44, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Outer, "button", "", true);
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.button(gameRoot, "open_scroll", "Open Scroll Window", 18,
             Placement{520, 16, 250, 44, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Outer, "button", "", true);
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.button(gameRoot, "go_menu", "Main Menu", 12,
             Placement{16, 16, 150, 44, Alignment::End, Alignment::Start, true,
                       true},
             Layer::Outer, "button", "", true);
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    b.image(gameRoot, "gameplay_image", "gameplay",
            Placement{0, 0, 107, 204, Alignment::Center, Alignment::Center,
                      true, true},
            Layer::Inner);
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    auto c36 = b.container(gameRoot, "components_window",
                           Placement{0, 0, 700, 500, Alignment::Center,
                                     Alignment::Center, false, true},
                           Layer::Inner, "window");
    b.check(b.ui.setMargins(c36, Insets{54, 20, 20, 20}), "components_window");
    b.check(b.ui.setResizable(c36, true), "components_window");
    b.check(b.ui.setDraggable(c36, true), "components_window");
    b.check(b.ui.setDragRegion(c36, Rect{0, 0, 0, 54}), "components_window");
    b.label(c36, "components_title", "UI Components",
            Placement{24, 14, 350, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Outer, "label", "");
    b.button(
        c36, "components_close", "X", 14,
        Placement{18, 10, 42, 34, Alignment::End, Alignment::Start, true, true},
        Layer::Outer, "button", "", true);
    b.label(c36, "components_static_label", "Label: static text",
            Placement{20, 18, 300, 28, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.button(c36, "components_click", "Click me", 15,
             Placement{20, 60, 130, 38, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
    b.button(c36, "components_disabled", "Disabled", 16,
             Placement{166, 60, 130, 38, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", false);
    b.label(c36, "button_status", "Button: ready",
            Placement{310, 66, 260, 28, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "myfont18");
    b.label(c36, "input_label", "Input",
            Placement{20, 118, 200, 28, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.input(c36, "components_input", "Type here", 43,
            Placement{20, 150, 290, 42, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "control", "", "");
    b.label(c36, "combo_label", "Combo",
            Placement{20, 211, 200, 28, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.combo(c36, "components_combo",
            {"First", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh"},
            17, 4,
            Placement{20, 243, 290, 42, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "control", "");
    b.label(c36, "image_label", "Image",
            Placement{460, 18, 160, 28, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c36, "components_image", "gameplay",
            Placement{470, 54, 107, 204, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    auto c37 = b.container(c36, "components_nested_panel",
                           Placement{20, 310, 620, 94, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "nested_panel");
    b.check(b.ui.setFollowParentResize(c37, true), "components_nested_panel");
    b.label(c37, "nested_label", "Container: a nested panel",
            Placement{16, 14, 400, 28, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c37, "nested_hint",
            "Drag the title bar or resize the window at its edges.",
            Placement{16, 48, 560, 28, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
  }
  if (scenario == 0 || scenario == 1 || scenario == 2) {
    auto c38 = b.container(gameRoot, "scroll_window",
                           Placement{0, 0, 720, 520, Alignment::Center,
                                     Alignment::Center, false, true},
                           Layer::Inner, "window");
    b.check(b.ui.setMargins(c38, Insets{56, 20, 24, 24}), "scroll_window");
    b.check(b.ui.setScrollable(c38, true), "scroll_window");
    b.check(b.ui.setResizable(c38, true), "scroll_window");
    b.check(b.ui.setDraggable(c38, true), "scroll_window");
    b.check(b.ui.setDragRegion(c38, Rect{0, 0, 0, 56}), "scroll_window");
    b.label(c38, "scroll_title", "Scrollable Gallery",
            Placement{24, 14, 420, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Outer, "label", "");
    b.button(
        c38, "scroll_close", "X", 19,
        Placement{18, 10, 42, 34, Alignment::End, Alignment::Start, true, true},
        Layer::Outer, "button", "", true);
    auto c39 = b.container(c38, "scroll_row_0",
                           Placement{16, 16, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_0");
    b.label(c39, "scroll_entry_title_0", "Gallery entry 1",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c39, "scroll_entry_note_0", "A long list of labels and images.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c39, "scroll_entry_hint_0", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c39, "scroll_image_0_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c39, "scroll_image_0_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c40 = b.container(c38, "scroll_row_1",
                           Placement{16, 206, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_1");
    b.label(c40, "scroll_entry_title_1", "Gallery entry 2",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c40, "scroll_entry_note_1",
            "Each picture uses the same sprite resource.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c40, "scroll_entry_hint_1", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c40, "scroll_image_1_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c40, "scroll_image_1_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c41 = b.container(c38, "scroll_row_2",
                           Placement{16, 396, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_2");
    b.label(c41, "scroll_entry_title_2", "Gallery entry 3",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c41, "scroll_entry_note_2",
            "The image positions change when reopened.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c41, "scroll_entry_hint_2", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c41, "scroll_image_2_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c41, "scroll_image_2_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c42 = b.container(c38, "scroll_row_3",
                           Placement{16, 586, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_0");
    b.label(c42, "scroll_entry_title_3", "Gallery entry 4",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c42, "scroll_entry_note_3",
            "Use the wheel to explore the content below.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c42, "scroll_entry_hint_3", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c42, "scroll_image_3_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c42, "scroll_image_3_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c43 = b.container(c38, "scroll_row_4",
                           Placement{16, 776, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_1");
    b.label(c43, "scroll_entry_title_4", "Gallery entry 5",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c43, "scroll_entry_note_4",
            "The title bar stays in place while scrolling.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c43, "scroll_entry_hint_4", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c43, "scroll_image_4_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c43, "scroll_image_4_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c44 = b.container(c38, "scroll_row_5",
                           Placement{16, 966, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_2");
    b.label(c44, "scroll_entry_title_5", "Gallery entry 6",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c44, "scroll_entry_note_5",
            "Drag this window or resize it at an edge.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c44, "scroll_entry_hint_5", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c44, "scroll_image_5_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c44, "scroll_image_5_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c45 = b.container(c38, "scroll_row_6",
                           Placement{16, 1156, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_0");
    b.label(c45, "scroll_entry_title_6", "Gallery entry 7",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c45, "scroll_entry_note_6", "A long list of labels and images.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c45, "scroll_entry_hint_6", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c45, "scroll_image_6_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c45, "scroll_image_6_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c46 = b.container(c38, "scroll_row_7",
                           Placement{16, 1346, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_1");
    b.label(c46, "scroll_entry_title_7", "Gallery entry 8",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c46, "scroll_entry_note_7",
            "Each picture uses the same sprite resource.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c46, "scroll_entry_hint_7", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c46, "scroll_image_7_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c46, "scroll_image_7_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c47 = b.container(c38, "scroll_row_8",
                           Placement{16, 1536, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_2");
    b.label(c47, "scroll_entry_title_8", "Gallery entry 9",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c47, "scroll_entry_note_8",
            "The image positions change when reopened.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c47, "scroll_entry_hint_8", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c47, "scroll_image_8_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c47, "scroll_image_8_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c48 = b.container(c38, "scroll_row_9",
                           Placement{16, 1726, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_0");
    b.label(c48, "scroll_entry_title_9", "Gallery entry 10",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c48, "scroll_entry_note_9",
            "Use the wheel to explore the content below.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c48, "scroll_entry_hint_9", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c48, "scroll_image_9_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c48, "scroll_image_9_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c49 = b.container(c38, "scroll_row_10",
                           Placement{16, 1916, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_1");
    b.label(c49, "scroll_entry_title_10", "Gallery entry 11",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c49, "scroll_entry_note_10",
            "The title bar stays in place while scrolling.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c49, "scroll_entry_hint_10", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c49, "scroll_image_10_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c49, "scroll_image_10_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
    auto c50 = b.container(c38, "scroll_row_11",
                           Placement{16, 2106, 640, 174, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "scroll_row_2");
    b.label(c50, "scroll_entry_title_11", "Gallery entry 12",
            Placement{20, 18, 390, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c50, "scroll_entry_note_11",
            "Drag this window or resize it at an edge.",
            Placement{20, 61, 405, 30, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.label(c50, "scroll_entry_hint_11", "Scroll down for the next entry.",
            Placement{20, 105, 390, 30, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner, "label", "");
    b.image(c50, "scroll_image_11_0", "gameplay",
            Placement{440, 24, 60, 114, Alignment::Start, Alignment::Start,
                      true, true},
            Layer::Inner);
    b.image(c50, "scroll_image_11_1", "gameplay",
            Placement{526, 24, 60, 114, Alignment::Start, Alignment::Start,
                      false, true},
            Layer::Inner);
  }
  if (scenario == 2) {
    auto c51 = b.container(gameRoot, "hud_panel_0",
                           Placement{50, 100, 230, 180, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "hud_panel_0");
    b.label(c51, "hud_label_0", "HUD panel 1",
            Placement{15, 20, 180, 25, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.button(c51, "hud_action_0", "Action", 20,
             Placement{15, 70, 110, 36, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
  }
  if (scenario == 2) {
    auto c52 = b.container(gameRoot, "hud_panel_1",
                           Placement{310, 100, 230, 180, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "hud_panel_1");
    b.label(c52, "hud_label_1", "HUD panel 2",
            Placement{15, 20, 180, 25, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.button(c52, "hud_action_1", "Action", 21,
             Placement{15, 70, 110, 36, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
  }
  if (scenario == 2) {
    auto c53 = b.container(gameRoot, "hud_panel_2",
                           Placement{570, 100, 230, 180, Alignment::Start,
                                     Alignment::Start, true, true},
                           Layer::Inner, "hud_panel_2");
    b.label(c53, "hud_label_2", "HUD panel 3",
            Placement{15, 20, 180, 25, Alignment::Start, Alignment::Start, true,
                      true},
            Layer::Inner, "label", "");
    b.button(c53, "hud_action_2", "Action", 22,
             Placement{15, 70, 110, 36, Alignment::Start, Alignment::Start,
                       true, true},
             Layer::Inner, "button", "", true);
  }
  b.check(b.ui.changeView(menu), "initial view");
  return std::move(b.result);
}
} // namespace dusk::ui::demo
