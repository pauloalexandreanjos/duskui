#pragma once

#include "graphics.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dusk::ui {

struct Insets {
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;
};

struct Sprite {
  TextureId texture = INVALID_TEXTURE_ID;
  Rect source{};

  bool valid() const { return texture != INVALID_TEXTURE_ID; }
};

struct WindowStyle;

struct SpriteImageSource {
  std::string id;
  std::string path;
};

class SpriteCatalog {
public:
  bool load(const std::string &jsonPath);
  Sprite get(std::string_view part, TextureId texture) const;
  Sprite getById(std::string_view id, TextureId texture) const;
  WindowStyle windowStyle(
      const std::unordered_map<std::string, TextureId> &textures) const;
  const std::vector<SpriteImageSource> &images() const { return m_images; }
  std::string_view windowName() const { return m_windowName; }
  Size windowSize() const { return m_windowSize; }
  std::string_view sourceImage() const { return m_sourceImage; }

private:
  struct Definition {
    std::string name;
    std::string imageId;
    Rect source{};
  };

  std::string m_sourceImage;
  std::string m_windowName = "Window";
  Size m_windowSize{480.0f, 320.0f};
  float m_topBorderSize = 72.0f;
  float m_leftBorderSize = 34.0f;
  float m_rightBorderSize = 34.0f;
  float m_bottomBorderSize = 37.0f;
  float m_closeSize = 42.0f;
  Color m_contentColor{0.075f, 0.060f, 0.050f, 1.0f};
  std::array<std::string, 9> m_regions{};
  std::array<std::string, 3> m_closeSprites{};
  std::vector<SpriteImageSource> m_images;
  std::unordered_map<std::string, Definition> m_definitions;
  std::unordered_map<std::string, std::string> m_names;
};

struct WindowStyle {
  Sprite topLeft;
  Sprite topRight;
  Sprite bottomLeft;
  Sprite bottomRight;
  Sprite topBorder;
  Sprite bottomBorder;
  Sprite leftBorder;
  Sprite rightBorder;
  Sprite center;
  Sprite closeNormal;
  Sprite closeHover;
  Sprite closePressed;
  float topBorderSize = 72.0f;
  float leftBorderSize = 34.0f;
  float rightBorderSize = 34.0f;
  float bottomBorderSize = 37.0f;
  float closeSize = 42.0f;
  Color contentColor = Color(0.075f, 0.060f, 0.050f, 1.0f);
  Color titleColor = Color(0.94f, 0.84f, 0.67f, 1.0f);
};

struct ButtonStyle {
  Color normal = Color(0.20f, 0.15f, 0.11f, 1.0f);
  Color hover = Color(0.34f, 0.24f, 0.14f, 1.0f);
  Color pressed = Color(0.12f, 0.10f, 0.08f, 1.0f);
  Color focused = Color(0.27f, 0.20f, 0.14f, 1.0f);
  Color disabled = Color(0.15f, 0.14f, 0.13f, 1.0f);
  Color text = Color(0.95f, 0.89f, 0.79f, 1.0f);
  Color border = Color(0.69f, 0.51f, 0.30f, 1.0f);
  float borderWidth = 1.0f;
};

enum class Flow { Absolute, Horizontal, Vertical };
enum class HorizontalAlignment { Left, Center, Right };
enum class VerticalAlignment { Top, Center, Bottom };

class UIContext;
class Painter;
class UIEvent;

class Element {
public:
  explicit Element(Rect bounds = {});
  virtual ~Element() = default;
  Element(const Element &) = delete;
  Element &operator=(const Element &) = delete;

  template <typename T, typename... Args> T &emplaceChild(Args &&...args) {
    static_assert(std::is_base_of<Element, T>::value,
                  "Child widgets must derive from Element");
    auto child = std::make_unique<T>(std::forward<Args>(args)...);
    T &result = *child;
    adoptChild(std::move(child));
    return result;
  }

