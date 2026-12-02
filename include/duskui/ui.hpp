#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <duskgpu/graphics.hpp>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dusk::ui {
template <class Tag> struct Handle {
  uint32_t index = UINT32_MAX, generation = 0;
  [[nodiscard]] bool valid() const { return index != UINT32_MAX; }
  bool operator==(const Handle &) const = default;
};
struct ViewTag {};
struct ContainerTag {};
struct ElementTag {};
struct ButtonTag {};
struct CheckboxTag {};
struct LabelTag {};
struct InputTag {};
struct TextboxTag {};
struct ComboTag {};
struct ImageTag {};
struct StyleTag {};
struct ResourceTag {};
using ViewId = Handle<ViewTag>;
using ContainerId = Handle<ContainerTag>;
using ElementId = Handle<ElementTag>;
using ButtonId = Handle<ButtonTag>;
using CheckboxId = Handle<CheckboxTag>;
using LabelId = Handle<LabelTag>;
using InputId = Handle<InputTag>;
using TextboxId = Handle<TextboxTag>;
using ComboId = Handle<ComboTag>;
using ImageId = Handle<ImageTag>;
using StyleId = Handle<StyleTag>;
using ResourceId = Handle<ResourceTag>;

// Pointers from tryGet are short lived: any create/destroy on the same pool can
// invalidate them.
template <class T, class Tag> class ComponentPool {
public:
  template <class... Args> Handle<Tag> create(Args &&...args) {
    uint32_t i;
    if (!free_.empty()) {
      i = free_.back();
      free_.pop_back();
      components_[i] = T(std::forward<Args>(args)...);
      occupied_[i] = true;
    } else {
      i = static_cast<uint32_t>(components_.size());
      components_.emplace_back(std::forward<Args>(args)...);
      generations_.push_back(1);
      occupied_.push_back(true);
    }
    ++size_;
    return {i, generations_[i]};
  }
  [[nodiscard]] bool contains(Handle<Tag> h) const {
    return h.index < occupied_.size() && occupied_[h.index] &&
           generations_[h.index] == h.generation;
  }
  T *tryGet(Handle<Tag> h) {
    return contains(h) ? &components_[h.index] : nullptr;
  }
  const T *tryGet(Handle<Tag> h) const {
    return contains(h) ? &components_[h.index] : nullptr;
  }
  bool destroy(Handle<Tag> h) {
    if (!contains(h))
      return false;
    components_[h.index] = T{};
    occupied_[h.index] = false;
    // A slot whose generation wraps is retired, so an old handle can never
    // revive.
    if (++generations_[h.index] != 0)
      free_.push_back(h.index);
    --size_;
    return true;
  }
  [[nodiscard]] size_t size() const { return size_; }
  [[nodiscard]] size_t slots() const { return components_.size(); }
  [[nodiscard]] Handle<Tag> handleAt(size_t i) const {
    return i < occupied_.size() && occupied_[i]
               ? Handle<Tag>{static_cast<uint32_t>(i), generations_[i]}
               : Handle<Tag>{};
  }

private:
  std::vector<T> components_;
  std::vector<uint32_t> generations_, free_;
  std::vector<bool> occupied_;
  size_t size_ = 0;
};