  void setBounds(Rect bounds);
  Rect bounds() const { return m_bounds; }
  Rect screenBounds() const { return m_screenBounds; }
  void setAlignment(HorizontalAlignment horizontal,
                    VerticalAlignment vertical);
  void setHorizontalAlignment(HorizontalAlignment alignment);
  void setVerticalAlignment(VerticalAlignment alignment);
  void clearAlignment();
  void setVisible(bool visible);
  bool visible() const { return m_visible; }
  void setEnabled(bool enabled);
  bool enabled() const { return m_enabled; }
  void setId(std::string id) { m_id = std::move(id); }
  std::string_view id() const { return m_id; }
  Element *parent() const { return m_parent; }
  void setFillWidth(bool fill);
  void setFillHeight(bool fill);
  bool focused() const { return m_focused; }
  bool hovered() const { return m_hovered; }

protected:
  virtual void paint(Painter &painter);
  virtual void onEvent(UIEvent &event);
  virtual Rect contentBounds() const;
  virtual Pos childrenOrigin() const;
  virtual bool clipsChildren() const { return false; }
  virtual bool acceptsPointer() const { return true; }
  virtual bool wantsTextInput() const { return false; }
  void setFlow(Flow flow, float gap = 0.0f, Insets padding = {});
  void setFocusable(bool focusable) { m_focusable = focusable; }
  void invalidateLayout();
  float desiredChildrenHeight() const;

private:
  friend class UIContext;
  friend class Window;
  friend class Painter;
  void adoptChild(std::unique_ptr<Element> child);
  void attach(UIContext *context);
  void layoutAt(float parentX, float parentY, Rect inheritedClip,
                Rect layoutBounds, float availableWidth,
                float availableHeight);
  Element *hitTest(float x, float y, Rect inheritedClip);
  void paintTree(Painter &painter, Rect inheritedClip);
  void collectFocusable(std::vector<Element *> &out);
  void setFocused(bool value);
  void setHovered(bool value);

  Rect m_bounds;
  Rect m_layoutBounds;
  Rect m_screenBounds;
  Rect m_clipBounds;
  Element *m_parent = nullptr;
  UIContext *m_context = nullptr;
  std::vector<std::unique_ptr<Element>> m_children;
  Flow m_flow = Flow::Absolute;
  Insets m_padding{};
  float m_gap = 0.0f;
  bool m_fillWidth = false;
  bool m_fillHeight = false;
  HorizontalAlignment m_horizontalAlignment = HorizontalAlignment::Left;
  VerticalAlignment m_verticalAlignment = VerticalAlignment::Top;
  bool m_alignHorizontal = false;
  bool m_alignVertical = false;
  bool m_visible = true;
  bool m_enabled = true;
  bool m_focusable = false;
  bool m_focused = false;
  bool m_hovered = false;
  std::string m_id;
};

class Painter {
public:
  bool drawRect(Rect rect, Color color);
  bool drawOutline(Rect rect, Color color, float thickness = 1.0f);
  bool drawSprite(const Sprite &sprite, Rect destination);
  bool drawSprite(const Sprite &sprite, Rect destination,
                  SamplerMode samplerMode);
  void drawText(std::string_view text, float x, float y,
                Color color = Color::white());
  Size measureText(std::string_view text) const;
  Rect clip() const { return m_clip; }

private:
  friend class UIContext;
  friend class Element;
  Painter(Renderer &renderer, Frame &frame, Target &target,
          TextureManager &textures, Rect clip);
  bool drawSpriteInternal(const Sprite &sprite, Rect destination,
                          const SamplerMode *samplerMode);
  Rect intersection(Rect a, Rect b) const;

  Renderer &m_renderer;
  Frame &m_frame;
  Target &m_target;
  TextureManager &m_textures;
  Rect m_clip;
};

class Panel : public Element {
public:
  using Element::Element;
  void setLayout(Flow flow, float gap = 0.0f, Insets padding = {}) {
    setFlow(flow, gap, padding);
  }
};

class Label : public Element {
public:
  explicit Label(std::string text = {}, Rect bounds = {});
  void setText(std::string text);
  std::string_view text() const { return m_text; }
  void setColor(Color color) { m_color = color; }

protected:
  void paint(Painter &painter) override;

private:
  std::string m_text;
  Color m_color = Color(0.90f, 0.84f, 0.74f, 1.0f);
};

class Image : public Element {
public:
  Image(Sprite sprite = {}, Rect bounds = {});
  void setSprite(Sprite sprite) { m_sprite = sprite; }

protected:
  void paint(Painter &painter) override;

private:
  Sprite m_sprite;
};

class Button : public Element {
public:
  explicit Button(std::string text = {}, Rect bounds = {},
                  std::shared_ptr<const ButtonStyle> style = {});
  void setText(std::string text);
  void setStyle(std::shared_ptr<const ButtonStyle> style);
  void setOnClick(std::function<void()> callback);

protected:
  void paint(Painter &painter) override;
  void onEvent(UIEvent &event) override;

private:
  std::string m_text;
  std::shared_ptr<const ButtonStyle> m_style;
  std::function<void()> m_onClick;
  bool m_pressed = false;
};

class SimpleButton : public Element {
public:
  explicit SimpleButton(Rect bounds = {});
  void setOnClick(std::function<void()> callback);
  void setColors(Color normal, Color hover, Color pressed,
                 Color border = Color(0.69f, 0.51f, 0.30f, 1.0f));

protected:
  void paint(Painter &painter) override;
  void onEvent(UIEvent &event) override;

private:
  Color m_normal = Color(0.20f, 0.15f, 0.11f, 1.0f);
  Color m_hover = Color(0.34f, 0.24f, 0.14f, 1.0f);
  Color m_pressedColor = Color(0.12f, 0.10f, 0.08f, 1.0f);
  Color m_border = Color(0.69f, 0.51f, 0.30f, 1.0f);
  bool m_pressed = false;
  std::function<void()> m_onClick;
};

class TextInput : public Element {
public:
  explicit TextInput(Rect bounds = {}, std::size_t maxCharacters = 128);
  void setText(std::string text);
  std::string_view text() const { return m_text; }
  void setPlaceholder(std::string placeholder);
  void setReadOnly(bool readOnly) { m_readOnly = readOnly; }
  void setOnChange(std::function<void(std::string_view)> callback);
  void setOnSubmit(std::function<void(std::string_view)> callback);

protected:
  void paint(Painter &painter) override;
  void onEvent(UIEvent &event) override;
  bool wantsTextInput() const override { return true; }

private:
  void insert(std::string_view text);
  void eraseSelection();
  void moveCursor(std::size_t position, bool extendSelection);
  std::size_t caretAt(float x) const;
  std::size_t caretIndex(std::size_t byteOffset) const;
  void changed();

  std::string m_text;
  std::string m_placeholder;
  std::string m_composition;
  std::size_t m_cursor = 0;
  std::size_t m_selectionStart = 0;
  std::size_t m_selectionEnd = 0;
  std::size_t m_maxCharacters;
  float m_textScroll = 0.0f;
  std::vector<float> m_caretPositions;
  std::vector<std::size_t> m_caretByteOffsets;
  bool m_caretPositionsDirty = true;
  bool m_readOnly = false;
  bool m_selecting = false;
  std::function<void(std::string_view)> m_onChange;
  std::function<void(std::string_view)> m_onSubmit;
};

class ScrollView : public Panel {
public:
  explicit ScrollView(Rect bounds = {});
  float scrollOffset() const { return m_scrollOffset; }

protected:
  void paint(Painter &painter) override;
  void onEvent(UIEvent &event) override;
  Rect contentBounds() const override;
  Pos childrenOrigin() const override;
  bool clipsChildren() const override { return true; }

private:
  float contentHeight() const;
  float m_scrollOffset = 0.0f;
};

class Window : public Element {
public:
  Window(Rect bounds, std::string title, WindowStyle style = {});
  void setTitle(std::string title);
  std::string_view title() const { return m_title; }
  void setStyle(WindowStyle style);
  void setOnClose(std::function<void()> callback);
  void close();
  void setMinimized(bool minimized);
  bool minimized() const { return m_minimized; }
  void setMinimumSize(Size size);
  Size contentSize() const;
  void setModal(bool modal);
  bool modal() const { return m_modal; }

protected:
  void paint(Painter &painter) override;
  void onEvent(UIEvent &event) override;
  Rect contentBounds() const override;
  bool clipsChildren() const override { return true; }

private:
  friend class UIContext;
  bool inCloseButton(float x, float y) const;
  void clampToViewport();

  std::string m_title;
  WindowStyle m_style;
  std::function<void()> m_onClose;
  Size m_minimumSize{280.0f, 170.0f};
  bool m_dragging = false;
  bool m_closePressed = false;
  bool m_minimized = false;
  bool m_modal = false;
  float m_dragOffsetX = 0.0f;
  float m_dragOffsetY = 0.0f;
  float m_expandedHeight = 0.0f;
};