enum class Error : uint8_t {
  None,
  InvalidHandle,
  AlreadyAttached,
  Cycle,
  Capacity,
  InvalidSize
};
template <class T> struct Result {
  T value{};
  Error error = Error::None;
  explicit operator bool() const { return error == Error::None; }
};
enum class Alignment : uint8_t { Start, Center, End };
enum class LayoutMode : uint8_t { Absolute };
enum class ComponentType : uint8_t {
  Container,
  Button,
  Checkbox,
  Combo,
  Label,
  Input,
  Textbox,
  Image
};
enum class Layer : uint8_t { Inner, Outer };
struct Insets {
  int32_t top = 0, bottom = 0, left = 0, right = 0;
};
struct Placement {
  float x = 0, y = 0, width = 0, height = 0;
  Alignment alignX = Alignment::Start, alignY = Alignment::Start;
  bool visible = true, enabled = true;
};
struct ComponentRef {
  ComponentType type = ComponentType::Container;
  uint32_t index = UINT32_MAX, generation = 0;
  bool operator==(const ComponentRef &) const = default;
};
template <class Tag>
ComponentRef componentRef(ComponentType type, Handle<Tag> h) {
  return {type, h.index, h.generation};
}
struct Element {
  ComponentRef component{};
  ContainerId parent{};
  Layer layer = Layer::Inner;
  Placement placement{};
  Rect rect{}, clip{};
  bool attached = false;
};
constexpr size_t INNER_BUFFER_SIZE = 32, OUTER_BUFFER_SIZE = 32;
struct Container {
  std::array<ElementId, INNER_BUFFER_SIZE> innerElements{};
  std::array<ElementId, OUTER_BUFFER_SIZE> outerElements{};
  uint16_t innerCount = 0, outerCount = 0;
  uint32_t actionId = 0;
  Insets margins{};
  float width = 0, height = 0, minWidth = 0, minHeight = 0, maxWidth = 0,
        maxHeight = 0;
  bool resizable = false, m_draggable = false, scrollable = false,
       hitBackground = false, followParentResize = false;
  // Inner children use the parent's content size; outer children use its
  // outer size. The baseline is captured when attached or explicitly sized.
  bool followParentBaseValid = false;
  float followBaseParentWidth = 0, followBaseParentHeight = 0;
  float followBaseWidth = 0, followBaseHeight = 0;
  // Local to outer. A zero width spans the remaining container width.
  // A zero height uses the top margin, or 32 logical pixels if it has none.
  Rect dragRegion{};
  StyleId style{};
  StyleId scrollbarTrackStyle{}, scrollbarThumbStyle{};
  LayoutMode layout = LayoutMode::Absolute;
  float scrollX = 0, scrollY = 0, scrollMinX = 0, scrollMaxX = 0,
        scrollMinY = 0, scrollMaxY = 0;
  Rect outer{}, content{}, clip{};
  ElementId placement{};
  ViewId owner{};
};
struct View {
  ContainerId rootContainer{};
  std::string name;
  bool enabled = true;
};
enum class BackgroundType : uint8_t { None, SolidColor, Texture, NineSlice };
struct NineSlice {
  ResourceId resource{};
  float left = 0, right = 0, top = 0, bottom = 0;
  float destLeft = 0, destRight = 0, destTop = 0, destBottom = 0;
};
struct HSVFilter {
  float hueShift = 0, saturation = 1, brightness = 1;
};
struct ButtonIconColors {
  Color normal = Color::white(), hover = Color::white(),
        pressed = Color::white(), focused = Color::white(),
        disabled = Color::white();
};
struct Style {
  BackgroundType backgroundType = BackgroundType::None;
  bool noBackground = false;
  FontId font = INVALID_FONT;
  Color backgroundColor = Color(0, 0, 0, 0);
  ResourceId resource{};
  NineSlice nineSlice{};
  Color comboIndicatorColor = Color::white();
  ResourceId comboIndicatorResource{};
  Color checkboxMarkColor = Color::white();
  ResourceId checkboxMarkResource{};
  ResourceId hoverResource{}, pressedResource{}, focusedResource{}, disabledResource{};
  // HSV overrides filter the main background resource instead of replacing it.
  std::optional<HSVFilter> hoverHSV, pressedHSV, focusedHSV, disabledHSV;
  Color normal = Color(0.20f, 0.20f, 0.25f, 1),
        hover = Color(0.29f, 0.29f, 0.35f, 1),
        pressed = Color(0.12f, 0.12f, 0.16f, 1),
        focused = Color(0.25f, 0.30f, 0.40f, 1),
        disabled = Color(0.12f, 0.12f, 0.12f, 1), text = Color::white();
  std::optional<ButtonIconColors> iconColors;
};
struct Resource {
  TextureId texture = INVALID_TEXTURE_ID;
  Rect source{};
  SpriteId sprite = INVALID_SPRITE_ID;
  SpriteState spriteState{};
  double fractionalMilliseconds = 0;
};
struct Image {
  ResourceId resource{};
  StyleId style{};
  ElementId placement{};
  SamplerMode sampler = SamplerMode::Linear;
};
struct Button {
  std::string text;
  uint32_t actionId = 0;
  FontId font = INVALID_FONT;
  StyleId style{};
  ResourceId icon{};
  ElementId placement{};
  TextId rasterizedText = INVALID_TEXT;
  FontId rasterizedFont = INVALID_FONT;
  Color rasterizedColor = Color::white();
  bool hovered = false, pressed = false, enabled = true;
};
struct Checkbox {
  uint32_t actionId = 0;
  StyleId style{};
  ElementId placement{};
  bool checked = false, enabled = true;
};
struct Label {
  std::string text;
  FontId font = INVALID_FONT;
  FontAtlasId fontAtlas = INVALID_FONT_ATLAS;
  Color color = Color::white();
  StyleId style{};
  ElementId placement{};
  TextId rasterizedText = INVALID_TEXT;
  bool dynamic = false;
};
struct Input {
  std::string text, composition, placeholder;
  uint32_t actionId = 0;
  FontId font = INVALID_FONT;
  FontAtlasId fontAtlas = INVALID_FONT_ATLAS;
  size_t cursor = 0, anchor = 0, maxBytes = 1024;
  // Text offsets in target pixels, updated while rendering.
  float scrollX = 0;
  float scrollY = 0;
  StyleId style{};
  ElementId placement{};
  bool readOnly = false, autoFit = false;
};
// A textbox has the same editable state as an input, in a separate typed pool.
using Textbox = Input;
struct Combo {
  std::vector<std::string> items;
  std::vector<TextId> rasterizedItems;
  FontId font = INVALID_FONT, rasterizedFont = INVALID_FONT;
  size_t selected = 0, highlighted = 0, firstVisible = 0, visibleLines = 5;
  uint32_t actionId = 0;
  StyleId style{};
  StyleId scrollbarTrackStyle{}, scrollbarThumbStyle{};
  ElementId placement{};
  Color rasterizedColor = Color::white();
  bool open = false;
};
enum class UIEventType : uint8_t {
  Click,
  ValueChanged,
  FocusGained,
  FocusLost,
  Submit,
  CloseRequested,
  ContextMenuSelected
};
struct UIEvent {
  UIEventType type;
  ComponentRef source;
  uint32_t actionId = 0;
  uint64_t contextId = 0;
};
struct ContextMenuItem {
  std::string text;
  uint32_t actionId = 0;
  bool enabled = true;
  std::vector<ContextMenuItem> children;
  std::optional<uint64_t> contextId;
  ResourceId icon{};
};
struct ContextMenuStyle {
  float width = 220, rowHeight = 32;
  StyleId style{};
  FontId font = INVALID_FONT;
};
enum class CommandType : uint8_t {
  PushClip,
  PopClip,
  DrawRect,
  DrawLine,
  DrawSprite,
  DrawNineSlice,
  DrawText,
  DrawRasterText,
  DrawHint
};
struct Command {
  CommandType type = CommandType::DrawRect;
  FontAtlasId fontAtlas = INVALID_FONT_ATLAS;
  SamplerMode sampler = SamplerMode::Linear;
  // For DrawLine, rect.x/y is the start and rect.x+w/y+h is the end.
  Rect rect{}, source{};
  Color color = Color::white();
  ResourceId resource{};
  InputId input{};
  TextboxId textbox{};
  NineSlice nineSlice{};
  std::optional<HSVFilter> hsv;
  std::optional<Color> tint;
  TextId textTexture = INVALID_TEXT;
  std::string text;
  size_t cursor = 0, anchor = 0;
  bool editable = false, multiline = false, placeholder = false, grayscale = false,
       centered = false, autoFit = false;
};
enum Dirty : uint8_t { Clean = 0, Layout = 1, Visual = 2, InputDirty = 4 };
inline constexpr float HintDelaySeconds = .5f, HintFadeSeconds = .2f;