class SimpleWindow : public Panel {
public:
  SimpleWindow(Rect bounds, std::string title);
  void setTitle(std::string title);
  std::string_view title() const { return m_title; }
  void setMinimumSize(Size size);
  void setLayout(Flow flow, float gap = 0.0f, Insets padding = {});
  void setColors(Color title, Color content, Color border);
  void setOnClose(std::function<void()> callback);
  void close();

protected:
  void paint(Painter &painter) override;
  void onEvent(UIEvent &event) override;
  Rect contentBounds() const override;
  bool clipsChildren() const override { return true; }

private:
  Rect closeButtonBounds() const;
  Rect resizeHandleBounds() const;

  std::string m_title;
  Size m_minimumSize{200.0f, 140.0f};
  Color m_titleColor{0.17f, 0.25f, 0.28f, 1.0f};
  Color m_contentColor{0.075f, 0.095f, 0.10f, 1.0f};
  Color m_borderColor{0.35f, 0.60f, 0.62f, 1.0f};
  Insets m_contentPadding{};
  std::function<void()> m_onClose;
  float m_titleHeight = 42.0f;
  float m_dragOffsetX = 0.0f;
  float m_dragOffsetY = 0.0f;
  bool m_dragging = false;
  bool m_resizing = false;
  bool m_closePressed = false;
};

class ModalDialog : public Window {
public:
  ModalDialog(Rect bounds, std::string title, WindowStyle style = {});
};

class UIEvent {
public:
  const SDL_Event &source() const { return m_source; }
  bool handled() const { return m_handled; }
  void consume() { m_handled = true; }
  void capturePointer() { m_captureRequested = true; }
  void releasePointer() { m_releaseRequested = true; }
  float mouseX() const { return m_mouseX; }
  float mouseY() const { return m_mouseY; }

private:
  friend class UIContext;
  UIEvent(const SDL_Event &source, float mouseX, float mouseY)
      : m_source(source), m_mouseX(mouseX), m_mouseY(mouseY) {}

  const SDL_Event &m_source;
  float m_mouseX;
  float m_mouseY;
  bool m_handled = false;
  bool m_captureRequested = false;
  bool m_releaseRequested = false;
};

class UIContext {
public:
  explicit UIContext(SDL_Window *window = nullptr);
  UIContext(const UIContext &) = delete;
  UIContext &operator=(const UIContext &) = delete;

  Window &createWindow(Rect bounds, std::string title,
                       WindowStyle style = {});
  ModalDialog &createModal(Rect bounds, std::string title,
                           WindowStyle style = {});
  template <typename T, typename... Args> T &createOverlay(Args &&...args) {
    static_assert(std::is_base_of<Element, T>::value,
                  "Overlay elements must derive from Element");
    auto element = std::make_unique<T>(std::forward<Args>(args)...);
    T &result = *element;
    result.attach(this);
    m_overlays.emplace_back(std::move(element));
    invalidateLayout();
    return result;
  }
  bool processEvent(const SDL_Event &event);
  void update(float deltaSeconds);
  void render(Renderer &renderer, Frame &frame, Target &target,
              TextureManager &textures);
  void setViewport(float width, float height);
  void setWindow(SDL_Window *window);
  Element *focusedElement() const { return m_focused; }

private:
  friend class Window;
  friend class Element;
  void invalidateLayout() { m_layoutDirty = true; }
  void ensureLayout();
  Pos toUiCoordinates(float x, float y) const;
  void setFocus(Element *element);
  void moveFocus(bool backwards);
  bool dispatch(Element *target, const SDL_Event &event, float x, float y);
  Element *hitTest(float x, float y, Window *onlyWindow = nullptr);
  Window *topModal() const;
  Window *containingWindow(Element *element) const;
  void bringToFront(Window *window);
  void updateHover(Element *hovered);

  SDL_Window *m_window = nullptr;
  std::vector<std::unique_ptr<Window>> m_windows;
  std::vector<std::unique_ptr<Element>> m_overlays;
  Element *m_focused = nullptr;
  Element *m_capture = nullptr;
  Element *m_hovered = nullptr;
  float m_width = 1024.0f;
  float m_height = 768.0f;
  float m_mouseX = 0.0f;
  float m_mouseY = 0.0f;
  bool m_layoutDirty = true;
};

} // namespace dusk::ui