class UIContext {
public:
  UIContext() = default;
  ~UIContext();
  UIContext(const UIContext &) = delete;
  UIContext &operator=(const UIContext &) = delete;
  ViewId createView(std::string name);
  bool changeView(ViewId id);
  bool setViewEnabled(ViewId id, bool enabled);
  ViewId activeView() const { return active_; }
  ContainerId rootContainer(ViewId id) const;
  bool destroyView(ViewId id);
  ContainerId createContainer(float width = 0, float height = 0);
  ButtonId createButton(std::string text, uint32_t actionId = 0);
  CheckboxId createCheckbox(bool checked = false, uint32_t actionId = 0);
  LabelId createLabel(std::string text);
  InputId createInput(std::string placeholder = {}, uint32_t actionId = 0);
  TextboxId createTextbox(std::string placeholder = {}, uint32_t actionId = 0);
  ComboId createCombo(std::vector<std::string> items, uint32_t actionId = 0,
                      size_t visibleLines = 5);
  ImageId createImage(ResourceId resource);
  StyleId createStyle(Style style = {});
  ResourceId createResource(TextureId texture, Rect source);
  bool setResource(ResourceId resource, TextureId texture, Rect source);
  ResourceId createSpriteResource(const Sprite &sprite,
                                  std::string_view animation);
  bool setStyle(StyleId, Style);
  Result<ElementId> add(ContainerId parent, ComponentRef child, Layer layer,
                        Placement placement);
  Result<ElementId> addInnerContainer(ContainerId parent, ContainerId child,
                                      Placement p) {
    return add(parent, componentRef(ComponentType::Container, child),
               Layer::Inner, p);
  }
  Result<ElementId> addOuterContainer(ContainerId parent, ContainerId child,
                                      Placement p) {
    return add(parent, componentRef(ComponentType::Container, child),
               Layer::Outer, p);
  }
  Result<ElementId> addButton(ContainerId parent, ButtonId child, Layer l,
                              Placement p) {
    return add(parent, componentRef(ComponentType::Button, child), l, p);
  }
  Result<ElementId> addCheckbox(ContainerId parent, CheckboxId child, Layer l,
                                Placement p) {
    return add(parent, componentRef(ComponentType::Checkbox, child), l, p);
  }
  Result<ElementId> addLabel(ContainerId parent, LabelId child, Layer l,
                             Placement p) {
    return add(parent, componentRef(ComponentType::Label, child), l, p);
  }
  Result<ElementId> addInput(ContainerId parent, InputId child, Layer l,
                             Placement p) {
    return add(parent, componentRef(ComponentType::Input, child), l, p);
  }
  Result<ElementId> addTextbox(ContainerId parent, TextboxId child, Layer l,
                               Placement p) {
    return add(parent, componentRef(ComponentType::Textbox, child), l, p);
  }
  Result<ElementId> addCombo(ContainerId parent, ComboId child, Layer l,
                             Placement p) {
    return add(parent, componentRef(ComponentType::Combo, child), l, p);
  }
  Result<ElementId> addImage(ContainerId parent, ImageId child, Layer l,
                             Placement p) {
    return add(parent, componentRef(ComponentType::Image, child), l, p);
  }
  bool remove(ElementId id);
  bool destroyContainer(ContainerId id);
  bool setMargins(ContainerId, Insets);
  bool setContainerSize(ContainerId, float width, float height);
  bool setScrollable(ContainerId, bool);
  bool setResizable(ContainerId, bool);
  bool setFollowParentResize(ContainerId, bool);
  bool setDraggable(ContainerId, bool);
  bool setDragRegion(ContainerId, Rect localRegion);
  bool setSizeLimits(ContainerId, float minWidth, float minHeight,
                     float maxWidth = 0, float maxHeight = 0);
  bool setHitBackground(ContainerId, bool);
  bool setContainerAction(ContainerId, uint32_t actionId);
  bool setScroll(ContainerId, float x, float y);
  bool setPlacement(ElementId, Placement);
  bool setVisible(ElementId, bool);
  bool setEnabled(ElementId, bool);
  bool setButtonEnabled(ButtonId, bool);
  bool setButtonStyle(ButtonId, StyleId);
  bool setButtonFont(ButtonId, FontId);
  bool setButtonIcon(ButtonId, ResourceId);
  // Passing an empty string removes the hint. Components may be unattached.
  bool addHint(ComponentRef, std::string);
  bool addHint(ElementId id, std::string text);
  bool addHint(ContainerId id, std::string text) { return addHint(componentRef(ComponentType::Container, id), std::move(text)); }
  bool addHint(ButtonId id, std::string text) { return addHint(componentRef(ComponentType::Button, id), std::move(text)); }
  bool addHint(CheckboxId id, std::string text) { return addHint(componentRef(ComponentType::Checkbox, id), std::move(text)); }
  bool addHint(LabelId id, std::string text) { return addHint(componentRef(ComponentType::Label, id), std::move(text)); }
  bool addHint(InputId id, std::string text) { return addHint(componentRef(ComponentType::Input, id), std::move(text)); }
  bool addHint(TextboxId id, std::string text) { return addHint(componentRef(ComponentType::Textbox, id), std::move(text)); }
  bool addHint(ComboId id, std::string text) { return addHint(componentRef(ComponentType::Combo, id), std::move(text)); }
  bool addHint(ImageId id, std::string text) { return addHint(componentRef(ComponentType::Image, id), std::move(text)); }
  bool setCheckboxChecked(CheckboxId, bool);
  bool setCheckboxEnabled(CheckboxId, bool);
  bool setCheckboxStyle(CheckboxId, StyleId);
  bool setContainerStyle(ContainerId, StyleId);
  bool setScrollbarStyles(ContainerId, StyleId track, StyleId thumb);
  bool setLabelStyle(LabelId, StyleId);
  bool setImageStyle(ImageId, StyleId);
  bool setImageSampler(ImageId, SamplerMode);
  bool setInputStyle(InputId, StyleId);
  bool setInputFont(InputId, FontId);
  // The renderer owns the atlas; INVALID_FONT_ATLAS restores the default.
  bool setInputFontAtlas(InputId, FontAtlasId);
  // Uniformly fit the full value into the field, including padding and caret.
  bool setInputAutoFit(InputId, bool enabled);
  bool setTextboxStyle(TextboxId, StyleId);
  bool setTextboxFont(TextboxId, FontId);
  bool setComboStyle(ComboId, StyleId);
  bool setComboScrollbarStyles(ComboId, StyleId track, StyleId thumb);
  bool setComboFont(ComboId, FontId);
  bool setLabelText(LabelId, std::string);
  bool setLabelColor(LabelId, Color);
  bool setLabelFont(LabelId, FontId);
  // The application owns the atlas. INVALID_FONT_ATLAS restores normal text.
  bool setLabelFontAtlas(LabelId, FontAtlasId);
  bool setInputText(InputId, std::string);
  bool setTextboxText(TextboxId, std::string);
  void setViewport(float width, float height);
  void update(float deltaSeconds = 0);
  void prepareStaticText(Renderer &, Window &, FontId);
  void prepareLabelTextures(Renderer &, Window &, FontId);
  void buildRenderCommands();
  void submitRenderCommands(Renderer &, Frame &, Target &, TextureManager &);
  bool processEvent(const SDL_Event &, SDL_Window *window = nullptr);
  // Call on a right-button press (or any application-defined trigger).
  // Selection emits ContextMenuSelected with the supplied source/contextId.
  bool openContextMenu(float x, float y, std::vector<ContextMenuItem> items,
                       ComponentRef source = {}, uint64_t contextId = 0,
                       ContextMenuStyle style = {});
  void closeContextMenu();
  bool contextMenuOpen() const { return !contextItems_.empty(); }
  Rect contextMenuRect(size_t level = 0) const;
  size_t contextMenuDepth() const { return contextLevels_.size(); }
  ElementId hitTest(float x, float y);
  std::optional<SDL_SystemCursor> resizeCursorAt(float x, float y);
  std::vector<UIEvent> drainEvents();
  const std::vector<Command> &commands() const { return commands_; }
  const Element *element(ElementId id) const { return elements_.tryGet(id); }
  const Container *container(ContainerId id) const {
    return containers_.tryGet(id);
  }
  const Button *button(ButtonId id) const { return buttons_.tryGet(id); }
  const Checkbox *checkbox(CheckboxId id) const { return checkboxes_.tryGet(id); }
  const Label *label(LabelId id) const { return labels_.tryGet(id); }
  const Style *style(StyleId id) const { return styles_.tryGet(id); }
  const Image *image(ImageId id) const { return images_.tryGet(id); }
  const Resource *resource(ResourceId id) const { return resources_.tryGet(id); }
  const Input *input(InputId id) const { return inputs_.tryGet(id); }
  const Textbox *textbox(TextboxId id) const { return textboxes_.tryGet(id); }
  const Combo *combo(ComboId id) const { return combos_.tryGet(id); }
  uint64_t layoutPasses() const { return layoutPasses_; }
  void forceLayout() {
    measureDirty_ = true;
    dirty_ |= Layout | Visual;
  }

private:
  struct ResizeGrip {
    ContainerId container{};
    uint8_t edges = 0;
  };
  ResizeGrip resizeGripAt(float x, float y);
  void setResizeCursor(std::optional<SDL_SystemCursor> cursor);
  void refreshResizeCursor();
  bool valid(ComponentRef) const;
  Input *editable(ComponentRef);
  size_t textCursorAt(ElementId, float x, float y) const;
  uint32_t actionFor(ComponentRef) const;
  ElementId attached(ComponentRef) const;
  void setAttached(ComponentRef, ElementId);
  void captureFollowParentBaseline(ContainerId);
  void destroyComponent(ComponentRef);
  void layoutContainer(ContainerId, Rect, Rect, int depth);
  void emitContainer(ContainerId, Rect, int depth);
  void emitComboPopup();
  void emitContextMenu();
  bool contextSourceAvailable(ComponentRef) const;
  bool contextMenuEvent(const SDL_Event &);
  const std::vector<ContextMenuItem> &contextLevelItems(size_t) const;
  size_t contextVisibleRows(size_t level = 0) const;
  std::optional<size_t> contextLevelAt(float x, float y) const;
  std::optional<size_t> contextOptionAt(float x, float y, size_t level) const;
  void openContextSubmenu(size_t level, size_t index);
  void selectContextOption(size_t level, size_t index);
  size_t comboVisibleRows(ComboId) const;
  Rect comboPopupRect(ComboId) const;
  std::optional<size_t> comboOptionAt(float x, float y) const;
  void showCombo(ComboId);
  void closeCombo();
  ElementId hitContainer(ContainerId, float, float, Rect, int depth) const;
  ElementId hintHitContainer(ContainerId, float, float, Rect, int depth) const;
  struct Hint {
    ComponentRef component{};
    std::string text;
    FontId font = INVALID_FONT;
    TextId texture = INVALID_TEXT;
  };
  Hint *currentHint();
  void updateHint(float deltaSeconds);
  void resetHint();
  void setFocus(ElementId, SDL_Window *);
  void setHover(ElementId);
  void clearInteraction(ElementId);
  void clearSubtreeInteraction(ElementId);
  bool wheel(ContainerId, float, float);
  void markLayout() {
    measureDirty_ = true;
    dirty_ |= Layout | Visual | InputDirty;
  }
  ComponentPool<View, ViewTag> views_;
  ComponentPool<Container, ContainerTag> containers_;
  ComponentPool<Element, ElementTag> elements_;
  ComponentPool<Button, ButtonTag> buttons_;
  ComponentPool<Checkbox, CheckboxTag> checkboxes_;
  ComponentPool<Label, LabelTag> labels_;
  ComponentPool<Input, InputTag> inputs_;
  ComponentPool<Textbox, TextboxTag> textboxes_;
  ComponentPool<Combo, ComboTag> combos_;
  ComponentPool<Image, ImageTag> images_;
  ComponentPool<Style, StyleTag> styles_;
  ComponentPool<Resource, ResourceTag> resources_;
  ViewId active_{};
  ElementId focused_{}, hovered_{}, captured_{};
  ComboId openCombo_{};
  std::optional<size_t> hoveredOption_, pressedOption_;
  std::vector<ContextMenuItem> contextItems_;
  ContextMenuStyle contextStyle_{};
  ComponentRef contextSource_{};
  uint64_t contextId_ = 0;
  struct ContextLevel {
    size_t parentItem = 0, first = 0;
    std::optional<size_t> highlighted, pressed;
  };
  float contextX_ = 0, contextY_ = 0;
  std::vector<ContextLevel> contextLevels_;
  struct ContextCaption {
    std::string text;
    FontId font = INVALID_FONT;
    Color color = Color::white();
    TextId texture = INVALID_TEXT;
  };
  std::vector<ContextCaption> contextCaptions_;
  FontId contextFont_ = INVALID_FONT;
  ContainerId resizing_{};
  ContainerId dragging_{};
  uint8_t resizeEdges_ = 0;
  float dragStartMouseX_ = 0, dragStartMouseY_ = 0;
  float dragStartOuterX_ = 0, dragStartOuterY_ = 0;
  float lastMouseX_ = 0, lastMouseY_ = 0;
  bool mouseInside_ = false;
  float viewportW_ = 1024, viewportH_ = 768;
  SDL_Window *lastWindow_ = nullptr;
  std::array<SDL_Cursor *, SDL_SYSTEM_CURSOR_COUNT> systemCursors_{};
  SDL_Cursor *activeResizeCursor_ = nullptr;
  uint8_t dirty_ = Layout | Visual | InputDirty;
  bool measureDirty_ = true, commandsBuilt_ = false;
  bool staticTextPending_ = false;
  uint64_t layoutPasses_ = 0;
  std::vector<Command> commands_;
  std::vector<Hint> hints_;
  ComponentRef hintTarget_{};
  float hintElapsed_ = 0, hintOpacity_ = 0;
  std::vector<Rect> clipStack_;
  struct TextHitStop {
    size_t byte = 0, row = 0;
    float x = 0;
  };
  struct TextHitCache {
    ElementId element{};
    FontId font = INVALID_FONT;
    FontAtlasId fontAtlas = INVALID_FONT_ATLAS;
    std::string text;
    Rect elementRect{}, textRect{};
    float scaleX = 1, scaleY = 1, scrollX = 0, scrollY = 0,
          lineHeight = 1, glyphScale = 1;
    bool autoFit = false;
    std::vector<TextHitStop> stops;
  };
  std::vector<TextHitCache> textHitCaches_;
  std::vector<UIEvent> events_;
};
} // namespace dusk::ui
