#include <cmath>
#include <duskui/ui.hpp>
#include <iterator>
#include <utility>

namespace dusk::ui {
namespace {
Rect intersect(Rect a, Rect b) {
  float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
  return {x, y, std::max(0.f, std::min(a.x + a.w, b.x + b.w) - x),
          std::max(0.f, std::min(a.y + a.h, b.y + b.h) - y)};
}
bool inside(Rect r, float x, float y) {
  return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y && x < r.x + r.w &&
         y < r.y + r.h;
}
float axis(float origin, float available, float size, float offset,
           Alignment align) {
  switch (align) {
  case Alignment::Start:
    return origin + offset;
  case Alignment::Center:
    return origin + (available - size) * .5f;
  case Alignment::End:
    return origin + available - size - offset;
  }
  return origin;
}
float bounded(float v, float lo, float hi) {
  return std::clamp(v, lo, hi > 0 ? hi : std::numeric_limits<float>::max());
}
Rect contentRect(Rect r, Insets m) {
  return {r.x + m.left, r.y + m.top, std::max(0.f, r.w - m.left - m.right),
          std::max(0.f, r.h - m.top - m.bottom)};
}
Rect viewport(float w, float h) {
  return {0, 0, std::max(0.f, w), std::max(0.f, h)};
}
Color grayscale(Color color) {
  float gray = (color.red() + color.green() + color.blue()) / 3.f;
  return {gray, gray, gray, color.alpha()};
}
Rect resourceSource(const Resource &resource) {
  if (resource.sprite != INVALID_SPRITE_ID) {
    if (const auto *frame = resource.spriteState.currentFrame())
      return frame->source;
  }
  return resource.source;
}
bool sameColor(Color a, Color b) {
  return a.red() == b.red() && a.green() == b.green() && a.blue() == b.blue() &&
         a.alpha() == b.alpha();
}
Rect dragHandle(const Container &c) {
  const Rect &local = c.dragRegion;
  return {c.outer.x + local.x, c.outer.y + local.y,
          local.w > 0 ? local.w : std::max(0.f, c.outer.w - local.x),
          local.h > 0 ? local.h
                      : (c.margins.top > 0 ? float(c.margins.top) : 32.f)};
}
std::optional<SDL_SystemCursor> cursorForEdges(uint8_t edges) {
  switch (edges) {
  case 1:
  case 2:
    return SDL_SYSTEM_CURSOR_EW_RESIZE;
  case 4:
  case 8:
    return SDL_SYSTEM_CURSOR_NS_RESIZE;
  case 1 | 4:
  case 2 | 8:
    return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
  case 2 | 4:
  case 1 | 8:
    return SDL_SYSTEM_CURSOR_NESW_RESIZE;
  default:
    return std::nullopt;
  }
}
} // namespace

UIContext::~UIContext() {
  if (!SDL_WasInit(SDL_INIT_VIDEO))
    return;
  setResizeCursor(std::nullopt);
  for (SDL_Cursor *cursor : systemCursors_)
    if (cursor)
      SDL_DestroyCursor(cursor);
}
void UIContext::setResizeCursor(std::optional<SDL_SystemCursor> shape) {
  if (!SDL_WasInit(SDL_INIT_VIDEO)) {
    activeResizeCursor_ = nullptr;
    return;
  }
  if (!shape) {
    if (activeResizeCursor_ && SDL_GetCursor() == activeResizeCursor_)
      SDL_SetCursor(SDL_GetDefaultCursor());
    activeResizeCursor_ = nullptr;
    return;
  }
  if (!lastWindow_)
    return;
  SDL_Cursor *&cursor = systemCursors_[static_cast<size_t>(*shape)];
  if (!cursor)
    cursor = SDL_CreateSystemCursor(*shape);
  if (!cursor) {
    setResizeCursor(std::nullopt);
    return;
  }
  if (cursor && activeResizeCursor_ == cursor && SDL_GetCursor() == cursor)
    return;
  if (SDL_SetCursor(cursor))
    activeResizeCursor_ = cursor;
  else
    setResizeCursor(std::nullopt);
}

void UIContext::refreshResizeCursor() {
  // Headless contexts must keep layout lazy. Cursor queries need a live window.
  if (!lastWindow_)
    return;
  if (resizing_.valid()) {
    setResizeCursor(cursorForEdges(resizeEdges_));
    return;
  }
  update();
  setResizeCursor(mouseInside_ && !captured_.valid() && !dragging_.valid() &&
                          !comboOptionAt(lastMouseX_, lastMouseY_)
                      ? resizeCursorAt(lastMouseX_, lastMouseY_)
                      : std::nullopt);
}

ViewId UIContext::createView(std::string name) {
  ContainerId root = containers_.create();
  ViewId id = views_.create(View{root, std::move(name), true});
  containers_.tryGet(root)->owner = id;
  if (!active_.valid())
    active_ = id;
  markLayout();
  return id;
}
bool UIContext::changeView(ViewId id) {
  if (!views_.contains(id))
    return false;
  closeContextMenu();
  closeCombo();
  setResizeCursor(std::nullopt);
  setFocus({}, lastWindow_);
  active_ = id;
  mouseInside_ = false;
  resetHint();
  hovered_ = {};
  captured_ = {};
  resizing_ = {};
  dragging_ = {};
  markLayout();
  return true;
}
bool UIContext::setViewEnabled(ViewId id, bool enabled) {
  auto *v = views_.tryGet(id);
  if (!v)
    return false;
  v->enabled = enabled;
  if (!enabled && id == active_) {
    closeContextMenu();
    mouseInside_ = false;
    resetHint();
    closeCombo();
    setResizeCursor(std::nullopt);
    setFocus({}, lastWindow_);
    hovered_ = {};
    captured_ = {};
    resizing_ = {};
    dragging_ = {};
  }
  markLayout();
  return true;
}
ContainerId UIContext::rootContainer(ViewId id) const {
  auto *v = views_.tryGet(id);
  return v ? v->rootContainer : ContainerId{};
}
bool UIContext::destroyView(ViewId id) {
  auto *v = views_.tryGet(id);
  if (!v)
    return false;
  if (active_ == id) {
    closeContextMenu();
    closeCombo();
    setResizeCursor(std::nullopt);
    setFocus({}, lastWindow_);
    mouseInside_ = false;
    resetHint();
  }
  ContainerId root = v->rootContainer;
  containers_.tryGet(root)->owner = {};
  destroyContainer(root);
  views_.destroy(id);
  if (active_ == id) {
    active_ = {};
    for (size_t i = 0; i < views_.slots(); ++i)
      if (views_.handleAt(i).valid()) {
        active_ = views_.handleAt(i);
        break;
      }
  }
  markLayout();
  return true;
}
ContainerId UIContext::createContainer(float w, float h) {
  Container c;
  c.width = std::max(0.f, w);
  c.height = std::max(0.f, h);
  return containers_.create(std::move(c));
}
ButtonId UIContext::createButton(std::string s, uint32_t a) {
  Button b;
  b.text = std::move(s);
  b.actionId = a;
  auto id = buttons_.create(std::move(b));
  staticTextPending_ = true;
  return id;
}
CheckboxId UIContext::createCheckbox(bool checked, uint32_t actionId) {
  Checkbox checkbox;
  checkbox.checked = checked;
  checkbox.actionId = actionId;
  return checkboxes_.create(checkbox);
}
LabelId UIContext::createLabel(std::string s) {
  Label l;
  l.text = std::move(s);
  auto id = labels_.create(std::move(l));
  staticTextPending_ = true;
  return id;
}
InputId UIContext::createInput(std::string s, uint32_t actionId) {
  Input i;
  i.placeholder = std::move(s);
  i.actionId = actionId;
  return inputs_.create(std::move(i));
}
TextboxId UIContext::createTextbox(std::string s, uint32_t actionId) {
  Textbox box;
  box.placeholder = std::move(s);
  box.actionId = actionId;
  return textboxes_.create(std::move(box));
}
ComboId UIContext::createCombo(std::vector<std::string> s, uint32_t a,
                               size_t visibleLines) {
  Combo c;
  c.items = std::move(s);
  c.actionId = a;
  c.visibleLines = std::max(size_t(1), visibleLines);
  auto id = combos_.create(std::move(c));
  staticTextPending_ = true;
  return id;
}
ImageId UIContext::createImage(ResourceId resource) {
  if (!resources_.contains(resource))
    return {};
  return images_.create(Image{resource});
}
StyleId UIContext::createStyle(Style s) { return styles_.create(std::move(s)); }
ResourceId UIContext::createResource(TextureId id, Rect source) {
  return resources_.create(Resource{id, source});
}
bool UIContext::setResource(ResourceId id, TextureId texture, Rect source) {
  auto *resource = resources_.tryGet(id);
  if (!resource || texture < 0 || !std::isfinite(source.x) || !std::isfinite(source.y) ||
      !std::isfinite(source.w) || !std::isfinite(source.h) || source.w <= 0 || source.h <= 0)
    return false;
  *resource = Resource{texture, source};
  dirty_ |= Visual;
  return true;
}
ResourceId UIContext::createSpriteResource(const Sprite &sprite,
                                           std::string_view animation) {
  Resource resource;
  if (!resource.spriteState.play(sprite, animation))
    return {};
  resource.sprite = sprite.id();
  return resources_.create(std::move(resource));
}
bool UIContext::setStyle(StyleId id, Style s) {
  auto *p = styles_.tryGet(id);
  if (!p)
    return false;
  *p = std::move(s);
  for (size_t i = 0; i < labels_.slots(); ++i) {
    auto *label = labels_.tryGet(labels_.handleAt(i));
    if (!label || label->style != id)
      continue;
    label->color = p->text;
    if (p->font != INVALID_FONT)
      label->font = p->font;
    label->rasterizedText = INVALID_TEXT;
  }
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::valid(ComponentRef r) const {
  switch (r.type) {
  case ComponentType::Container:
    return containers_.contains({r.index, r.generation});
  case ComponentType::Button:
    return buttons_.contains({r.index, r.generation});
  case ComponentType::Checkbox:
    return checkboxes_.contains({r.index, r.generation});
  case ComponentType::Label:
    return labels_.contains({r.index, r.generation});
  case ComponentType::Input:
    return inputs_.contains({r.index, r.generation});
  case ComponentType::Textbox:
    return textboxes_.contains({r.index, r.generation});
  case ComponentType::Combo:
    return combos_.contains({r.index, r.generation});
  case ComponentType::Image:
    return images_.contains({r.index, r.generation});
  }
  return false;
}
Input *UIContext::editable(ComponentRef r) {
  if (r.type == ComponentType::Input)
    return inputs_.tryGet({r.index, r.generation});
  if (r.type == ComponentType::Textbox)
    return textboxes_.tryGet({r.index, r.generation});
  return nullptr;
}
size_t UIContext::textCursorAt(ElementId id, float x, float y) const {
  const auto *element = elements_.tryGet(id);
  if (!element)
    return 0;
  const auto ref = element->component;
  const Input *input = ref.type == ComponentType::Input
                           ? inputs_.tryGet({ref.index, ref.generation})
                       : ref.type == ComponentType::Textbox
                           ? textboxes_.tryGet({ref.index, ref.generation})
                           : nullptr;
  if (!input)
    return 0;
  const auto it = std::find_if(textHitCaches_.begin(), textHitCaches_.end(),
                               [&](const TextHitCache &cache) {
                                 return cache.element == id;
                               });
  if (it == textHitCaches_.end() || it->text != input->text ||
      it->font != input->font || it->fontAtlas != input->fontAtlas ||
      it->autoFit != input->autoFit ||
      it->elementRect.x != element->rect.x ||
      it->elementRect.y != element->rect.y ||
      it->elementRect.w != element->rect.w ||
      it->elementRect.h != element->rect.h || it->stops.empty())
    return input->text.size();
  const float px = ((x - it->textRect.x) * it->scaleX + it->scrollX) / it->glyphScale;
  const float py = ((y - it->textRect.y) * it->scaleY + it->scrollY) / it->glyphScale;
  const size_t lastRow = it->stops.back().row;
  const size_t row = py <= 0 ? 0 : std::min(lastRow, size_t(py / it->lineHeight));
  size_t closest = 0;
  float distance = std::numeric_limits<float>::infinity();
  for (const auto &stop : it->stops) {
    if (stop.row != row)
      continue;
    const float delta = std::abs(stop.x - px);
    if (delta < distance) {
      distance = delta;
      closest = stop.byte;
    }
  }
  return closest;
}
uint32_t UIContext::actionFor(ComponentRef r) const {
  switch (r.type) {
  case ComponentType::Container: {
    auto *value = containers_.tryGet({r.index, r.generation});
    return value ? value->actionId : 0;
  }
  case ComponentType::Button: {
    auto *value = buttons_.tryGet({r.index, r.generation});
    return value ? value->actionId : 0;
  }
  case ComponentType::Checkbox: {
    auto *value = checkboxes_.tryGet({r.index, r.generation});
    return value ? value->actionId : 0;
  }
  case ComponentType::Input: {
    auto *value = inputs_.tryGet({r.index, r.generation});
    return value ? value->actionId : 0;
  }
  case ComponentType::Textbox: {
    auto *value = textboxes_.tryGet({r.index, r.generation});
    return value ? value->actionId : 0;
  }
  case ComponentType::Combo: {
    auto *value = combos_.tryGet({r.index, r.generation});
    return value ? value->actionId : 0;
  }
  case ComponentType::Label:
  case ComponentType::Image:
    return 0;
  }
  return 0;
}
ElementId UIContext::attached(ComponentRef r) const {
  switch (r.type) {
  case ComponentType::Container: {
    auto *p = containers_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Button: {
    auto *p = buttons_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Checkbox: {
    auto *p = checkboxes_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Label: {
    auto *p = labels_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Input: {
    auto *p = inputs_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Textbox: {
    auto *p = textboxes_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Combo: {
    auto *p = combos_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  case ComponentType::Image: {
    auto *p = images_.tryGet({r.index, r.generation});
    return p ? p->placement : ElementId{};
  }
  }
  return {};
}
void UIContext::setAttached(ComponentRef r, ElementId e) {
  switch (r.type) {
  case ComponentType::Container:
    containers_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Button:
    buttons_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Checkbox:
    checkboxes_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Label:
    labels_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Input:
    inputs_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Textbox:
    textboxes_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Combo:
    combos_.tryGet({r.index, r.generation})->placement = e;
    break;
  case ComponentType::Image:
    images_.tryGet({r.index, r.generation})->placement = e;
    break;
  }
}
Result<ElementId> UIContext::add(ContainerId parent, ComponentRef child,
                                 Layer layer, Placement p) {
  auto *c = containers_.tryGet(parent);
  if (!c || !valid(child))
    return {{}, Error::InvalidHandle};
  if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.width) ||
      !std::isfinite(p.height) || p.width < 0 || p.height < 0)
    return {{}, Error::InvalidSize};
  if (layer == Layer::Inner ? c->innerCount >= INNER_BUFFER_SIZE
                            : c->outerCount >= OUTER_BUFFER_SIZE)
    return {{}, Error::Capacity};
  if (child.type == ComponentType::Container) {
    ContainerId walk = parent, target{child.index, child.generation};
    while (walk.valid()) {
      if (walk == target)
        return {{}, Error::Cycle};
      auto *w = containers_.tryGet(walk);
      if (!w || !w->placement.valid())
        break;
      auto *e = elements_.tryGet(w->placement);
      if (!e)
        break;
      walk = e->parent;
    }
  }
  if (attached(child).valid() ||
      (child.type == ComponentType::Container &&
       containers_.tryGet({child.index, child.generation})->owner.valid()))
    return {{}, Error::AlreadyAttached};
  Element e;
  e.component = child;
  e.parent = parent;
  e.layer = layer;
  e.placement = p;
  e.attached = true;
  ElementId id = elements_.create(std::move(e));
  // Re-fetch after pool mutation; the container pool itself was unchanged.
  c = containers_.tryGet(parent);
  if (layer == Layer::Inner)
    c->innerElements[c->innerCount++] = id;
  else
    c->outerElements[c->outerCount++] = id;
  setAttached(child, id);
  if (child.type == ComponentType::Container)
    captureFollowParentBaseline({child.index, child.generation});
  markLayout();
  return {id, Error::None};
}
void UIContext::captureFollowParentBaseline(ContainerId id) {
  auto *child = containers_.tryGet(id);
  if (!child || !child->followParentResize || !child->placement.valid())
    return;
  auto *placement = elements_.tryGet(child->placement);
  auto *parent = placement ? containers_.tryGet(placement->parent) : nullptr;
  if (!parent)
    return;
  float width = parent->owner.valid() ? viewportW_ : parent->width;
  float height = parent->owner.valid() ? viewportH_ : parent->height;
  if (placement->layer == Layer::Inner) {
    width = std::max(0.f, width - parent->margins.left - parent->margins.right);
    height =
        std::max(0.f, height - parent->margins.top - parent->margins.bottom);
  }
  child->followBaseParentWidth = width;
  child->followBaseParentHeight = height;
  child->followBaseWidth = placement->placement.width;
  child->followBaseHeight = placement->placement.height;
  child->followParentBaseValid = true;
}
void UIContext::clearInteraction(ElementId id) {
  if (id.valid() && attached(contextSource_) == id)
    closeContextMenu();
  if (id.valid() && attached(hintTarget_) == id)
    resetHint();
  if (auto *combo = combos_.tryGet(openCombo_); combo && combo->placement == id)
    closeCombo();
  if (hovered_ == id)
    hovered_ = {};
  if (focused_ == id)
    setFocus({}, lastWindow_);
  if (captured_ == id) {
    setResizeCursor(std::nullopt);
    captured_ = {};
    resizing_ = {};
    dragging_ = {};
  }
}
void UIContext::clearSubtreeInteraction(ElementId ancestor) {
  auto belongs = [&](ElementId candidate) {
    while (candidate.valid()) {
      if (candidate == ancestor)
        return true;
      auto *e = elements_.tryGet(candidate);
      if (!e)
        return false;
      auto *parent = containers_.tryGet(e->parent);
      if (!parent)
        return false;
      candidate = parent->placement;
    }
    return false;
  };
  if (belongs(attached(contextSource_)))
    closeContextMenu();
  if (auto *combo = combos_.tryGet(openCombo_);
      combo && belongs(combo->placement))
    closeCombo();
  if (belongs(hovered_))
    hovered_ = {};
  if (belongs(captured_)) {
    setResizeCursor(std::nullopt);
    captured_ = {};
    resizing_ = {};
    dragging_ = {};
  }
  if (belongs(focused_))
    setFocus({}, lastWindow_);
  if (belongs(attached(hintTarget_)))
    resetHint();
}
void UIContext::destroyComponent(ComponentRef r) {
  if (r == contextSource_) closeContextMenu();
  if (hintTarget_ == r)
    resetHint();
  std::erase_if(hints_, [&](const Hint &hint) { return hint.component == r; });
  switch (r.type) {
  case ComponentType::Container:
    destroyContainer({r.index, r.generation});
    break;
  case ComponentType::Button:
    buttons_.destroy({r.index, r.generation});
    break;
  case ComponentType::Checkbox:
    checkboxes_.destroy({r.index, r.generation});
    break;
  case ComponentType::Label:
    labels_.destroy({r.index, r.generation});
    break;
  case ComponentType::Input:
    inputs_.destroy({r.index, r.generation});
    break;
  case ComponentType::Textbox:
    textboxes_.destroy({r.index, r.generation});
    break;
  case ComponentType::Combo:
    combos_.destroy({r.index, r.generation});
    break;
  case ComponentType::Image:
    images_.destroy({r.index, r.generation});
    break;
  }
}
bool UIContext::remove(ElementId id) {
  auto *e = elements_.tryGet(id);
  if (!e)
    return false;
  ComponentRef child = e->component;
  ContainerId parent = e->parent;
  Layer layer = e->layer;
  if (auto *c = containers_.tryGet(parent)) {
    auto &a = layer == Layer::Inner ? c->innerElements : c->outerElements;
    auto &n = layer == Layer::Inner ? c->innerCount : c->outerCount;
    for (size_t i = 0; i < n; ++i)
      if (a[i] == id) {
        for (size_t j = i + 1; j < n; ++j)
          a[j - 1] = a[j];
        a[--n] = {};
        break;
      }
  }
  clearInteraction(id);
  setAttached(child, {});
  elements_.destroy(id);
  destroyComponent(child);
  setResizeCursor(std::nullopt);
  markLayout();
  return true;
}
bool UIContext::destroyContainer(ContainerId id) {
  auto *c = containers_.tryGet(id);
  if (!c || c->owner.valid())
    return false;
  if (c->placement.valid())
    return remove(c->placement);
  while (c->innerCount) {
    ElementId e = c->innerElements[c->innerCount - 1];
    remove(e);
    c = containers_.tryGet(id);
  }
  while (c->outerCount) {
    ElementId e = c->outerElements[c->outerCount - 1];
    remove(e);
    c = containers_.tryGet(id);
  }
  std::erase_if(hints_, [&](const Hint &hint) {
    return hint.component == componentRef(ComponentType::Container, id);
  });
  containers_.destroy(id);
  markLayout();
  return true;
}
bool UIContext::setMargins(ContainerId id, Insets m) {
  auto *c = containers_.tryGet(id);
  if (!c)
    return false;
  c->margins = m;
  markLayout();
  return true;
}
bool UIContext::setContainerSize(ContainerId id, float w, float h) {
  auto *c = containers_.tryGet(id);
  if (!c || !std::isfinite(w) || !std::isfinite(h) || w < 0 || h < 0)
    return false;
  c->width = bounded(w, c->minWidth, c->maxWidth);
  c->height = bounded(h, c->minHeight, c->maxHeight);
  c->followParentBaseValid = false;
  if (c->placement.valid()) {
    auto *e = elements_.tryGet(c->placement);
    if (e) {
      e->placement.width = c->width;
      e->placement.height = c->height;
    }
  }
  captureFollowParentBaseline(id);
  markLayout();
  return true;
}
bool UIContext::setScrollable(ContainerId id, bool b) {
  auto *c = containers_.tryGet(id);
  if (!c)
    return false;
  c->scrollable = b;
  markLayout();
  return true;
}
bool UIContext::setResizable(ContainerId id, bool b) {
  auto *c = containers_.tryGet(id);
  if (!c)
    return false;
  if (c->resizable == b)
    return true;
  c->resizable = b;
  if (!b) {
    if (resizing_ == id) {
      resizing_ = {};
      resizeEdges_ = 0;
      captured_ = {};
    }
  }
  refreshResizeCursor();
  return true;
}
bool UIContext::setFollowParentResize(ContainerId id, bool enabled) {
  auto *c = containers_.tryGet(id);
  if (!c)
    return false;
  if (c->followParentResize == enabled)
    return true;
  c->followParentResize = enabled;
  c->followParentBaseValid = false;
  if (enabled)
    captureFollowParentBaseline(id);
  markLayout();
  return true;
}
bool UIContext::setDraggable(ContainerId id, bool b) {
  auto *c = containers_.tryGet(id);
  if (!c)
    return false;
  c->m_draggable = b;
  if (!b && dragging_ == id) {
    dragging_ = {};
    captured_ = {};
  }
  return true;
}
bool UIContext::setDragRegion(ContainerId id, Rect region) {
  auto *c = containers_.tryGet(id);
  if (!c || !std::isfinite(region.x) || !std::isfinite(region.y) ||
      !std::isfinite(region.w) || !std::isfinite(region.h) || region.w < 0 ||
      region.h < 0)
    return false;
  c->dragRegion = region;
  return true;
}
bool UIContext::setSizeLimits(ContainerId id, float minW, float minH,
                              float maxW, float maxH) {
  auto *c = containers_.tryGet(id);
  if (!c || minW < 0 || minH < 0 || (maxW > 0 && maxW < minW) ||
      (maxH > 0 && maxH < minH))
    return false;
  c->minWidth = minW;
  c->minHeight = minH;
  c->maxWidth = maxW;
  c->maxHeight = maxH;
  return setContainerSize(id, c->width, c->height);
}
bool UIContext::setHitBackground(ContainerId id, bool b) {
  auto *c = containers_.tryGet(id);
  if (!c)
    return false;
  c->hitBackground = b;
  dirty_ |= InputDirty;
  return true;
}
bool UIContext::setContainerAction(ContainerId id, uint32_t actionId) {
  auto *container = containers_.tryGet(id);
  if (!container)
    return false;
  container->actionId = actionId;
  return true;
}
bool UIContext::setScroll(ContainerId id, float x, float y) {
  auto *c = containers_.tryGet(id);
  if (!c || !c->scrollable)
    return false;
  update();
  float nx = std::clamp(x, c->scrollMinX, c->scrollMaxX),
        ny = std::clamp(y, c->scrollMinY, c->scrollMaxY);
  if (nx == c->scrollX && ny == c->scrollY)
    return false;
  c->scrollX = nx;
  c->scrollY = ny;
  dirty_ |= Layout | Visual | InputDirty;
  return true;
}
bool UIContext::setPlacement(ElementId id, Placement p) {
  auto *e = elements_.tryGet(id);
  if (!e || p.width < 0 || p.height < 0)
    return false;
  e->placement = p;
  if (e->component.type == ComponentType::Container) {
    auto *c = containers_.tryGet({e->component.index, e->component.generation});
    c->width = p.width;
    c->height = p.height;
    c->followParentBaseValid = false;
    captureFollowParentBaseline({e->component.index, e->component.generation});
  }
  markLayout();
  return true;
}
bool UIContext::setVisible(ElementId id, bool b) {
  auto *e = elements_.tryGet(id);
  if (!e)
    return false;
  if (e->placement.visible == b)
    return true;
  e->placement.visible = b;
  if (!b) {
    clearSubtreeInteraction(id);
  }
  markLayout();
  refreshResizeCursor();
  return true;
}
bool UIContext::setEnabled(ElementId id, bool b) {
  auto *e = elements_.tryGet(id);
  if (!e)
    return false;
  if (e->placement.enabled == b)
    return true;
  e->placement.enabled = b;
  if (!b) {
    clearSubtreeInteraction(id);
  }
  dirty_ |= Visual | InputDirty;
  refreshResizeCursor();
  return true;
}
bool UIContext::setButtonEnabled(ButtonId id, bool enabled) {
  auto *button = buttons_.tryGet(id);
  if (!button)
    return false;
  button->enabled = enabled;
  if (!enabled && button->placement.valid())
    clearInteraction(button->placement);
  dirty_ |= Visual | InputDirty;
  return true;
}
bool UIContext::setButtonStyle(ButtonId id, StyleId s) {
  auto *p = buttons_.tryGet(id);
  if (!p || !styles_.contains(s))
    return false;
  p->style = s;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setButtonFont(ButtonId id, FontId font) {
  auto *button = buttons_.tryGet(id);
  if (!button)
    return false;
  button->font = font;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setButtonIcon(ButtonId id, ResourceId icon) {
  auto *button = buttons_.tryGet(id);
  if (!button || (icon.valid() && !resources_.contains(icon)))
    return false;
  button->icon = icon;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::addHint(ComponentRef component, std::string text) {
  if (!valid(component)) return false;
  auto it = std::find_if(hints_.begin(), hints_.end(), [&](const Hint &hint) {
    return hint.component == component;
  });
  if (it != hints_.end() && it->text != text && hintTarget_ == component)
    resetHint();
  if (text.empty()) {
    if (it != hints_.end()) hints_.erase(it);
  } else if (it == hints_.end()) {
    hints_.push_back({component, std::move(text)});
  } else if (it->text != text) {
    it->text = std::move(text);
    it->texture = INVALID_TEXT;
  }
  dirty_ |= Visual;
  return true;
}
bool UIContext::addHint(ElementId id, std::string text) {
  auto *element = elements_.tryGet(id);
  return element && addHint(element->component, std::move(text));
}
bool UIContext::setCheckboxChecked(CheckboxId id, bool checked) {
  auto *checkbox = checkboxes_.tryGet(id);
  if (!checkbox) return false;
  checkbox->checked = checked;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setCheckboxEnabled(CheckboxId id, bool enabled) {
  auto *checkbox = checkboxes_.tryGet(id);
  if (!checkbox) return false;
  checkbox->enabled = enabled;
  if (!enabled && checkbox->placement.valid()) clearInteraction(checkbox->placement);
  dirty_ |= Visual | InputDirty;
  return true;
}
bool UIContext::setCheckboxStyle(CheckboxId id, StyleId style) {
  auto *checkbox = checkboxes_.tryGet(id);
  if (!checkbox || !styles_.contains(style)) return false;
  checkbox->style = style;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setContainerStyle(ContainerId id, StyleId s) {
  auto *p = containers_.tryGet(id);
  if (!p || !styles_.contains(s))
    return false;
  p->style = s;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setScrollbarStyles(ContainerId id, StyleId track,
                                   StyleId thumb) {
  auto *container = containers_.tryGet(id);
  if (!container || !styles_.contains(track) || !styles_.contains(thumb))
    return false;
  container->scrollbarTrackStyle = track;
  container->scrollbarThumbStyle = thumb;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setLabelStyle(LabelId id, StyleId s) {
  auto *label = labels_.tryGet(id);
  auto *selected = styles_.tryGet(s);
  if (!label || !selected)
    return false;
  label->style = s;
  label->color = selected->text;
  if (selected->font != INVALID_FONT)
    label->font = selected->font;
  label->rasterizedText = INVALID_TEXT;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setImageStyle(ImageId id, StyleId s) {
  auto *image = images_.tryGet(id);
  if (!image || !styles_.contains(s))
    return false;
  image->style = s;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setImageSampler(ImageId id, SamplerMode sampler) {
  auto *image = images_.tryGet(id);
  if (!image || (sampler != SamplerMode::Linear && sampler != SamplerMode::Nearest))
    return false;
  if (image->sampler != sampler) {
    image->sampler = sampler;
    dirty_ |= Visual;
  }
  return true;
}
bool UIContext::setInputStyle(InputId id, StyleId s) {
  auto *p = inputs_.tryGet(id);
  auto *selected = styles_.tryGet(s);
  if (!p || !selected)
    return false;
  p->style = s;
  if (selected->font != INVALID_FONT)
    p->font = selected->font;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setInputFont(InputId id, FontId font) {
  auto *input = inputs_.tryGet(id);
  if (!input)
    return false;
  input->font = font;
  return true;
}
bool UIContext::setInputAutoFit(InputId id, bool enabled) {
  auto *input = inputs_.tryGet(id);
  if (!input)
    return false;
  if (input->autoFit != enabled) {
    input->autoFit = enabled;
    input->scrollX = 0;
    dirty_ |= Visual;
  }
  return true;
}
bool UIContext::setInputFontAtlas(InputId id, FontAtlasId atlas) {
  auto *input = inputs_.tryGet(id);
  if (!input || atlas < INVALID_FONT_ATLAS)
    return false;
  if (input->fontAtlas != atlas) {
    input->fontAtlas = atlas;
    input->scrollX = 0;
    dirty_ |= Visual;
  }
  return true;
}
bool UIContext::setTextboxStyle(TextboxId id, StyleId s) {
  auto *box = textboxes_.tryGet(id);
  auto *selected = styles_.tryGet(s);
  if (!box || !selected)
    return false;
  box->style = s;
  if (selected->font != INVALID_FONT)
    box->font = selected->font;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setTextboxFont(TextboxId id, FontId font) {
  auto *box = textboxes_.tryGet(id);
  if (!box)
    return false;
  box->font = font;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setComboStyle(ComboId id, StyleId s) {
  auto *p = combos_.tryGet(id);
  if (!p || !styles_.contains(s))
    return false;
  p->style = s;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setComboScrollbarStyles(ComboId id, StyleId track,
                                        StyleId thumb) {
  auto *combo = combos_.tryGet(id);
  if (!combo || !styles_.contains(track) || !styles_.contains(thumb))
    return false;
  combo->scrollbarTrackStyle = track;
  combo->scrollbarThumbStyle = thumb;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setComboFont(ComboId id, FontId font) {
  auto *combo = combos_.tryGet(id);
  if (!combo)
    return false;
  combo->font = font;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setLabelText(LabelId id, std::string s) {
  auto *p = labels_.tryGet(id);
  if (!p)
    return false;
  if (p->text == s)
    return true;
  p->text = std::move(s);
  p->dynamic = true;
  p->rasterizedText = INVALID_TEXT;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setLabelColor(LabelId id, Color color) {
  auto *label = labels_.tryGet(id);
  if (!label)
    return false;
  label->color = color;
  label->rasterizedText = INVALID_TEXT;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setLabelFont(LabelId id, FontId font) {
  auto *label = labels_.tryGet(id);
  if (!label)
    return false;
  label->font = font;
  label->rasterizedText = INVALID_TEXT;
  staticTextPending_ = true;
  dirty_ |= Visual;
  return true;
}
bool UIContext::setLabelFontAtlas(LabelId id, FontAtlasId atlas) {
  auto *label = labels_.tryGet(id);
  if (!label || atlas < INVALID_FONT_ATLAS)
    return false;
  if (label->fontAtlas != atlas) {
    label->fontAtlas = atlas;
    label->rasterizedText = INVALID_TEXT;
    staticTextPending_ = true;
    dirty_ |= Visual;
  }
  return true;
}
bool UIContext::setInputText(InputId id, std::string s) {
  auto *p = inputs_.tryGet(id);
  if (!p)
    return false;
  p->text = std::move(s);
  p->cursor = p->anchor = p->text.size();
  dirty_ |= Visual;
  return true;
}
bool UIContext::setTextboxText(TextboxId id, std::string s) {
  auto *box = textboxes_.tryGet(id);
  if (!box)
    return false;
  box->text = std::move(s);
  box->cursor = box->anchor = box->text.size();
  box->scrollX = box->scrollY = 0;
  dirty_ |= Visual;
  return true;
}
void UIContext::setViewport(float w, float h) {
  w = std::max(0.f, w);
  h = std::max(0.f, h);
  if (w != viewportW_ || h != viewportH_) {
    viewportW_ = w;
    viewportH_ = h;
    if (!contextLevels_.empty()) {
      contextLevels_.resize(1);
      contextLevels_[0].highlighted.reset();
      contextLevels_[0].pressed.reset();
    }
    markLayout();
  }
}
void UIContext::layoutContainer(ContainerId id, Rect outer, Rect inherited,
                                int depth) {
  if (depth > 128)
    return;
  auto *c = containers_.tryGet(id);
  if (!c)
    return;
  c->outer = outer;
  c->content = contentRect(outer, c->margins);
  c->clip = intersect(inherited, outer);
  auto resizeFollowers = [&](Layer layer) {
    const Rect base = layer == Layer::Inner ? c->content : c->outer;
    const uint16_t count =
        layer == Layer::Inner ? c->innerCount : c->outerCount;
    for (size_t i = 0; i < count; ++i) {
      const ElementId eid =
          layer == Layer::Inner ? c->innerElements[i] : c->outerElements[i];
      auto *e = elements_.tryGet(eid);
      if (!e || e->component.type != ComponentType::Container)
        continue;
      auto *child =
          containers_.tryGet({e->component.index, e->component.generation});
      if (!child || !child->followParentResize)
        continue;
      if (!child->followParentBaseValid) {
        child->followBaseParentWidth = base.w;
        child->followBaseParentHeight = base.h;
        child->followBaseWidth = e->placement.width;
        child->followBaseHeight = e->placement.height;
        child->followParentBaseValid = true;
      }
      const float width =
          bounded(std::max(0.f, child->followBaseWidth + base.w -
                                    child->followBaseParentWidth),
                  child->minWidth, child->maxWidth);
      const float height =
          bounded(std::max(0.f, child->followBaseHeight + base.h -
                                    child->followBaseParentHeight),
                  child->minHeight, child->maxHeight);
      e->placement.width = child->width = width;
      e->placement.height = child->height = height;
    }
  };
  resizeFollowers(Layer::Inner);
  resizeFollowers(Layer::Outer);
  if (measureDirty_) {
    float minX = 0, minY = 0, maxX = c->content.w, maxY = c->content.h;
    // Content extents are measured before scroll. Empty content stays at zero.
    bool has = false;
    float childMinX = 0, childMinY = 0, childMaxX = 0, childMaxY = 0;
    for (size_t i = 0; i < c->innerCount; ++i) {
      auto *e = elements_.tryGet(c->innerElements[i]);
      if (!e || !e->placement.visible)
        continue;
      auto p = e->placement;
      float x = axis(0, c->content.w, p.width, p.x, p.alignX),
            y = axis(0, c->content.h, p.height, p.y, p.alignY);
      if (!has) {
        childMinX = x;
        childMinY = y;
        childMaxX = x + p.width;
        childMaxY = y + p.height;
        has = true;
      } else {
        childMinX = std::min(childMinX, x);
        childMinY = std::min(childMinY, y);
        childMaxX = std::max(childMaxX, x + p.width);
        childMaxY = std::max(childMaxY, y + p.height);
      }
    }
    if (has) {
      minX = std::min(0.f, childMinX);
      minY = std::min(0.f, childMinY);
      maxX = std::max(c->content.w, childMaxX);
      maxY = std::max(c->content.h, childMaxY);
    }
    c->scrollMinX = c->scrollable ? minX : 0;
    c->scrollMaxX = c->scrollable ? std::max(0.f, maxX - c->content.w) : 0;
    c->scrollMinY = c->scrollable ? minY : 0;
    c->scrollMaxY = c->scrollable ? std::max(0.f, maxY - c->content.h) : 0;
  }
  c->scrollX = std::clamp(c->scrollX, c->scrollMinX, c->scrollMaxX);
  c->scrollY = std::clamp(c->scrollY, c->scrollMinY, c->scrollMaxY);
  auto layoutChildren = [&](Layer layer) {
    auto *container = containers_.tryGet(id);
    uint16_t n =
        layer == Layer::Inner ? container->innerCount : container->outerCount;
    for (size_t i = 0; i < n; ++i) {
      container = containers_.tryGet(id);
      ElementId eid = layer == Layer::Inner ? container->innerElements[i]
                                            : container->outerElements[i];
      auto *e = elements_.tryGet(eid);
      if (!e)
        continue;
      Placement p = e->placement;
      Rect base = layer == Layer::Inner ? container->content : container->outer;
      Rect clip = layer == Layer::Inner
                      ? intersect(inherited, container->content)
                      : inherited;
      float sx = layer == Layer::Inner ? container->scrollX : 0,
            sy = layer == Layer::Inner ? container->scrollY : 0;
      Rect r{axis(base.x, base.w, p.width, p.x, p.alignX) - sx,
             axis(base.y, base.h, p.height, p.y, p.alignY) - sy, p.width,
             p.height};
      e->rect = r;
      e->clip = intersect(clip, r);
      if (e->component.type == ComponentType::Container)
        layoutContainer({e->component.index, e->component.generation}, r, clip,
                        depth + 1);
    }
  };
  layoutChildren(Layer::Inner);
  layoutChildren(Layer::Outer);
}
void UIContext::update(float deltaSeconds) {
  if (std::isfinite(deltaSeconds) && deltaSeconds > 0) {
    for (size_t i = 0; i < resources_.slots(); ++i) {
      auto *resource = resources_.tryGet(resources_.handleAt(i));
      if (!resource || resource->sprite == INVALID_SPRITE_ID)
        continue;
      const double milliseconds = std::min(
          resource->fractionalMilliseconds + double(deltaSeconds) * 1000.0,
          double(std::numeric_limits<Uint64>::max() / 2));
      const auto wholeMilliseconds = static_cast<Uint64>(milliseconds);
      resource->fractionalMilliseconds = milliseconds - wholeMilliseconds;
      const auto *oldFrame = resource->spriteState.currentFrame();
      const float oldWidth = oldFrame ? oldFrame->source.w : 0;
      const float oldHeight = oldFrame ? oldFrame->source.h : 0;
      resource->spriteState.update(wholeMilliseconds);
      const auto *newFrame = resource->spriteState.currentFrame();
      if (newFrame && (oldWidth != newFrame->source.w || oldHeight != newFrame->source.h)) {
        const auto id = resources_.handleAt(i);
        for (size_t j = 0; j < buttons_.slots(); ++j) {
          const auto *button = buttons_.tryGet(buttons_.handleAt(j));
          if (button && button->icon == id) { dirty_ |= Visual; break; }
        }
        for (size_t j = 0; j < combos_.slots(); ++j) {
          const auto *combo = combos_.tryGet(combos_.handleAt(j));
          const auto *style = combo ? styles_.tryGet(combo->style) : nullptr;
          if (style && style->comboIndicatorResource == id) {
            dirty_ |= Visual;
            break;
          }
        }
      }
    }
  }
  if (dirty_ & Layout) {
    auto *v = views_.tryGet(active_);
    if (v && v->enabled)
      layoutContainer(v->rootContainer, viewport(viewportW_, viewportH_),
                      viewport(viewportW_, viewportH_), 0);
    dirty_ &= ~Layout;
    measureDirty_ = false;
    ++layoutPasses_;
  }
  if (contextMenuOpen() && (contextVisibleRows() == 0 ||
                             !contextSourceAvailable(contextSource_)))
    closeContextMenu();
  updateHint(deltaSeconds);
}
void UIContext::prepareStaticText(Renderer &renderer, Window &window,
                                  FontId font) {
  update();
  if (contextMenuOpen()) {
    const auto *style = styles_.tryGet(contextStyle_.style);
    const FontId selected = contextStyle_.font != INVALID_FONT ? contextStyle_.font
        : style && style->font != INVALID_FONT ? style->font : font;
    if (contextFont_ != selected) {
      contextFont_ = selected;
      dirty_ |= Visual;
    }
    if (selected != INVALID_FONT) {
      const auto prepare =
          [&](auto &&self, const std::vector<ContextMenuItem> &items) -> void {
        for (const auto &item : items) {
          self(self, item.children);
          const Color color = item.enabled
                                  ? (style ? style->text : Color::white())
                                  : Color(.5f, .5f, .5f, 1);
          auto caption =
              std::find_if(contextCaptions_.begin(), contextCaptions_.end(),
                           [&](const ContextCaption &c) {
                             return c.text == item.text && c.font == selected &&
                                    sameColor(c.color, color);
                           });
          if (caption == contextCaptions_.end()) {
            const auto texture =
                renderer.texts().createText(window, item.text, color, selected);
            contextCaptions_.push_back({item.text, selected, color, texture});
            dirty_ |= Visual;
          }
        }
      };
      prepare(prepare, contextItems_);
    }
  }
  if (auto *hint = currentHint(); hint && font != INVALID_FONT &&
      (hint->texture == INVALID_TEXT || hint->font != font)) {
    hint->texture = renderer.texts().createText(window, hint->text,
                                                 Color::white(), font);
    hint->font = font;
    dirty_ |= Visual;
  }
  if (!staticTextPending_)
    return;
  staticTextPending_ = false;
  for (size_t i = 0; i < labels_.slots(); ++i) {
    auto *label = labels_.tryGet(labels_.handleAt(i));
    if (!label || label->fontAtlas != INVALID_FONT_ATLAS || label->dynamic ||
        label->text.empty() ||
        label->rasterizedText != INVALID_TEXT)
      continue;
    const FontId selected = label->font != INVALID_FONT ? label->font : font;
    if (selected == INVALID_FONT)
      continue;
    label->rasterizedText = renderer.texts().createText(window, label->text,
                                                        label->color, selected);
    if (label->rasterizedText != INVALID_TEXT)
      dirty_ |= Visual;
  }
  for (size_t i = 0; i < buttons_.slots(); ++i) {
    auto *button = buttons_.tryGet(buttons_.handleAt(i));
    if (!button || button->text.empty() || button->icon.valid())
      continue;
    auto *style = styles_.tryGet(button->style);
    Color color = style ? style->text : Color::white();
    const FontId selected = button->font != INVALID_FONT ? button->font
                            : style && style->font != INVALID_FONT ? style->font
                                                                   : font;
    if (selected == INVALID_FONT)
      continue;
    if (button->rasterizedText != INVALID_TEXT &&
        sameColor(button->rasterizedColor, color) &&
        button->rasterizedFont == selected)
      continue;
    button->rasterizedText =
        renderer.texts().createText(window, button->text, color, selected);
    button->rasterizedColor = color;
    button->rasterizedFont = selected;
    if (button->rasterizedText != INVALID_TEXT)
      dirty_ |= Visual;
  }
  for (size_t i = 0; i < combos_.slots(); ++i) {
    auto *combo = combos_.tryGet(combos_.handleAt(i));
    if (!combo)
      continue;
    auto *style = styles_.tryGet(combo->style);
    Color color = style ? style->text : Color::white();
    const FontId selected = combo->font != INVALID_FONT            ? combo->font
                            : style && style->font != INVALID_FONT ? style->font
                                                                   : font;
    if (selected == INVALID_FONT)
      continue;
    if (combo->rasterizedItems.size() == combo->items.size() &&
        sameColor(combo->rasterizedColor, color) &&
        combo->rasterizedFont == selected)
      continue;
    combo->rasterizedItems.assign(combo->items.size(), INVALID_TEXT);
    combo->rasterizedColor = color;
    combo->rasterizedFont = selected;
    for (size_t j = 0; j < combo->items.size(); ++j) {
      if (!combo->items[j].empty())
        combo->rasterizedItems[j] = renderer.texts().createText(
            window, combo->items[j], color, selected);
    }
    dirty_ |= Visual;
  }
}
void UIContext::prepareLabelTextures(Renderer &renderer, Window &window,
                                     FontId font) {
  prepareStaticText(renderer, window, font);
}
static void push(std::vector<Command> &out, Rect r) {
  Command c;
  c.type = CommandType::PushClip;
  c.rect = r;
  out.push_back(std::move(c));
}
static void pop(std::vector<Command> &out) {
  Command c;
  c.type = CommandType::PopClip;
  out.push_back(std::move(c));
}
void UIContext::closeCombo() {
  if (auto *combo = combos_.tryGet(openCombo_))
    combo->open = false;
  openCombo_ = {};
  hoveredOption_.reset();
  pressedOption_.reset();
  dirty_ |= Visual;
}
void UIContext::showCombo(ComboId id) {
  closeContextMenu();
  update();
  auto *combo = combos_.tryGet(id);
  if (!combo || comboVisibleRows(id) == 0)
    return;
  closeCombo();
  combo = combos_.tryGet(id);
  openCombo_ = id;
  combo->open = true;
  combo->highlighted = std::min(combo->selected, combo->items.size() - 1);
  size_t rows = comboVisibleRows(id);
  combo->firstVisible =
      std::min(combo->highlighted, combo->items.size() - rows);
  dirty_ |= Visual;
}
size_t UIContext::comboVisibleRows(ComboId id) const {
  auto *combo = combos_.tryGet(id);
  auto *element = combo ? elements_.tryGet(combo->placement) : nullptr;
  if (!combo || !element || !element->placement.visible ||
      !element->placement.enabled || combo->items.empty() ||
      element->rect.w <= 0 || element->rect.h <= 0)
    return 0;
  float below = viewportH_ - element->rect.y - element->rect.h;
  if (below <= 0)
    return 0;
  size_t fit = std::max(size_t(1), size_t(below / element->rect.h));
  return std::min({combo->visibleLines, combo->items.size(), fit});
}
Rect UIContext::comboPopupRect(ComboId id) const {
  auto *combo = combos_.tryGet(id);
  auto *element = combo ? elements_.tryGet(combo->placement) : nullptr;
  size_t rows = comboVisibleRows(id);
  if (!combo || !combo->open || rows == 0)
    return {};
  return {element->rect.x, element->rect.y + element->rect.h, element->rect.w,
          element->rect.h * float(rows)};
}
std::optional<size_t> UIContext::comboOptionAt(float x, float y) const {
  Rect popup = comboPopupRect(openCombo_);
  if (!inside(intersect(popup, viewport(viewportW_, viewportH_)), x, y))
    return std::nullopt;
  auto *combo = combos_.tryGet(openCombo_);
  auto *element = elements_.tryGet(combo->placement);
  size_t rows = comboVisibleRows(openCombo_);
  size_t first = std::min(combo->firstVisible, combo->items.size() - rows);
  size_t row = size_t((y - popup.y) / element->rect.h);
  size_t option = first + row;
  return option < combo->items.size() ? std::optional<size_t>(option)
                                      : std::nullopt;
}
static Command backgroundCommand(const Style *style, Rect rect,
                                 Color fallback) {
  Command command;
  command.type = CommandType::DrawRect;
  command.rect = rect;
  command.color = style && style->noBackground ? Color(0, 0, 0, 0) : fallback;
  if (style && style->backgroundType == BackgroundType::Texture) {
    command.type = CommandType::DrawSprite;
    command.resource = style->resource;
  } else if (style && style->backgroundType == BackgroundType::NineSlice) {
    command.type = CommandType::DrawNineSlice;
    command.nineSlice = style->nineSlice;
  }
  return command;
}
bool UIContext::contextSourceAvailable(ComponentRef source) const {
  const auto *view = views_.tryGet(active_);
  if (!view || !view->enabled)
    return false;
  if (source.index == UINT32_MAX)
    return source.generation == 0;
  if (!valid(source))
    return false;
  if (source.type == ComponentType::Button &&
      !buttons_.tryGet({source.index, source.generation})->enabled)
    return false;
  if (source.type == ComponentType::Checkbox &&
      !checkboxes_.tryGet({source.index, source.generation})->enabled)
    return false;
  auto placed = attached(source);
  if (!placed.valid() &&
      source != componentRef(ComponentType::Container, view->rootContainer))
    return false;
  while (placed.valid()) {
    const auto *e = elements_.tryGet(placed);
    if (!e || !e->placement.visible || !e->placement.enabled)
      return false;
    const auto *parent = containers_.tryGet(e->parent);
    if (!parent)
      return false;
    if (parent->owner.valid())
      return parent->owner == active_;
    placed = parent->placement;
  }
  return source == componentRef(ComponentType::Container, view->rootContainer);
}
bool UIContext::openContextMenu(float x, float y,
                                std::vector<ContextMenuItem> items,
                                ComponentRef source, uint64_t contextId,
                                ContextMenuStyle style) {
  const auto *view = views_.tryGet(active_);
  if (!view || !view->enabled || items.empty() || !std::isfinite(x) ||
      !std::isfinite(y) || !std::isfinite(style.width) ||
      !std::isfinite(style.rowHeight) || style.width <= 0 ||
      style.rowHeight <= 0 || viewportW_ <= 0 || viewportH_ < style.rowHeight ||
      (style.style.valid() && !styles_.contains(style.style)) ||
      !contextSourceAvailable(source))
    return false;
  size_t count = 0;
  const auto valid = [&](auto &&self, const std::vector<ContextMenuItem> &list,
                         size_t depth) -> bool {
    if (depth > 16)
      return false;
    for (const auto &item : list) {
      if (++count > 4096 ||
          (item.icon.valid() && !resources_.contains(item.icon)) ||
          !self(self, item.children, depth + 1))
        return false;
    }
    return true;
  };
  if (!valid(valid, items, 0))
    return false;
  closeCombo();
  setFocus({}, lastWindow_);
  setHover({});
  captured_ = {};
  dragging_ = resizing_ = {};
  setResizeCursor(std::nullopt);
  resetHint();
  contextItems_ = std::move(items);
  contextSource_ = source;
  contextId_ = contextId;
  contextStyle_ = style;
  contextX_ = x;
  contextY_ = y;
  contextLevels_ = {ContextLevel{}};
  dirty_ |= Visual;
  return true;
}
void UIContext::closeContextMenu() {
  if (!contextMenuOpen())
    return;
  contextItems_.clear();
  contextSource_ = {};
  contextId_ = 0;
  contextLevels_.clear();
  dirty_ |= Visual;
}
const std::vector<ContextMenuItem> &
UIContext::contextLevelItems(size_t level) const {
  auto *items = &contextItems_;
  for (size_t i = 1; i <= level; ++i)
    items = &(*items)[contextLevels_[i].parentItem].children;
  return *items;
}
size_t UIContext::contextVisibleRows(size_t level) const {
  if (!contextMenuOpen() || level >= contextLevels_.size() || viewportW_ <= 0 ||
      viewportH_ < contextStyle_.rowHeight)
    return 0;
  return size_t(
      std::min(double(contextLevelItems(level).size()),
               std::floor(double(viewportH_) / contextStyle_.rowHeight)));
}
Rect UIContext::contextMenuRect(size_t level) const {
  const float width = std::min(contextStyle_.width, viewportW_);
  const float height =
      float(contextVisibleRows(level)) * contextStyle_.rowHeight;
  if (height <= 0)
    return {};
  if (level == 0)
    return {std::clamp(contextX_, 0.f, viewportW_ - width),
            std::clamp(contextY_, 0.f, viewportH_ - height), width, height};
  const auto parent = contextMenuRect(level - 1);
  const auto rows = contextVisibleRows(level - 1);
  const auto first = std::min(contextLevels_[level - 1].first,
                              contextLevelItems(level - 1).size() - rows);
  const float x = parent.x + parent.w + width <= viewportW_
                      ? parent.x + parent.w
                      : parent.x - width;
  const float y = parent.y + float(contextLevels_[level].parentItem - first) *
                                 contextStyle_.rowHeight;
  return {std::clamp(x, 0.f, viewportW_ - width),
          std::clamp(y, 0.f, viewportH_ - height), width, height};
}
std::optional<size_t> UIContext::contextLevelAt(float x, float y) const {
  for (size_t i = contextLevels_.size(); i > 0; --i)
    if (inside(contextMenuRect(i - 1), x, y))
      return i - 1;
  return {};
}
std::optional<size_t> UIContext::contextOptionAt(float x, float y,
                                                 size_t level) const {
  const auto rect = contextMenuRect(level);
  if (!inside(rect, x, y))
    return {};
  const auto &items = contextLevelItems(level);
  const size_t first = std::min(contextLevels_[level].first,
                                items.size() - contextVisibleRows(level));
  const size_t index = first + size_t((y - rect.y) / contextStyle_.rowHeight);
  return index < items.size() ? std::optional<size_t>(index) : std::nullopt;
}
void UIContext::openContextSubmenu(size_t level, size_t index) {
  const auto &item = contextLevelItems(level)[index];
  if (!item.enabled || item.children.empty())
    return;
  if (contextLevels_.size() > level + 1 &&
      contextLevels_[level + 1].parentItem == index)
    return;
  contextLevels_.resize(level + 1);
  ContextLevel child;
  child.parentItem = index;
  contextLevels_.push_back(child);
  dirty_ |= Visual;
}
void UIContext::selectContextOption(size_t level, size_t index) {
  const auto &items = contextLevelItems(level);
  if (index >= items.size() || !items[index].enabled)
    return;
  if (!items[index].children.empty()) {
    openContextSubmenu(level, index);
    return;
  }
  events_.push_back({UIEventType::ContextMenuSelected, contextSource_,
                     items[index].actionId,
                     items[index].contextId.value_or(contextId_)});
  closeContextMenu();
}
bool UIContext::contextMenuEvent(const SDL_Event &ev) {
  if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    closeContextMenu();
    return false;
  }
  if (ev.type == SDL_EVENT_MOUSE_MOTION) {
    lastMouseX_ = ev.motion.x;
    lastMouseY_ = ev.motion.y;
    if (const auto level = contextLevelAt(lastMouseX_, lastMouseY_)) {
      const auto option = contextOptionAt(lastMouseX_, lastMouseY_, *level);
      auto &state = contextLevels_[*level];
      state.highlighted = option;
      if (option && !contextLevelItems(*level)[*option].enabled)
        state.highlighted.reset();
      if (state.highlighted &&
          !contextLevelItems(*level)[*option].children.empty())
        openContextSubmenu(*level, *option);
      else
        contextLevels_.resize(*level + 1);
    }
    dirty_ |= Visual;
    return true;
  }
  if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
      ev.type == SDL_EVENT_MOUSE_BUTTON_UP) {
    lastMouseX_ = ev.button.x;
    lastMouseY_ = ev.button.y;
    const auto level = contextLevelAt(lastMouseX_, lastMouseY_);
    const auto option = level
                            ? contextOptionAt(lastMouseX_, lastMouseY_, *level)
                            : std::nullopt;
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
      for (auto &state : contextLevels_)
        state.pressed.reset();
      if (!option || ev.button.button == SDL_BUTTON_RIGHT)
        closeContextMenu();
      else if (ev.button.button == SDL_BUTTON_LEFT &&
               contextLevelItems(*level)[*option].enabled) {
        contextLevels_[*level].pressed = option;
        if (!contextLevelItems(*level)[*option].children.empty())
          openContextSubmenu(*level, *option);
      }
    } else if (ev.button.button == SDL_BUTTON_LEFT) {
      if (option && contextLevels_[*level].pressed == option)
        selectContextOption(*level, *option);
      for (auto &state : contextLevels_)
        state.pressed.reset();
    }
    dirty_ |= Visual;
    return true;
  }
  if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
    const size_t level = contextLevelAt(lastMouseX_, lastMouseY_)
                             .value_or(contextLevels_.size() - 1);
    const size_t rows = contextVisibleRows(level);
    if (rows) {
      contextLevels_.resize(level + 1);
      auto &state = contextLevels_[level];
      const size_t maxFirst = contextLevelItems(level).size() - rows;
      state.first = std::min(state.first, maxFirst);
      const float direction =
          ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
      if (ev.wheel.y * direction > 0 && state.first > 0)
        --state.first;
      if (ev.wheel.y * direction < 0 && state.first < maxFirst)
        ++state.first;
      state.highlighted.reset();
      state.pressed.reset();
      dirty_ |= Visual;
    }
    return true;
  }
  if (ev.type == SDL_EVENT_KEY_DOWN) {
    size_t level = contextLevels_.size() - 1;
    if (ev.key.key == SDLK_TAB)
      closeContextMenu();
    else if (ev.key.key == SDLK_ESCAPE || ev.key.key == SDLK_LEFT) {
      if (level)
        contextLevels_.pop_back();
      else if (ev.key.key == SDLK_ESCAPE)
        closeContextMenu();
    } else if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_SPACE ||
               ev.key.key == SDLK_RIGHT) {
      const auto highlighted = contextLevels_[level].highlighted;
      if (!ev.key.repeat && highlighted) {
        if (ev.key.key != SDLK_RIGHT ||
            !contextLevelItems(level)[*highlighted].children.empty()) {
          selectContextOption(level, *highlighted);
          if (contextMenuOpen() && contextLevels_.size() > level + 1) {
            auto &child = contextLevels_.back();
            const auto &items = contextLevelItems(level + 1);
            for (size_t i = 0; i < items.size(); ++i)
              if (items[i].enabled) {
                child.highlighted = i;
                const auto rows = contextVisibleRows(level + 1);
                if (rows && i >= rows)
                  child.first = i - rows + 1;
                break;
              }
          }
        }
      }
    } else if (ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN ||
               ev.key.key == SDLK_HOME || ev.key.key == SDLK_END) {
      auto &state = contextLevels_[level];
      const auto &items = contextLevelItems(level);
      const bool backwards = ev.key.key == SDLK_UP || ev.key.key == SDLK_END;
      size_t index =
          state.highlighted.value_or(backwards ? 0 : items.size() - 1);
      if (ev.key.key == SDLK_HOME)
        index = items.size() - 1;
      if (ev.key.key == SDLK_END)
        index = 0;
      for (size_t tries = 0; tries < items.size(); ++tries) {
        index = backwards ? (index == 0 ? items.size() - 1 : index - 1)
                          : (index + 1) % items.size();
        if (items[index].enabled) {
          state.highlighted = index;
          const size_t rows = contextVisibleRows(level);
          state.first = std::min(state.first, items.size() - rows);
          if (index < state.first)
            state.first = index;
          else if (index >= state.first + rows)
            state.first = index - rows + 1;
          break;
        }
      }
      state.pressed.reset();
    }
    dirty_ |= Visual;
    return true;
  }
  return ev.type == SDL_EVENT_KEY_UP || ev.type == SDL_EVENT_TEXT_INPUT ||
         ev.type == SDL_EVENT_TEXT_EDITING;
}
void UIContext::emitContextMenu() {
  if (!contextVisibleRows())
    return;
  const Style fallback;
  const auto *style = styles_.tryGet(contextStyle_.style);
  if (!style)
    style = &fallback;
  push(commands_, viewport(viewportW_, viewportH_));
  for (size_t level = 0; level < contextLevels_.size(); ++level) {
    const auto rect = contextMenuRect(level);
    const auto rows = contextVisibleRows(level);
    const auto &items = contextLevelItems(level);
    const auto &state = contextLevels_[level];
    Command background;
    background.rect = {rect.x + 3, rect.y + 3, rect.w, rect.h};
    background.color = Color(0, 0, 0, .5f);
    commands_.push_back(background);
    background.rect = rect;
    background.color = Color(.04f, .04f, .04f, 1);
    commands_.push_back(background);
    const size_t first = std::min(state.first, items.size() - rows);
    for (size_t row = 0; row < rows; ++row) {
      const size_t index = first + row;
      const auto &item = items[index];
      Rect r{rect.x + 1, rect.y + float(row) * contextStyle_.rowHeight + 1,
             std::max(0.f, rect.w - 2),
             std::max(0.f, contextStyle_.rowHeight - 1)};
      background.rect = r;
      background.color = !item.enabled                ? style->disabled
                         : state.pressed == index     ? style->pressed
                         : state.highlighted == index ? style->hover
                                                      : style->normal;
      commands_.push_back(background);
      push(commands_, r);
      float left = 8;
      if (resources_.contains(item.icon)) {
        Command icon;
        icon.type = CommandType::DrawSprite;
        icon.resource = item.icon;
        const float size = std::min(24.f, std::max(0.f, r.h - 4));
        icon.rect = {r.x + 4, r.y + (r.h - size) / 2, size, size};
        icon.sampler = SamplerMode::Linear;
        commands_.push_back(icon);
        left = size + 12;
      }
      Command text;
      text.type = CommandType::DrawText;
      text.text = item.text;
      text.color = item.enabled ? style->text : Color(.5f, .5f, .5f, 1);
      const auto caption =
          std::find_if(contextCaptions_.begin(), contextCaptions_.end(),
                       [&](const ContextCaption &c) {
                         return c.text == item.text && c.font == contextFont_ &&
                                sameColor(c.color, text.color);
                       });
      if (caption != contextCaptions_.end() &&
          caption->texture != INVALID_TEXT) {
        text.type = CommandType::DrawRasterText;
        text.textTexture = caption->texture;
      }
      const float inset = std::max(0.f, (r.h - 20) * .5f);
      text.rect = {r.x + left, r.y + inset,
                   std::max(0.f, r.w - left - (item.children.empty() ? 8 : 22)),
                   r.h - inset};
      commands_.push_back(std::move(text));
      if (!item.children.empty()) {
        Command arrow;
        arrow.type = CommandType::DrawLine;
        arrow.color = item.enabled ? style->text : Color(.5f, .5f, .5f, 1);
        arrow.rect = {r.x + r.w - 14, r.y + r.h / 2 - 4, 4, 4};
        commands_.push_back(arrow);
        arrow.rect = {r.x + r.w - 10, r.y + r.h / 2, -4, 4};
        commands_.push_back(arrow);
      }
      pop(commands_);
    }
  }
  pop(commands_);
}
void UIContext::emitComboPopup() {
  auto *combo = combos_.tryGet(openCombo_);
  Rect popup = comboPopupRect(openCombo_);
  if (!combo || popup.w <= 0 || popup.h <= 0)
    return;
  auto *element = elements_.tryGet(combo->placement);
  auto *style = styles_.tryGet(combo->style);
  size_t rows = comboVisibleRows(openCombo_);
  size_t first = std::min(combo->firstVisible, combo->items.size() - rows);
  push(commands_, intersect(popup, viewport(viewportW_, viewportH_)));
  Command border;
  border.type = CommandType::DrawRect;
  border.rect = popup;
  border.color = Color(.04f, .05f, .07f, 1);
  commands_.push_back(border);
  for (size_t row = 0; row < rows; ++row) {
    size_t option = first + row;
    Rect r{popup.x + 1, popup.y + float(row) * element->rect.h + 1,
           std::max(0.f, popup.w - 2), std::max(0.f, element->rect.h - 1)};
    Color backgroundColor = Color(.22f, .22f, .27f, 1);
    if (pressedOption_ == option)
      backgroundColor = style ? style->pressed : Color(.12f, .30f, .48f, 1);
    else if (hoveredOption_ == option || combo->highlighted == option)
      backgroundColor = style ? style->hover : Color(.29f, .29f, .35f, 1);
    else if (combo->selected == option)
      backgroundColor = style ? style->focused : Color(.25f, .30f, .40f, 1);
    else
      backgroundColor = style ? style->normal : Color(.22f, .22f, .27f, 1);
    // The skin belongs to the closed control. Popup options use solid state
    // colors so a sprite or nine-slice is not repeated on every row.
    Command background;
    background.type = CommandType::DrawRect;
    background.rect = r;
    background.color = backgroundColor;
    commands_.push_back(background);
    if (combo->items[option].empty())
      continue;
    Command text;
    text.type = option < combo->rasterizedItems.size() &&
                        combo->rasterizedItems[option] != INVALID_TEXT
                    ? CommandType::DrawRasterText
                    : CommandType::DrawText;
    text.text = combo->items[option];
    if (option < combo->rasterizedItems.size())
      text.textTexture = combo->rasterizedItems[option];
    float insetY = std::max(0.f, (r.h - 20) * .5f);
    text.rect = {r.x + 5, r.y + insetY, std::max(0.f, r.w - 10), r.h - insetY};
    text.color = style ? style->text : Color::white();
    commands_.push_back(std::move(text));
  }
  if (combo->items.size() > rows) {
    Rect track{popup.x + popup.w - 5, popup.y + 2, 3,
               std::max(0.f, popup.h - 4)};
    commands_.push_back(
        backgroundCommand(styles_.tryGet(combo->scrollbarTrackStyle), track,
                          Color(.08f, .09f, .12f, 1)));
    Rect thumb = track;
    thumb.h = std::min(
        track.h, std::max(10.f, track.h * float(rows) / combo->items.size()));
    thumb.y = track.y + (track.h - thumb.h) * float(first) /
                            float(combo->items.size() - rows);
    commands_.push_back(
        backgroundCommand(styles_.tryGet(combo->scrollbarThumbStyle), thumb,
                          Color(.55f, .60f, .68f, 1)));
  }
  pop(commands_);
}
void UIContext::emitContainer(ContainerId id, Rect inherited, int depth) {
  if (depth > 128)
    return;
  auto *c = containers_.tryGet(id);
  if (!c)
    return;
  Rect outer = c->outer, content = c->content;
  if (auto *style = styles_.tryGet(c->style);
      style && style->backgroundType != BackgroundType::None) {
    push(commands_, intersect(inherited, outer));
    Command cmd;
    cmd.rect = outer;
    cmd.color = style->backgroundColor;
    if (style->backgroundType == BackgroundType::SolidColor)
      cmd.type = CommandType::DrawRect;
    else if (style->backgroundType == BackgroundType::Texture) {
      cmd.type = CommandType::DrawSprite;
      cmd.resource = style->resource;
    } else {
      cmd.type = CommandType::DrawNineSlice;
      cmd.nineSlice = style->nineSlice;
    }
    commands_.push_back(std::move(cmd));
    pop(commands_);
  }
  auto emitChildren = [&](Layer layer) {
    Rect clip =
        layer == Layer::Inner ? intersect(inherited, content) : inherited;
    push(commands_, clip);
    auto *cp = containers_.tryGet(id);
    uint16_t n = layer == Layer::Inner ? cp->innerCount : cp->outerCount;
    for (size_t i = 0; i < n; ++i) {
      cp = containers_.tryGet(id);
      ElementId eid =
          layer == Layer::Inner ? cp->innerElements[i] : cp->outerElements[i];
      auto *e = elements_.tryGet(eid);
      if (!e || !e->placement.visible)
        continue;
      Rect r = e->rect;
      ComponentRef ref = e->component;
      if (ref.type == ComponentType::Container) {
        emitContainer({ref.index, ref.generation}, clip, depth + 1);
        continue;
      }
      if (r.w <= 0 || r.h <= 0)
        continue;
      if (ref.type == ComponentType::Label) {
        auto *l = labels_.tryGet({ref.index, ref.generation});
        auto *labelStyle = l ? styles_.tryGet(l->style) : nullptr;
        if (labelStyle && labelStyle->backgroundType != BackgroundType::None)
          commands_.push_back(
              backgroundCommand(labelStyle, r, labelStyle->backgroundColor));
        if (l && !l->text.empty()) {
          Command t;
          t.type = l->fontAtlas != INVALID_FONT_ATLAS ||
                           l->rasterizedText == INVALID_TEXT
                       ? CommandType::DrawText
                       : CommandType::DrawRasterText;
          t.rect = r;
          t.color = l->color;
          t.text = l->text;
          t.textTexture = l->rasterizedText;
          t.fontAtlas = l->fontAtlas;
          commands_.push_back(std::move(t));
        }
        continue;
      }
      if (ref.type == ComponentType::Image) {
        auto *image = images_.tryGet({ref.index, ref.generation});
        if (image) {
          const auto *imageStyle = styles_.tryGet(image->style);
          if (imageStyle && imageStyle->noBackground)
            continue;
          if (imageStyle)
            commands_.push_back(
                backgroundCommand(imageStyle, r, imageStyle->backgroundColor));
          else {
            Command cmd;
            cmd.type = CommandType::DrawSprite;
            cmd.rect = r;
            cmd.resource = image->resource;
            commands_.push_back(std::move(cmd));
          }
          commands_.back().sampler = image->sampler;
        }
        continue;
      }
      StyleId sid{};
      ResourceId buttonIcon{};
      std::string value;
      TextId rasterizedText = INVALID_TEXT;
      bool hovered = eid == hovered_, pressed = eid == captured_,
           focused = eid == focused_, disabledButton = false;
      if (ref.type == ComponentType::Button) {
        auto *b = buttons_.tryGet({ref.index, ref.generation});
        if (!b)
          continue;
        sid = b->style;
        value = b->text;
        buttonIcon = b->icon;
        rasterizedText = b->rasterizedText;
        disabledButton = !b->enabled || !e->placement.enabled;
      } else if (ref.type == ComponentType::Checkbox) {
        auto *checkbox = checkboxes_.tryGet({ref.index, ref.generation});
        if (!checkbox) continue;
        sid = checkbox->style;
        disabledButton = !checkbox->enabled || !e->placement.enabled;
      } else if (ref.type == ComponentType::Input ||
                 ref.type == ComponentType::Textbox) {
        auto *p = editable(ref);
        if (!p)
          continue;
        sid = p->style;
        value = p->text.empty() ? p->placeholder : p->text;
      } else if (ref.type == ComponentType::Combo) {
        auto *p = combos_.tryGet({ref.index, ref.generation});
        if (!p)
          continue;
        sid = p->style;
        if (!p->items.empty()) {
          size_t selected = std::min(p->selected, p->items.size() - 1);
          value = p->items[selected];
          if (selected < p->rasterizedItems.size())
            rasterizedText = p->rasterizedItems[selected];
        }
      }
      auto *s = styles_.tryGet(sid);
      Color backgroundColor =
          s ? (e->placement.enabled && !disabledButton ? (pressed   ? s->pressed
                                                          : hovered ? s->hover
                                                          : focused ? s->focused
                                                                    : s->normal)
                                                       : s->disabled)
            : Color(0.22f, 0.22f, 0.27f, 1);
      Command bg = backgroundCommand(s, r, backgroundColor);
      if (s && ref.type == ComponentType::Button &&
          (s->backgroundType == BackgroundType::Texture ||
           s->backgroundType == BackgroundType::NineSlice)) {
        ResourceId stateResource = !e->placement.enabled || disabledButton
            ? s->disabledResource
            : pressed ? s->pressedResource
            : hovered ? s->hoverResource
            : focused ? s->focusedResource : ResourceId{};
        bg.hsv = !e->placement.enabled || disabledButton ? s->disabledHSV
            : pressed ? s->pressedHSV
            : hovered ? s->hoverHSV
            : focused ? s->focusedHSV : std::optional<HSVFilter>{};
        if (!bg.hsv && stateResource.valid()) {
          if (bg.type == CommandType::DrawSprite) bg.resource = stateResource;
          else bg.nineSlice.resource = stateResource;
        }
      }
      if (disabledButton) {
        if (!s || (s->backgroundType != BackgroundType::Texture &&
                   s->backgroundType != BackgroundType::NineSlice)) {
          if (!s || !s->noBackground)
            bg.color = grayscale(s ? s->normal : bg.color);
          bg.grayscale = true;
        }
      }
      commands_.push_back(std::move(bg));
      if (ref.type == ComponentType::Checkbox) {
        auto *checkbox = checkboxes_.tryGet({ref.index, ref.generation});
        if (checkbox && checkbox->checked) {
          Command mark;
          mark.rect = {r.x + r.w * .25f, r.y + r.h * .25f,
                       r.w * .5f, r.h * .5f};
          if (s && (s->backgroundType == BackgroundType::Texture ||
                    s->backgroundType == BackgroundType::NineSlice)) {
            if (s->checkboxMarkResource.valid()) {
              mark.type = CommandType::DrawSprite;
              mark.resource = s->checkboxMarkResource;
              commands_.push_back(mark);
            }
          } else {
            mark.type = CommandType::DrawRect;
            mark.color = s ? s->checkboxMarkColor : Color::white();
            if (disabledButton) mark.color = grayscale(mark.color);
            commands_.push_back(mark);
          }
        }
        continue;
      }
      if (buttonIcon.valid()) {
        const auto *resource = resources_.tryGet(buttonIcon);
        if (resource) {
          const Rect source = resourceSource(*resource);
          const float availableW = std::max(0.f, r.w - 8.f);
          const float availableH = std::max(0.f, r.h - 8.f);
          const float sourceW = source.w > 0 && source.h > 0 ? source.w : 1.f;
          const float sourceH = source.w > 0 && source.h > 0 ? source.h : 1.f;
          const float scale = std::min(availableW / sourceW, availableH / sourceH);
          const float iconW = sourceW * scale, iconH = sourceH * scale;
          if (iconW > 0 && iconH > 0) {
            Command icon;
            icon.type = CommandType::DrawSprite;
            icon.resource = buttonIcon;
            icon.rect = {r.x + (r.w - iconW) * .5f,
                         r.y + (r.h - iconH) * .5f, iconW, iconH};
            icon.grayscale = disabledButton;
            if (s && s->iconColors) {
              icon.grayscale = false;
              icon.tint = disabledButton || !e->placement.enabled
                  ? s->iconColors->disabled
                  : pressed ? s->iconColors->pressed
                  : hovered ? s->iconColors->hover
                  : focused ? s->iconColors->focused : s->iconColors->normal;
            }
            commands_.push_back(std::move(icon));
          }
        }
        continue;
      }
      const float indicatorSpace =
          std::min(std::max(0.f, r.w - 8.f), std::max(0.f, r.h - 8.f));
      const bool solidCombo = ref.type == ComponentType::Combo &&
                              (!s || s->backgroundType == BackgroundType::SolidColor);
      const bool spriteCombo = ref.type == ComponentType::Combo && s &&
                               (s->backgroundType == BackgroundType::Texture ||
                                s->backgroundType == BackgroundType::NineSlice) &&
                               s->comboIndicatorResource.valid();
      float indicatorWidth = std::min(12.f, indicatorSpace);
      float indicatorHeight = indicatorWidth;
      if (spriteCombo) {
        if (const auto *resource = resources_.tryGet(s->comboIndicatorResource)) {
          const Rect source = resourceSource(*resource);
          if (source.w > 0 && source.h > 0) {
            // Sprite frames can include transparent padding. Fit the complete
            // frame to the control instead of shrinking it to a 12-pixel icon.
            const float scale = indicatorSpace / std::max(source.w, source.h);
            indicatorWidth = source.w * scale;
            indicatorHeight = source.h * scale;
          }
        }
      }
      const bool hasIndicator = indicatorSpace >= 4 && (solidCombo || spriteCombo);
      Rect indicator{r.x + r.w - indicatorWidth - 4.f,
                     r.y + (r.h - indicatorHeight) * .5f,
                     indicatorWidth, indicatorHeight};
      if (!value.empty() || ref.type == ComponentType::Input ||
          ref.type == ComponentType::Textbox) {
        Command t;
        t.type = rasterizedText == INVALID_TEXT ? CommandType::DrawText
                                                : CommandType::DrawRasterText;
        t.textTexture = rasterizedText;
        t.centered = ref.type == ComponentType::Button;
        float textInsetY = std::max(0.f, (r.h - 20) * .5f);
        t.rect = ref.type == ComponentType::Textbox
                     ? Rect{r.x + 5, r.y + 5, std::max(0.f, r.w - 10.f),
                            std::max(0.f, r.h - 10.f)}
                     : t.centered
                         ? r
                         : Rect{r.x + 5, r.y + textInsetY,
                                std::max(0.f, hasIndicator
                                                  ? indicator.x - r.x - 8.f
                                                  : r.w - 10.f),
                                r.h - textInsetY};
        t.color = s ? s->text : Color::white();
        if (disabledButton)
          t.color = grayscale(t.color);
        t.grayscale = disabledButton && rasterizedText != INVALID_TEXT;
        if (ref.type == ComponentType::Input ||
            ref.type == ComponentType::Textbox) {
          auto *p = editable(ref);
          t.multiline = ref.type == ComponentType::Textbox;
          if (t.multiline)
            t.textbox = {ref.index, ref.generation};
          else
            t.input = {ref.index, ref.generation};
          t.autoFit = p->autoFit && !t.multiline;
          t.fontAtlas = t.multiline ? INVALID_FONT_ATLAS : p->fontAtlas;
          if (t.autoFit) {
            const float padding = std::min(r.w, r.h) * .1f;
            t.rect = {r.x + padding, r.y + padding,
                      r.w - 2 * padding, r.h - 2 * padding};
          }
          t.editable = focused;
          t.cursor = p->cursor;
          t.anchor = p->anchor;
          t.placeholder = p->text.empty() && p->composition.empty();
          if (t.placeholder) {
            t.text = p->placeholder;
            t.color = Color(.8f, .8f, .8f, 1.f);
          } else {
            t.text = p->text;
            if (!p->composition.empty())
              t.text.insert(std::min(p->cursor, t.text.size()), p->composition);
          }
        } else
          t.text = std::move(value);
        commands_.push_back(std::move(t));
      }
      if (hasIndicator && spriteCombo) {
        Command icon;
        icon.type = CommandType::DrawSprite;
        icon.rect = indicator;
        icon.resource = s->comboIndicatorResource;
        commands_.push_back(std::move(icon));
      } else if (hasIndicator) {
        const float left = indicator.x + indicator.w * .2f;
        const float middle = indicator.x + indicator.w * .5f;
        const float right = indicator.x + indicator.w * .8f;
        const float top = indicator.y + indicator.h * .35f;
        const float bottom = indicator.y + indicator.h * .65f;
        for (float start : {left, right}) {
          Command line;
          line.type = CommandType::DrawLine;
          line.rect = {start, top, middle - start, bottom - top};
          line.color = s ? s->comboIndicatorColor : Color::white();
          commands_.push_back(std::move(line));
        }
      }
    }
    pop(commands_);
  };
  emitChildren(Layer::Inner);
  if (c->scrollable && c->scrollMaxY > c->scrollMinY && content.w > 4 &&
      content.h > 4) {
    const float range = c->scrollMaxY - c->scrollMinY;
    const float trackWidth = std::min(5.f, content.w - 4);
    Rect track{content.x + content.w - trackWidth - 2, content.y + 2,
               trackWidth, content.h - 4};
    const float minThumb = std::min(16.f, track.h);
    const float visibleFraction = content.h / (content.h + range);
    const float thumbHeight =
        std::min(track.h, std::max(minThumb, track.h * visibleFraction));
    const float progress = (c->scrollY - c->scrollMinY) / range;
    Rect thumb{track.x, track.y + (track.h - thumbHeight) * progress, track.w,
               thumbHeight};
    push(commands_, intersect(inherited, content));
    commands_.push_back(
        backgroundCommand(styles_.tryGet(c->scrollbarTrackStyle), track,
                          Color(.08f, .09f, .12f, 1)));
    commands_.push_back(
        backgroundCommand(styles_.tryGet(c->scrollbarThumbStyle), thumb,
                          Color(.55f, .60f, .68f, 1)));
    pop(commands_);
  }
  emitChildren(Layer::Outer);
}
void UIContext::buildRenderCommands() {
  update();
  if (commandsBuilt_ && !(dirty_ & Visual))
    return;
  commands_.clear();
  auto *v = views_.tryGet(active_);
  if (v && v->enabled)
    emitContainer(v->rootContainer, viewport(viewportW_, viewportH_), 0);
  if (v && v->enabled)
    emitComboPopup();
  if (v && v->enabled)
    emitContextMenu();
  if (auto *hint = currentHint(); hint && hintOpacity_ > 0) {
    Command command;
    command.type = CommandType::DrawHint;
    command.rect = {lastMouseX_, lastMouseY_, 0, 0};
    command.text = hint->text;
    command.textTexture = hint->texture;
    command.color = Color(1, 1, 1, hintOpacity_);
    commands_.push_back(std::move(command));
  }
  dirty_ &= ~Visual;
  commandsBuilt_ = true;
}
namespace {
struct ResourceFrame {
  TextureId texture;
  Rect source;
};
// Filtered draws use the renderer's current sampler. Restore it afterward so
// image-specific sampling does not affect text or the host application.
class ScopedSamplerMode {
public:
  ScopedSamplerMode(Renderer &renderer, SamplerMode mode)
      : renderer_(renderer), previous_(renderer.getSamplerMode()) {
    renderer_.changeSamplerMode(mode);
  }
  ~ScopedSamplerMode() { renderer_.changeSamplerMode(previous_); }
  ScopedSamplerMode(const ScopedSamplerMode &) = delete;
  ScopedSamplerMode &operator=(const ScopedSamplerMode &) = delete;

private:
  Renderer &renderer_;
  SamplerMode previous_;
};
void drawArtwork(Renderer &renderer, Target &target, const Texture &texture,
                 Rect source, Rect destination, bool grayscale,
                 const std::optional<HSVFilter> &hsv, SamplerMode samplerMode) {
  if (hsv) {
    ScopedSamplerMode sampler(renderer, samplerMode);
    renderer.drawHSV(target, texture, source, destination, hsv->hueShift,
                      hsv->saturation, hsv->brightness);
  } else if (grayscale) {
    ScopedSamplerMode sampler(renderer, samplerMode);
    renderer.drawGrayscale(target, texture, source, destination);
  } else {
    renderer.drawTexture(target, texture, source, destination,
                         samplerMode);
  }
}
std::optional<ResourceFrame> resourceFrame(Renderer &renderer,
                                           const Resource &resource) {
  if (resource.sprite != INVALID_SPRITE_ID) {
    try {
      const Sprite &sprite = renderer.sprites().access(resource.sprite);
      const SpriteFrame *frame = resource.spriteState.currentFrame();
      if (resource.spriteState.spriteId() == sprite.id() && frame)
        return ResourceFrame{sprite.textureId(), frame->source};
    } catch (...) {
    }
    return std::nullopt;
  }
  if (resource.texture == INVALID_TEXTURE_ID)
    return std::nullopt;
  return ResourceFrame{resource.texture, resource.source};
}
void drawNine(Renderer &renderer, Target &target, TextureManager &textures,
              const Resource &resource, Rect dst, NineSlice n, bool grayscale,
              const std::optional<HSVFilter> &hsv, SamplerMode samplerMode) {
  auto frame = resourceFrame(renderer, resource);
  if (!frame)
    return;
  Texture *tex = nullptr;
  try {
    tex = &textures.access(frame->texture);
  } catch (...) {
    return;
  }
  Rect src = frame->source;
  if (src.w <= 0 || src.h <= 0)
    src = {0, 0, float(tex->getWidth()), float(tex->getHeight())};
  float sl = std::clamp(n.left, 0.f, src.w),
        sr = std::clamp(n.right, 0.f, src.w - sl),
        st = std::clamp(n.top, 0.f, src.h),
        sb = std::clamp(n.bottom, 0.f, src.h - st);
  float dl = n.destLeft > 0 ? n.destLeft : sl,
        dr = n.destRight > 0 ? n.destRight : sr,
        dt = n.destTop > 0 ? n.destTop : st,
        db = n.destBottom > 0 ? n.destBottom : sb;
  float xs = dl + dr, ys = dt + db;
  if (xs > dst.w && xs > 0) {
    float k = dst.w / xs;
    dl *= k;
    dr *= k;
  }
  if (ys > dst.h && ys > 0) {
    float k = dst.h / ys;
    dt *= k;
    db *= k;
  }
  float sx[4] = {src.x, src.x + sl, src.x + src.w - sr, src.x + src.w};
  float sy[4] = {src.y, src.y + st, src.y + src.h - sb, src.y + src.h};
  float dx[4] = {dst.x, dst.x + dl, dst.x + dst.w - dr, dst.x + dst.w};
  float dy[4] = {dst.y, dst.y + dt, dst.y + dst.h - db, dst.y + dst.h};
  for (int y = 0; y < 3; ++y) {
    for (int x = 0; x < 3; ++x) {
      if (sx[x + 1] <= sx[x] || sy[y + 1] <= sy[y] || dx[x + 1] <= dx[x] ||
          dy[y + 1] <= dy[y])
        continue;
      Rect source{sx[x], sy[y], sx[x + 1] - sx[x], sy[y + 1] - sy[y]};
      Rect destination{dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y]};
      drawArtwork(renderer, target, *tex, source, destination, grayscale, hsv,
                   samplerMode);
    }
  }
}
} // namespace
void UIContext::submitRenderCommands(Renderer &renderer, Frame &frame,
                                     Target &target, TextureManager &textures) {
  float scaleX = viewportW_ > 0 ? float(target.width()) / viewportW_ : 1,
        scaleY = viewportH_ > 0 ? float(target.height()) / viewportH_ : 1;
  auto scale = [&](Rect r) {
    return Rect{r.x * scaleX, r.y * scaleY, r.w * scaleX, r.h * scaleY};
  };
  std::erase_if(textHitCaches_, [&](const TextHitCache &cache) {
    return !elements_.contains(cache.element);
  });
  auto cacheTextHits = [&](Input &input, const Command &command,
                           float lineHeight, float glyphScale = 1,
                           float offsetY = 0) {
    auto *element = elements_.tryGet(input.placement);
    if (!element)
      return;
    auto it = std::find_if(textHitCaches_.begin(), textHitCaches_.end(),
                           [&](const TextHitCache &cache) {
                             return cache.element == input.placement;
                           });
    if (it == textHitCaches_.end()) {
      textHitCaches_.emplace_back();
      it = std::prev(textHitCaches_.end());
      it->element = input.placement;
    }
    if (it->stops.empty() || it->text != input.text || it->font != input.font ||
        it->fontAtlas != command.fontAtlas) {
      it->text = input.text;
      it->font = input.font;
      it->fontAtlas = command.fontAtlas;
      it->stops.clear();
      it->stops.push_back({0, 0, 0});
      size_t row = 0, lineStart = 0;
      for (size_t at = 0; at < it->text.size();) {
        size_t next = at + 1;
        while (next < it->text.size() &&
               (static_cast<unsigned char>(it->text[next]) & 0xc0) == 0x80)
          ++next;
        if (it->text[at] == '\n') {
          ++row;
          lineStart = next;
          it->stops.push_back({next, row, 0});
        } else {
          const auto prefix = std::string_view(it->text).substr(lineStart, next - lineStart);
          const float x = command.fontAtlas == INVALID_FONT_ATLAS
              ? renderer.measureTextGlyphs(prefix).w
              : renderer.measureTextGlyphsFromAtlas(command.fontAtlas, prefix).w;
          it->stops.push_back({next, row, x});
        }
        at = next;
      }
    }
    it->elementRect = element->rect;
    it->textRect = command.rect;
    it->textRect.y += offsetY / scaleY;
    it->glyphScale = glyphScale;
    it->autoFit = input.autoFit;
    it->scaleX = scaleX;
    it->scaleY = scaleY;
    it->scrollX = input.scrollX;
    it->scrollY = input.scrollY;
    it->lineHeight = std::max(1.f, lineHeight);
  };
  clipStack_.clear();
  Rect current = viewport(viewportW_, viewportH_);
  for (const auto &c : commands_) {
    if (c.type == CommandType::PushClip) {
      clipStack_.push_back(current);
      current = intersect(current, c.rect);
      // Empty clips skip drawing; Target::scissor requires a positive area.
      if (current.w > 0 && current.h > 0)
        target.scissor(scale(current));
      continue;
    }
    if (c.type == CommandType::PopClip) {
      if (!clipStack_.empty()) {
        current = clipStack_.back();
        clipStack_.pop_back();
      }
      if (current.w > 0 && current.h > 0)
        target.scissor(scale(current));
      continue;
    }
    if (current.w <= 0 || current.h <= 0)
      continue;
    if (c.type == CommandType::DrawHint) {
      if (c.textTexture == INVALID_TEXT) continue;
      try {
        auto &texture = renderer.texts().accessText(c.textTexture);
        const float textWidth = float(texture.getWidth());
        const float textHeight = float(texture.getHeight());
        const float paddingX = 8.f * scaleX, paddingY = 5.f * scaleY;
        const float w = std::min(float(target.width()), textWidth + 2 * paddingX);
        const float h = std::min(float(target.height()), textHeight + 2 * paddingY);
        float x = c.rect.x * scaleX + 14.f * scaleX;
        float y = c.rect.y * scaleY + 18.f * scaleY;
        if (x + w > target.width()) x = c.rect.x * scaleX - w - 8.f * scaleX;
        if (y + h > target.height()) y = c.rect.y * scaleY - h - 8.f * scaleY;
        x = std::clamp(x, 0.f, std::max(0.f, float(target.width()) - w));
        y = std::clamp(y, 0.f, std::max(0.f, float(target.height()) - h));
        if (w <= 0 || h <= 0) continue;
        target.scissor(Rect{x, y, w, h});
        renderer.drawRect(target, {x, y, w, h},
                          Color(.08f, .09f, .12f, .7f * c.color.alpha()));
        renderer.drawText(target, texture, {0, 0, textWidth, textHeight},
                          {x + paddingX, y + paddingY, textWidth, textHeight},
                          c.color);
        target.scissor(scale(current));
      } catch (...) {
      }
      continue;
    }
    if (c.type == CommandType::DrawRect) {
      renderer.drawRect(target, scale(c.rect), c.color);
      continue;
    }
    if (c.type == CommandType::DrawLine) {
      const Rect line = scale(c.rect);
      const float thickness = std::max(1.f, std::min(scaleX, scaleY));
      const int steps = std::max(1, int(std::ceil(
          std::max(std::abs(line.w), std::abs(line.h)) / thickness)));
      for (int step = 0; step <= steps; ++step) {
        const float fraction = float(step) / float(steps);
        renderer.drawRect(target,
                          {std::round(line.x + line.w * fraction),
                           std::round(line.y + line.h * fraction), thickness,
                           thickness},
                          c.color);
      }
      continue;
    }
    if (c.type == CommandType::DrawRasterText) {
      Rect textClip = intersect(current, c.rect);
      if (textClip.w <= 0 || textClip.h <= 0)
        continue;
      try {
        auto &texture = renderer.texts().accessText(c.textTexture);
        Rect source{0, 0, float(texture.getWidth()),
                    float(texture.getHeight())};
        Rect destination{c.rect.x * scaleX, c.rect.y * scaleY, source.w,
                         source.h};
        if (c.centered) {
          destination.x = std::lround(c.rect.x * scaleX +
                                      (c.rect.w * scaleX - source.w) * .5f);
          destination.y = std::lround(c.rect.y * scaleY +
                                      (c.rect.h * scaleY - source.h) * .5f);
        }
        target.scissor(scale(textClip));
        if (c.grayscale)
          renderer.drawGrayscale(target, texture, source, destination);
        else
          renderer.drawText(target, texture, source, destination);
        target.scissor(scale(current));
      } catch (...) {
      }
      continue;
    }
    if (c.type == CommandType::DrawText) {
      Rect textClip = intersect(current, c.rect);
      if (textClip.w <= 0 || textClip.h <= 0)
        continue;
      if (c.fontAtlas != INVALID_FONT_ATLAS && !c.input.valid()) {
        renderer.drawTextGlyphsFromAtlas(frame, target, c.fontAtlas, c.text,
                                         float(std::lround(c.rect.x * scaleX)),
                                         float(std::lround(c.rect.y * scaleY)),
                                         scale(textClip), c.color);
        target.scissor(scale(current));
        continue;
      }
      if (c.multiline) {
        auto *box = textboxes_.tryGet(c.textbox);
        if (!box)
          continue;
        const std::string_view shown = c.placeholder ? std::string_view{} : c.text;
        const size_t cursor = std::min(c.cursor, shown.size());
        const size_t row = std::count(shown.begin(), shown.begin() + cursor, '\n');
        const size_t previousNewline =
            cursor ? shown.rfind('\n', cursor - 1) : std::string_view::npos;
        const size_t lineStart = previousNewline == std::string_view::npos
                                     ? 0 : previousNewline + 1;
        const float lineHeight =
            std::max(1.f, renderer.measureTextGlyphs("M").h);
        const float caretX = renderer.measureTextGlyphs(
            shown.substr(lineStart, cursor - lineStart)).w;
        const float caretY = float(row) * lineHeight;
        const float availableW = c.rect.w * scaleX;
        const float availableH = c.rect.h * scaleY;
        const float maxScrollX = std::max(
            0.f, renderer.measureTextGlyphs(shown).w - availableW + 1.f);
        const float maxScrollY = std::max(
            0.f, float(std::count(shown.begin(), shown.end(), '\n') + 1) *
                         lineHeight - availableH);
        float scrollX = std::clamp(box->scrollX, 0.f, maxScrollX);
        float scrollY = std::clamp(box->scrollY, 0.f, maxScrollY);
        if (caretX < scrollX)
          scrollX = caretX;
        else if (caretX - scrollX > availableW - 1.f)
          scrollX = caretX - std::max(0.f, availableW - 1.f);
        if (caretY < scrollY)
          scrollY = caretY;
        else if (caretY + lineHeight > scrollY + availableH)
          scrollY = caretY + lineHeight - availableH;
        box->scrollX = scrollX = std::clamp(scrollX, 0.f, maxScrollX);
        box->scrollY = scrollY = std::clamp(scrollY, 0.f, maxScrollY);
        cacheTextHits(*box, c, lineHeight);
        const float baseX = c.rect.x * scaleX - scrollX;
        const float baseY = c.rect.y * scaleY - scrollY;
        if (c.editable && !c.placeholder && c.cursor != c.anchor) {
          const size_t first = std::min(c.cursor, c.anchor);
          const size_t last = std::max(c.cursor, c.anchor);
          size_t start = 0, line = 0;
          target.scissor(scale(textClip));
          while (start <= shown.size()) {
            const size_t end = shown.find('\n', start);
            const size_t limit = end == std::string_view::npos ? shown.size() : end;
            const size_t a = std::max(first, start);
            const size_t b = std::min(last, limit);
            const bool newlineSelected =
                end != std::string_view::npos && first <= limit && last > limit;
            if (a < b || newlineSelected) {
              const float x0 = renderer.measureTextGlyphs(
                  shown.substr(start, a - start)).w;
              const float x1 = renderer.measureTextGlyphs(
                  shown.substr(start, b - start)).w;
              renderer.drawRect(target,
                                {baseX + x0, baseY + float(line) * lineHeight,
                                 std::max(0.f, x1 - x0) +
                                     (newlineSelected ? std::max(2.f, lineHeight * .3f)
                                                      : 0.f),
                                 lineHeight},
                                Color(.22f, .44f, .68f, .8f));
            }
            if (end == std::string_view::npos)
              break;
            start = end + 1;
            ++line;
          }
          target.scissor(scale(current));
        }
        renderer.drawTextGlyphs(frame, target, c.text,
                                int(std::lround(baseX)), int(std::lround(baseY)),
                                scale(textClip), c.color);
        if (c.editable) {
          target.scissor(scale(textClip));
          renderer.drawRect(target,
                            {baseX + caretX, baseY + caretY, 1, lineHeight},
                            Color::white());
          target.scissor(scale(current));
        }
        continue;
      }
      const auto measure = [&](std::string_view text) {
        return c.fontAtlas == INVALID_FONT_ATLAS
            ? renderer.measureTextGlyphs(text)
            : renderer.measureTextGlyphsFromAtlas(c.fontAtlas, text);
      };
      const Size textSize = measure(c.text);
      const float lineHeight = std::max(1.f, measure("M").h);
      Rect textBounds = scale(c.rect);
      float glyphScale = 1, offsetY = 0;
      if (c.autoFit) {
        // Leave room for the caret, even when the complete value fills the field.
        const float caretWidth = std::min(1.f, textBounds.w * .1f);
        glyphScale = std::min((textBounds.w - caretWidth) / std::max(1.f, textSize.w),
                              textBounds.h / std::max(lineHeight, textSize.h));
        if (!std::isfinite(glyphScale) || glyphScale <= 0)
          continue;
        offsetY = (textBounds.h - lineHeight * glyphScale) * .5f;
        textBounds.y += offsetY;
      }
      const auto prefixWidth = [&](size_t bytes) {
        return measure(std::string_view(c.text).substr(
                0, std::min(bytes, c.text.size()))).w * glyphScale;
      };
      float scrollX = 0;
      if (auto *input = inputs_.tryGet(c.input)) {
        if (c.autoFit) {
          input->scrollX = 0;
        } else {
          const float available = c.rect.w * scaleX;
          const float caret = c.placeholder ? 0 : prefixWidth(c.cursor);
          const float maxScroll = std::max(0.f, textSize.w - available + 1);
          scrollX = std::clamp(input->scrollX, 0.f, maxScroll);
          if (caret < scrollX)
            scrollX = caret;
          else if (caret - scrollX > available - 1)
            scrollX = caret - std::max(0.f, available - 1);
          input->scrollX = scrollX = std::clamp(scrollX, 0.f, maxScroll);
        }
        cacheTextHits(*input, c, lineHeight, glyphScale, offsetY);
      }
      const float selectionY = c.autoFit ? textBounds.y : textBounds.y + 3;
      const float selectionHeight = c.autoFit ? lineHeight * glyphScale
                                              : std::max(0.f, c.rect.h * scaleY - 6);
      if (c.editable && !c.placeholder && c.cursor != c.anchor) {
        float x0 = c.rect.x * scaleX +
                   prefixWidth(std::min(c.cursor, c.anchor)) - scrollX;
        float x1 = c.rect.x * scaleX +
                   prefixWidth(std::max(c.cursor, c.anchor)) - scrollX;
        target.scissor(scale(textClip));
        renderer.drawRect(target,
                          {x0, selectionY, std::max(0.f, x1 - x0), selectionHeight},
                          Color(.22f, .44f, .68f, .8f));
        target.scissor(scale(current));
      }
      if (c.autoFit) {
        ScopedSamplerMode sampler(renderer, SamplerMode::Linear);
        target.scissor(scale(textClip));
        const Rect destination{textBounds.x, textBounds.y,
                               textSize.w * glyphScale, textSize.h * glyphScale};
        if (c.fontAtlas == INVALID_FONT_ATLAS)
          renderer.drawTextGlyphs(frame, target, c.text, destination, c.color);
        else
          renderer.drawTextGlyphsFromAtlas(frame, target, c.fontAtlas, c.text,
                                           destination, c.color);
        target.scissor(scale(current));
      } else {
        int textX = int(std::lround(textBounds.x - scrollX)),
            textY = int(textBounds.y);
        if (c.centered) {
          textX = int(std::lround(textBounds.x + (textBounds.w - textSize.w) * .5f));
          textY = int(std::lround(textBounds.y + (textBounds.h - textSize.h) * .5f));
        }
        if (c.fontAtlas == INVALID_FONT_ATLAS)
          renderer.drawTextGlyphs(frame, target, c.text, textX, textY,
                                  scale(textClip), c.color);
        else
          renderer.drawTextGlyphsFromAtlas(frame, target, c.fontAtlas, c.text,
                                           float(textX), float(textY), scale(textClip), c.color);
      }
      if (c.editable) {
        float x = c.rect.x * scaleX +
                  (c.placeholder ? 0 : prefixWidth(c.cursor)) - scrollX;
        target.scissor(scale(textClip));
        renderer.drawRect(target,
                          {x, selectionY, std::min(1.f, textBounds.w), selectionHeight},
                          Color::white());
        target.scissor(scale(current));
      }
      continue;
    }
    ResourceId rid = c.type == CommandType::DrawNineSlice ? c.nineSlice.resource
                                                          : c.resource;
    auto *res = resources_.tryGet(rid);
    if (!res)
      continue;
    if (c.type == CommandType::DrawNineSlice) {
      NineSlice n = c.nineSlice;
      n.destLeft *= scaleX;
      n.destRight *= scaleX;
      n.destTop *= scaleY;
      n.destBottom *= scaleY;
      drawNine(renderer, target, textures, *res, scale(c.rect), n, c.grayscale,
                c.hsv, c.sampler);
      continue;
    }
    auto frame = resourceFrame(renderer, *res);
    if (!frame)
      continue;
    try {
      auto &tex = textures.access(frame->texture);
      Rect src = frame->source;
      if (src.w <= 0 || src.h <= 0)
        src = {0, 0, float(tex.getWidth()), float(tex.getHeight())};
      if (c.tint && !c.grayscale && !c.hsv) {
        ScopedSamplerMode sampler(renderer, c.sampler);
        renderer.drawText(target, tex, src, scale(c.rect), *c.tint);
      } else {
        drawArtwork(renderer, target, tex, src, scale(c.rect), c.grayscale, c.hsv,
                     c.sampler);
      }
    } catch (...) {
    }
  }
#ifdef SHOW_DEBUG_OUTLINES
  if (auto *view = views_.tryGet(active_); view && view->enabled) {
    auto drawOutlines = [&](auto &&self, ContainerId id, Rect inherited,
                            int depth) -> void {
      if (depth > 128)
        return;
      auto *container = containers_.tryGet(id);
      if (!container)
        return;
      Rect clip = intersect(inherited, container->outer);
      if (clip.w <= 0 || clip.h <= 0)
        return;

      target.scissor(scale(clip));
      renderer.drawRectOutline(target, scale(container->content),
                               Color(1, 0, 0, 1));
      if (container->m_draggable)
        renderer.drawRectOutline(target, scale(dragHandle(*container)),
                                 Color(0, 1, 0, 1));

      for (Layer layer : {Layer::Inner, Layer::Outer}) {
        Rect childClip = layer == Layer::Inner
                             ? intersect(inherited, container->content)
                             : inherited;
        uint16_t count = layer == Layer::Inner ? container->innerCount
                                               : container->outerCount;
        for (size_t i = 0; i < count; ++i) {
          ElementId elementId = layer == Layer::Inner
                                    ? container->innerElements[i]
                                    : container->outerElements[i];
          auto *element = elements_.tryGet(elementId);
          if (!element || !element->placement.visible ||
              element->component.type != ComponentType::Container)
            continue;
          self(self, {element->component.index, element->component.generation},
               childClip, depth + 1);
        }
      }
    };
    drawOutlines(drawOutlines, view->rootContainer,
                 viewport(viewportW_, viewportH_), 0);
  }
#endif
  target.disableScissor();
}
ElementId UIContext::hitContainer(ContainerId id, float x, float y,
                                  Rect inherited, int depth) const {
  if (depth > 128 || !inside(inherited, x, y))
    return {};
  auto *c = containers_.tryGet(id);
  if (!c)
    return {};
  auto check = [&](Layer layer) -> ElementId {
    Rect clip =
        layer == Layer::Inner ? intersect(inherited, c->content) : inherited;
    if (!inside(clip, x, y))
      return {};
    uint16_t n = layer == Layer::Inner ? c->innerCount : c->outerCount;
    for (size_t i = n; i > 0; --i) {
      ElementId eid = layer == Layer::Inner ? c->innerElements[i - 1]
                                            : c->outerElements[i - 1];
      auto *e = elements_.tryGet(eid);
      if (!e || !e->placement.visible || !e->placement.enabled)
        continue;
      if (e->component.type == ComponentType::Container) {
        ContainerId child{e->component.index, e->component.generation};
        ElementId hit = hitContainer(child, x, y, clip, depth + 1);
        if (hit.valid())
          return hit;
        auto *nested = containers_.tryGet(child);
        if (nested && nested->hitBackground && inside(e->rect, x, y))
          return eid;
      } else if (e->component.type != ComponentType::Label &&
                 e->component.type != ComponentType::Image &&
                 inside(e->rect, x, y))
        return eid;
    }
    return {};
  };
  if (auto e = check(Layer::Outer); e.valid())
    return e;
  if (auto e = check(Layer::Inner); e.valid())
    return e;
  return {};
}
ElementId UIContext::hintHitContainer(ContainerId id, float x, float y,
                                      Rect inherited, int depth) const {
  if (depth > 128 || !inside(inherited, x, y)) return {};
  auto *container = containers_.tryGet(id);
  if (!container) return {};
  auto check = [&](Layer layer) -> ElementId {
    Rect clip = layer == Layer::Inner ? intersect(inherited, container->content)
                                     : inherited;
    if (!inside(clip, x, y)) return {};
    const auto count = layer == Layer::Inner ? container->innerCount : container->outerCount;
    for (size_t i = count; i > 0; --i) {
      ElementId id = layer == Layer::Inner ? container->innerElements[i - 1]
                                           : container->outerElements[i - 1];
      auto *element = elements_.tryGet(id);
      if (!element || !element->placement.visible || !element->placement.enabled)
        continue;
      if (element->component.type == ComponentType::Container) {
        ContainerId child{element->component.index, element->component.generation};
        auto hit = hintHitContainer(child, x, y, clip, depth + 1);
        if (hit.valid()) return hit;
        auto *nested = containers_.tryGet(child);
        bool hasHint = std::any_of(hints_.begin(), hints_.end(), [&](const Hint &hint) {
          return hint.component == element->component;
        });
        if (nested && (nested->hitBackground || hasHint) && inside(element->rect, x, y))
          return id;
      } else if (inside(element->rect, x, y)) {
        return id;
      }
    }
    return {};
  };
  if (auto hit = check(Layer::Outer); hit.valid()) return hit;
  return check(Layer::Inner);
}
UIContext::Hint *UIContext::currentHint() {
  if (contextMenuOpen() || !mouseInside_ || captured_.valid() || resizing_.valid() || dragging_.valid() ||
      comboOptionAt(lastMouseX_, lastMouseY_)) return nullptr;
  auto *view = views_.tryGet(active_);
  if (!view || !view->enabled) return nullptr;
  auto id = hintHitContainer(view->rootContainer, lastMouseX_, lastMouseY_,
                             viewport(viewportW_, viewportH_), 0);
  auto *element = elements_.tryGet(id);
  ComponentRef component = element ? element->component
      : componentRef(ComponentType::Container, view->rootContainer);
  if (!element && !inside(viewport(viewportW_, viewportH_), lastMouseX_, lastMouseY_))
    return nullptr;
  auto it = std::find_if(hints_.begin(), hints_.end(), [&](const Hint &hint) {
    return hint.component == component;
  });
  return it == hints_.end() ? nullptr : &*it;
}
void UIContext::resetHint() {
  hintTarget_ = {};
  hintElapsed_ = hintOpacity_ = 0;
  dirty_ |= Visual;
}
void UIContext::updateHint(float deltaSeconds) {
  const auto *hint = currentHint();
  const auto target = hint ? hint->component : ComponentRef{};
  if (target != hintTarget_) {
    resetHint();
    hintTarget_ = target;
  }
  if (!hint || !std::isfinite(deltaSeconds) || deltaSeconds <= 0)
    return;
  const float duration = HintDelaySeconds + HintFadeSeconds;
  hintElapsed_ = std::min(duration, hintElapsed_ + std::min(duration, deltaSeconds));
  const float opacity = hintElapsed_ >= duration ? 1.f : std::clamp(
      (hintElapsed_ - HintDelaySeconds) / HintFadeSeconds, 0.f, 1.f);
  if (hintOpacity_ != opacity) {
    hintOpacity_ = opacity;
    dirty_ |= Visual;
  }
}
ElementId UIContext::hitTest(float x, float y) {
  update();
  auto *v = views_.tryGet(active_);
  if (!v || !v->enabled)
    return {};
  if (contextMenuOpen())
    return contextLevelAt(x, y) ? attached(contextSource_) : ElementId{};
  if (comboOptionAt(x, y))
    return combos_.tryGet(openCombo_)->placement;
  return hitContainer(v->rootContainer, x, y, viewport(viewportW_, viewportH_),
                      0);
}
UIContext::ResizeGrip UIContext::resizeGripAt(float x, float y) {
  if (!std::isfinite(x) || !std::isfinite(y))
    return {};
  update();
  auto *view = views_.tryGet(active_);
  if (!view || !view->enabled)
    return {};
  auto find = [&](auto &&self, ContainerId id, Rect clip,
                  int depth) -> ResizeGrip {
    if (depth > 128 || !inside(clip, x, y))
      return {};
    auto *c = containers_.tryGet(id);
    if (!c)
      return {};
    for (Layer layer : {Layer::Outer, Layer::Inner}) {
      Rect childClip =
          layer == Layer::Inner ? intersect(clip, c->content) : clip;
      size_t count = layer == Layer::Inner ? c->innerCount : c->outerCount;
      for (size_t i = count; i > 0; --i) {
        auto *e =
            elements_.tryGet(layer == Layer::Inner ? c->innerElements[i - 1]
                                                   : c->outerElements[i - 1]);
        if (!e || !e->placement.visible || !e->placement.enabled ||
            e->component.type != ComponentType::Container)
          continue;
        if (ResizeGrip found =
                self(self, {e->component.index, e->component.generation},
                     childClip, depth + 1);
            found.container.valid())
          return found;
      }
    }
    if (!c->resizable || !c->placement.valid() ||
        !inside(
            {c->outer.x - 6, c->outer.y - 6, c->outer.w + 12, c->outer.h + 12},
            x, y))
      return {};
    uint8_t edges = 0;
    if (std::abs(x - c->outer.x) <= 6)
      edges |= 1;
    else if (std::abs(x - (c->outer.x + c->outer.w)) <= 6)
      edges |= 2;
    if (std::abs(y - c->outer.y) <= 6)
      edges |= 4;
    else if (std::abs(y - (c->outer.y + c->outer.h)) <= 6)
      edges |= 8;
    return edges ? ResizeGrip{id, edges} : ResizeGrip{};
  };
  return find(find, view->rootContainer, viewport(viewportW_, viewportH_), 0);
}
std::optional<SDL_SystemCursor> UIContext::resizeCursorAt(float x, float y) {
  if (contextMenuOpen()) return std::nullopt;
  return cursorForEdges(resizeGripAt(x, y).edges);
}
void UIContext::setFocus(ElementId id, SDL_Window *window) {
  if (focused_ == id)
    return;
  if (auto *combo = combos_.tryGet(openCombo_); combo && combo->placement != id)
    closeCombo();
  if (auto *old = elements_.tryGet(focused_)) {
    events_.push_back(
        {UIEventType::FocusLost, old->component, actionFor(old->component)});
  }
  focused_ = id;
  if (auto *now = elements_.tryGet(id))
    events_.push_back(
        {UIEventType::FocusGained, now->component, actionFor(now->component)});
  if (window) {
    auto *e = elements_.tryGet(id);
    if (e && (e->component.type == ComponentType::Input ||
              e->component.type == ComponentType::Textbox))
      SDL_StartTextInput(window);
    else
      SDL_StopTextInput(window);
  }
  dirty_ |= Visual;
}
void UIContext::setHover(ElementId id) {
  if (hovered_ == id)
    return;
  hovered_ = id;
  dirty_ |= Visual;
}
bool UIContext::wheel(ContainerId id, float dx, float dy) {
  while (id.valid()) {
    auto *c = containers_.tryGet(id);
    if (!c)
      break;
    if (c->scrollable &&
        setScroll(id, c->scrollX - dx * 32, c->scrollY - dy * 32))
      return true;
    if (!c->placement.valid())
      break;
    auto *e = elements_.tryGet(c->placement);
    if (!e)
      break;
    id = e->parent;
  }
  return false;
}
namespace {
size_t previousUtf8(std::string_view s, size_t i) {
  if (i == 0)
    return 0;
  --i;
  while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xc0) == 0x80)
    --i;
  return i;
}
size_t nextUtf8(std::string_view s, size_t i) {
  if (i >= s.size())
    return s.size();
  ++i;
  while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xc0) == 0x80)
    ++i;
  return i;
}
void eraseSelection(Input &in) {
  size_t a = std::min(in.anchor, in.cursor), b = std::max(in.anchor, in.cursor);
  if (a != b) {
    in.text.erase(a, b - a);
    in.cursor = in.anchor = a;
  }
}
bool insertText(Input &in, std::string_view text) {
  const size_t selected = std::max(in.cursor, in.anchor) -
                          std::min(in.cursor, in.anchor);
  if (in.text.size() - selected + text.size() > in.maxBytes)
    return false;
  eraseSelection(in);
  in.text.insert(in.cursor, text);
  in.cursor += text.size();
  in.anchor = in.cursor;
  in.composition.clear();
  return true;
}
std::string normalizeInsertedText(std::string_view text, bool multiline) {
  std::string result;
  result.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r') {
      if (i + 1 < text.size() && text[i + 1] == '\n')
        ++i;
      result.push_back(multiline ? '\n' : ' ');
    } else if (text[i] == '\n') {
      result.push_back(multiline ? '\n' : ' ');
    } else {
      result.push_back(text[i]);
    }
  }
  return result;
}
size_t lineStartAt(std::string_view text, size_t cursor) {
  const size_t newline = cursor ? text.rfind('\n', cursor - 1)
                                : std::string_view::npos;
  return newline == std::string_view::npos ? 0 : newline + 1;
}
size_t lineEndAt(std::string_view text, size_t cursor) {
  const size_t newline = text.find('\n', cursor);
  return newline == std::string_view::npos ? text.size() : newline;
}
size_t moveLine(std::string_view text, size_t cursor, int direction) {
  const size_t start = lineStartAt(text, cursor);
  size_t column = 0;
  for (size_t i = start; i < cursor; i = nextUtf8(text, i))
    ++column;
  size_t destination = start;
  if (direction < 0) {
    if (start == 0)
      return cursor;
    destination = lineStartAt(text, start - 1);
  } else {
    const size_t end = lineEndAt(text, cursor);
    if (end == text.size())
      return cursor;
    destination = end + 1;
  }
  const size_t limit = lineEndAt(text, destination);
  while (column > 0 && destination < limit) {
    destination = nextUtf8(text, destination);
    --column;
  }
  return destination;
}
} // namespace
bool UIContext::processEvent(const SDL_Event &ev, SDL_Window *window) {
  if (window)
    lastWindow_ = window;
  if (contextMenuOpen()) {
    update();
    if (contextMenuOpen() && contextMenuEvent(ev)) return true;
  }
  if (ev.type == SDL_EVENT_WINDOW_MOUSE_LEAVE ||
      ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    mouseInside_ = false;
    resetHint();
    dirty_ |= Visual;
    if (!resizing_.valid()) setResizeCursor(std::nullopt);
    return false;
  }
  if (ev.type == SDL_EVENT_MOUSE_MOTION) {
    lastMouseX_ = ev.motion.x;
    lastMouseY_ = ev.motion.y;
    mouseInside_ = true;
    if (!hints_.empty()) dirty_ |= Visual;
    if (resizing_.valid()) {
      auto *c = containers_.tryGet(resizing_);
      if (c) {
        float dx = ev.motion.x - c->outer.x, dy = ev.motion.y - c->outer.y;
        Rect r = c->outer;
        if (resizeEdges_ & 1) {
          float right = r.x + r.w;
          r.w = bounded(right - ev.motion.x, c->minWidth, c->maxWidth);
          r.x = right - r.w;
        }
        if (resizeEdges_ & 2)
          r.w = bounded(std::max(0.f, dx), c->minWidth, c->maxWidth);
        if (resizeEdges_ & 4) {
          float bottom = r.y + r.h;
          r.h = bounded(bottom - ev.motion.y, c->minHeight, c->maxHeight);
          r.y = bottom - r.h;
        }
        if (resizeEdges_ & 8)
          r.h = bounded(std::max(0.f, dy), c->minHeight, c->maxHeight);
        if (auto *p = elements_.tryGet(c->placement)) {
          Rect parentBase{};
          auto *parent = containers_.tryGet(p->parent);
          if (parent)
            parentBase =
                p->layer == Layer::Inner ? parent->content : parent->outer;
          auto placement = p->placement;
          placement.width = r.w;
          placement.height = r.h;
          if (resizeEdges_ & 3) {
            placement.alignX = Alignment::Start;
            placement.x =
                r.x - parentBase.x +
                (p->layer == Layer::Inner && parent ? parent->scrollX : 0);
          }
          if (resizeEdges_ & 12) {
            placement.alignY = Alignment::Start;
            placement.y =
                r.y - parentBase.y +
                (p->layer == Layer::Inner && parent ? parent->scrollY : 0);
          }
          setPlacement(c->placement, placement);
        }
        return true;
      }
    }
    if (dragging_.valid()) {
      update();
      auto *c = containers_.tryGet(dragging_);
      auto *placed = c ? elements_.tryGet(c->placement) : nullptr;
      if (placed && std::isfinite(ev.motion.x) && std::isfinite(ev.motion.y)) {
        auto *parent = containers_.tryGet(placed->parent);
        if (parent) {
          Rect base =
              placed->layer == Layer::Inner ? parent->content : parent->outer;
          float scrollX = placed->layer == Layer::Inner ? parent->scrollX : 0;
          float scrollY = placed->layer == Layer::Inner ? parent->scrollY : 0;
          float targetX = dragStartOuterX_ + ev.motion.x - dragStartMouseX_;
          float targetY = dragStartOuterY_ + ev.motion.y - dragStartMouseY_;
          Placement p = placed->placement;
          if (p.alignX == Alignment::Center)
            p.alignX = Alignment::Start;
          if (p.alignY == Alignment::Center)
            p.alignY = Alignment::Start;
          p.x = p.alignX == Alignment::End
                    ? base.x + base.w - p.width - scrollX - targetX
                    : targetX - base.x + scrollX;
          p.y = p.alignY == Alignment::End
                    ? base.y + base.h - p.height - scrollY - targetY
                    : targetY - base.y + scrollY;
          setPlacement(c->placement, p);
        }
      }
      return true;
    }
    if (auto *captured = elements_.tryGet(captured_);
        captured && (captured->component.type == ComponentType::Input ||
                     captured->component.type == ComponentType::Textbox)) {
      if (auto *input = editable(captured->component)) {
        input->cursor = textCursorAt(captured_, ev.motion.x, ev.motion.y);
        dirty_ |= Visual;
      }
      setHover(hitTest(ev.motion.x, ev.motion.y));
      return true;
    }
    if (openCombo_.valid()) {
      auto option = comboOptionAt(ev.motion.x, ev.motion.y);
      if (option != hoveredOption_) {
        hoveredOption_ = option;
        if (option)
          combos_.tryGet(openCombo_)->highlighted = *option;
        dirty_ |= Visual;
      }
      if (option) {
        setResizeCursor(std::nullopt);
        setHover(combos_.tryGet(openCombo_)->placement);
        return true;
      }
    }
    auto resizeCursor = resizeCursorAt(ev.motion.x, ev.motion.y);
    setResizeCursor(resizeCursor);
    setHover(hitTest(ev.motion.x, ev.motion.y));
    return resizeCursor.has_value() || hovered_.valid() || captured_.valid();
  }
  if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
    update();
    if (openCombo_.valid() && ev.wheel.y != 0 &&
        comboOptionAt(lastMouseX_, lastMouseY_)) {
      auto *combo = combos_.tryGet(openCombo_);
      size_t rows = comboVisibleRows(openCombo_);
      size_t maxFirst = combo->items.size() - rows;
      combo->firstVisible = std::min(combo->firstVisible, maxFirst);
      size_t steps = std::max(size_t(1), size_t(std::abs(ev.wheel.y)));
      if (ev.wheel.y > 0)
        combo->firstVisible =
            steps > combo->firstVisible ? 0 : combo->firstVisible - steps;
      else
        combo->firstVisible = std::min(maxFirst, combo->firstVisible + steps);
      hoveredOption_ = comboOptionAt(lastMouseX_, lastMouseY_);
      if (hoveredOption_)
        combo->highlighted = *hoveredOption_;
      dirty_ |= Visual;
      return true;
    }
    auto *view = views_.tryGet(active_);
    if (!view)
      return false;
    auto deepest = [&](auto &&self, ContainerId id, Rect clip,
                       int depth) -> ContainerId {
      if (depth > 128 || !inside(clip, lastMouseX_, lastMouseY_))
        return {};
      auto *c = containers_.tryGet(id);
      if (!c)
        return {};
      for (Layer layer : {Layer::Outer, Layer::Inner}) {
        Rect childClip =
            layer == Layer::Inner ? intersect(clip, c->content) : clip;
        if (!inside(childClip, lastMouseX_, lastMouseY_))
          continue;
        size_t n = layer == Layer::Inner ? c->innerCount : c->outerCount;
        for (size_t i = n; i > 0; --i) {
          auto *e =
              elements_.tryGet(layer == Layer::Inner ? c->innerElements[i - 1]
                                                     : c->outerElements[i - 1]);
          if (!e || !e->placement.visible || !e->placement.enabled ||
              e->component.type != ComponentType::Container)
            continue;
          if (auto found =
                  self(self, {e->component.index, e->component.generation},
                       childClip, depth + 1);
              found.valid())
            return found;
        }
      }
      return inside(c->outer, lastMouseX_, lastMouseY_) ? id : ContainerId{};
    };
    return wheel(deepest(deepest, view->rootContainer,
                         viewport(viewportW_, viewportH_), 0),
                 ev.wheel.x, ev.wheel.y);
  }
  if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
      ev.button.button == SDL_BUTTON_LEFT) {
    resetHint();
    lastMouseX_ = ev.button.x;
    lastMouseY_ = ev.button.y;
    update();
    if (auto option = comboOptionAt(lastMouseX_, lastMouseY_)) {
      pressedOption_ = option;
      hoveredOption_ = option;
      combos_.tryGet(openCombo_)->highlighted = *option;
      dirty_ |= Visual;
      return true;
    }
    ElementId hit = hitTest(lastMouseX_, lastMouseY_);
    if (auto *combo = combos_.tryGet(openCombo_);
        combo && hit != combo->placement)
      closeCombo();
    setHover(hit);
    auto *view = views_.tryGet(active_);
    ResizeGrip grip = resizeGripAt(lastMouseX_, lastMouseY_);
    if (grip.container.valid()) {
      resizing_ = grip.container;
      resizeEdges_ = grip.edges;
      captured_ = containers_.tryGet(grip.container)->placement;
      setResizeCursor(cursorForEdges(grip.edges));
      return true;
    }
    auto *e = elements_.tryGet(hit);
    // Interactive controls in the title bar keep their normal click behavior.
    bool controlHit = e && e->component.type != ComponentType::Container;
    if (view && !controlHit) {
      auto topContainer = [&](auto &&self, ContainerId id, Rect clip,
                              int depth) -> ContainerId {
        if (depth > 128 || !inside(clip, lastMouseX_, lastMouseY_))
          return {};
        auto *c = containers_.tryGet(id);
        if (!c)
          return {};
        for (Layer layer : {Layer::Outer, Layer::Inner}) {
          Rect childClip =
              layer == Layer::Inner ? intersect(clip, c->content) : clip;
          if (!inside(childClip, lastMouseX_, lastMouseY_))
            continue;
          size_t count = layer == Layer::Inner ? c->innerCount : c->outerCount;
          for (size_t i = count; i > 0; --i) {
            auto *child = elements_.tryGet(layer == Layer::Inner
                                               ? c->innerElements[i - 1]
                                               : c->outerElements[i - 1]);
            if (!child || !child->placement.visible ||
                !child->placement.enabled ||
                child->component.type != ComponentType::Container)
              continue;
            ContainerId nested{child->component.index,
                               child->component.generation};
            if (auto found = self(self, nested, childClip, depth + 1);
                found.valid())
              return found;
          }
        }
        return inside(c->outer, lastMouseX_, lastMouseY_) ? id : ContainerId{};
      };
      ContainerId candidate =
          e ? ContainerId{e->component.index, e->component.generation}
            : topContainer(topContainer, view->rootContainer,
                           viewport(viewportW_, viewportH_), 0);
      while (candidate.valid()) {
        auto *c = containers_.tryGet(candidate);
        if (!c)
          break;
        if (c->m_draggable && c->placement.valid() &&
            inside(intersect(c->clip, dragHandle(*c)), lastMouseX_,
                   lastMouseY_)) {
          setFocus({}, window);
          dragging_ = candidate;
          setResizeCursor(std::nullopt);
          captured_ = c->placement;
          dragStartMouseX_ = lastMouseX_;
          dragStartMouseY_ = lastMouseY_;
          dragStartOuterX_ = c->outer.x;
          dragStartOuterY_ = c->outer.y;
          return true;
        }
        if (!c->placement.valid())
          break;
        auto *parentPlacement = elements_.tryGet(c->placement);
        if (!parentPlacement)
          break;
        candidate = parentPlacement->parent;
      }
    }
    if (e) {
      if (e->component.type == ComponentType::Button) {
        auto *button =
            buttons_.tryGet({e->component.index, e->component.generation});
        if (button && !button->enabled)
          return true;
      }
      if (e->component.type == ComponentType::Checkbox) {
        auto *checkbox = checkboxes_.tryGet({e->component.index, e->component.generation});
        if (checkbox && !checkbox->enabled) return true;
      }
      setFocus(e->component.type == ComponentType::Button ||
                       e->component.type == ComponentType::Checkbox ||
                       e->component.type == ComponentType::Input ||
                       e->component.type == ComponentType::Textbox ||
                       e->component.type == ComponentType::Combo
                   ? hit
                   : ElementId{},
               window);
      captured_ = hit;
      if (auto *input = editable(e->component)) {
        const size_t cursor = textCursorAt(hit, ev.button.x, ev.button.y);
        input->cursor = cursor;
        if (!(SDL_GetModState() & SDL_KMOD_SHIFT))
          input->anchor = cursor;
      }
      dirty_ |= Visual;
      return true;
    }
    setFocus({}, window);
    return false;
  }
  if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP &&
      ev.button.button == SDL_BUTTON_LEFT) {
    if (pressedOption_) {
      auto option = comboOptionAt(ev.button.x, ev.button.y);
      if (option == pressedOption_) {
        auto *combo = combos_.tryGet(openCombo_);
        if (combo && combo->selected != *option) {
          combo->selected = *option;
          events_.push_back({UIEventType::ValueChanged,
                             componentRef(ComponentType::Combo, openCombo_),
                             combo->actionId});
        }
        closeCombo();
      } else {
        pressedOption_.reset();
        dirty_ |= Visual;
      }
      return true;
    }
    if (dragging_.valid()) {
      dragging_ = {};
      captured_ = {};
      setResizeCursor(resizeCursorAt(ev.button.x, ev.button.y));
      return true;
    }
    if (resizing_.valid()) {
      resizing_ = {};
      resizeEdges_ = 0;
      captured_ = {};
      setResizeCursor(resizeCursorAt(ev.button.x, ev.button.y));
      return true;
    }
    ElementId hit = hitTest(ev.button.x, ev.button.y), old = captured_;
    captured_ = {};
    dirty_ |= Visual;
    auto *e = elements_.tryGet(old);
    if (!e)
      return false;
    if (auto *input = editable(e->component)) {
      input->cursor = textCursorAt(old, ev.button.x, ev.button.y);
      return true;
    }
    if (hit == old) {
      auto ref = e->component;
      if (ref.type == ComponentType::Button) {
        auto *b = buttons_.tryGet({ref.index, ref.generation});
        if (b && b->enabled && e->placement.enabled)
          events_.push_back({UIEventType::Click, ref, b->actionId});
      } else if (ref.type == ComponentType::Checkbox) {
        auto *checkbox = checkboxes_.tryGet({ref.index, ref.generation});
        if (checkbox && checkbox->enabled && e->placement.enabled) {
          checkbox->checked = !checkbox->checked;
          events_.push_back({UIEventType::ValueChanged, ref, checkbox->actionId});
        }
      } else if (ref.type == ComponentType::Combo) {
        auto *c = combos_.tryGet({ref.index, ref.generation});
        if (c && !c->items.empty()) {
          ComboId id{ref.index, ref.generation};
          if (openCombo_ == id)
            closeCombo();
          else
            showCombo(id);
        }
      }
    }
    return true;
  }
  if (ev.type == SDL_EVENT_TEXT_EDITING) {
    auto *e = elements_.tryGet(focused_);
    if (e && (e->component.type == ComponentType::Input ||
              e->component.type == ComponentType::Textbox)) {
      auto *in = editable(e->component);
      in->composition = ev.edit.text;
      dirty_ |= Visual;
      return true;
    }
    return false;
  }
  if (ev.type == SDL_EVENT_TEXT_INPUT) {
    auto *e = elements_.tryGet(focused_);
    if (!e || (e->component.type != ComponentType::Input &&
               e->component.type != ComponentType::Textbox))
      return false;
    auto *in = editable(e->component);
    if (!in || in->readOnly)
      return false;
    const std::string text = normalizeInsertedText(
        ev.text.text, e->component.type == ComponentType::Textbox);
    if (text.empty() || !insertText(*in, text))
      return true;
    events_.push_back({UIEventType::ValueChanged, e->component, in->actionId});
    dirty_ |= Visual;
    return true;
  }
  if (ev.type == SDL_EVENT_KEY_DOWN) {
    if (ev.key.key == SDLK_TAB) {
      std::vector<ElementId> focusables;
      auto *v = views_.tryGet(active_);
      if (v) {
        auto collect = [&](auto &&self, ContainerId id, int depth) -> void {
          if (depth > 128)
            return;
          auto *c = containers_.tryGet(id);
          if (!c)
            return;
          for (Layer layer : {Layer::Inner, Layer::Outer}) {
            auto n = layer == Layer::Inner ? c->innerCount : c->outerCount;
            for (size_t i = 0; i < n; ++i) {
              auto *e =
                  elements_.tryGet(layer == Layer::Inner ? c->innerElements[i]
                                                         : c->outerElements[i]);
              if (!e || !e->placement.visible || !e->placement.enabled)
                continue;
              if (e->component.type == ComponentType::Button) {
                auto *button = buttons_.tryGet(
                    {e->component.index, e->component.generation});
                if (!button || !button->enabled)
                  continue;
              }
              if (e->component.type == ComponentType::Checkbox) {
                auto *checkbox = checkboxes_.tryGet(
                    {e->component.index, e->component.generation});
                if (!checkbox || !checkbox->enabled) continue;
              }
              if (e->component.type == ComponentType::Container)
                self(self, {e->component.index, e->component.generation},
                     depth + 1);
              else if (e->component.type != ComponentType::Label &&
                       e->component.type != ComponentType::Image)
                focusables.push_back(layer == Layer::Inner
                                         ? c->innerElements[i]
                                         : c->outerElements[i]);
            }
          }
        };
        collect(collect, v->rootContainer, 0);
      }
      if (!focusables.empty()) {
        auto it = std::find(focusables.begin(), focusables.end(), focused_);
        size_t pos =
            it == focusables.end()
                ? 0
                : (size_t(it - focusables.begin()) +
                   (ev.key.mod & SDL_KMOD_SHIFT ? focusables.size() - 1 : 1)) %
                      focusables.size();
        setFocus(focusables[pos], window);
      }
      return true;
    }
    auto *e = elements_.tryGet(focused_);
    if (!e) {
      if (ev.key.key == SDLK_ESCAPE) {
        auto *v = views_.tryGet(active_);
        if (v)
          events_.push_back(
              {UIEventType::CloseRequested,
               componentRef(ComponentType::Container, v->rootContainer),
               containers_.tryGet(v->rootContainer)->actionId});
        return v != nullptr;
      }
      return false;
    }
    if (e->component.type == ComponentType::Button &&
        (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_SPACE)) {
      auto *b = buttons_.tryGet({e->component.index, e->component.generation});
      if (b && b->enabled && e->placement.enabled)
        events_.push_back({UIEventType::Click, e->component, b->actionId});
      return true;
    }
    if (e->component.type == ComponentType::Checkbox &&
        (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_SPACE)) {
      auto *checkbox = checkboxes_.tryGet({e->component.index, e->component.generation});
      if (checkbox && checkbox->enabled && e->placement.enabled && !ev.key.repeat) {
        checkbox->checked = !checkbox->checked;
        dirty_ |= Visual;
        events_.push_back({UIEventType::ValueChanged, e->component, checkbox->actionId});
      }
      return true;
    }
    if (e->component.type == ComponentType::Combo) {
      ComboId id{e->component.index, e->component.generation};
      auto *combo = combos_.tryGet(id);
      if (!combo || combo->items.empty())
        return false;
      if (ev.key.key == SDLK_ESCAPE && openCombo_ == id) {
        closeCombo();
        return true;
      }
      if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_SPACE) {
        if (openCombo_ != id)
          showCombo(id);
        else {
          if (combo->selected != combo->highlighted) {
            combo->selected = combo->highlighted;
            events_.push_back(
                {UIEventType::ValueChanged, e->component, combo->actionId});
          }
          closeCombo();
        }
        return true;
      }
      if (ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN) {
        if (openCombo_ != id)
          showCombo(id);
        else if (ev.key.key == SDLK_UP)
          combo->highlighted =
              combo->highlighted == 0 ? 0 : combo->highlighted - 1;
        else
          combo->highlighted =
              std::min(combo->highlighted + 1, combo->items.size() - 1);
        hoveredOption_.reset();
        size_t rows = comboVisibleRows(id);
        if (rows == 0) {
          closeCombo();
          return true;
        }
        combo->firstVisible =
            std::min(combo->firstVisible, combo->items.size() - rows);
        if (combo->highlighted < combo->firstVisible)
          combo->firstVisible = combo->highlighted;
        else if (combo->highlighted >= combo->firstVisible + rows)
          combo->firstVisible = combo->highlighted - rows + 1;
        dirty_ |= Visual;
        return true;
      }
    }
    if (e->component.type == ComponentType::Input ||
        e->component.type == ComponentType::Textbox) {
      auto *in = editable(e->component);
      if (!in)
        return false;
      const bool multiline = e->component.type == ComponentType::Textbox;
      bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0, changed = false;
      const bool shortcut = (ev.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) &&
                            !(ev.key.mod & SDL_KMOD_ALT);
      if (shortcut && ev.key.key == SDLK_A) {
        in->anchor = 0;
        in->cursor = in->text.size();
      } else if (shortcut && (ev.key.key == SDLK_C || ev.key.key == SDLK_X)) {
        const size_t first = std::min(in->cursor, in->anchor);
        const size_t last = std::max(in->cursor, in->anchor);
        if (first < last && SDL_SetClipboardText(
                                in->text.substr(first, last - first).c_str()) &&
            ev.key.key == SDLK_X && !in->readOnly) {
          eraseSelection(*in);
          changed = true;
        }
      } else if (shortcut && ev.key.key == SDLK_V) {
        if (!in->readOnly) {
          char *clipboard = SDL_GetClipboardText();
          if (clipboard) {
            const std::string pasted = normalizeInsertedText(clipboard, multiline);
            SDL_free(clipboard);
            if (!pasted.empty() && insertText(*in, pasted))
              changed = true;
          }
        }
      } else if (ev.key.key == SDLK_LEFT) {
        in->cursor = previousUtf8(in->text, in->cursor);
        if (!shift)
          in->anchor = in->cursor;
      } else if (ev.key.key == SDLK_RIGHT) {
        in->cursor = nextUtf8(in->text, in->cursor);
        if (!shift)
          in->anchor = in->cursor;
      } else if (ev.key.key == SDLK_HOME) {
        in->cursor = multiline && !(ev.key.mod & SDL_KMOD_CTRL)
                         ? lineStartAt(in->text, in->cursor) : 0;
        if (!shift)
          in->anchor = in->cursor;
      } else if (ev.key.key == SDLK_END) {
        in->cursor = multiline && !(ev.key.mod & SDL_KMOD_CTRL)
                         ? lineEndAt(in->text, in->cursor) : in->text.size();
        if (!shift)
          in->anchor = in->cursor;
      } else if (multiline && ev.key.key == SDLK_UP) {
        in->cursor = moveLine(in->text, in->cursor, -1);
        if (!shift)
          in->anchor = in->cursor;
      } else if (multiline && ev.key.key == SDLK_DOWN) {
        in->cursor = moveLine(in->text, in->cursor, 1);
        if (!shift)
          in->anchor = in->cursor;
      } else if (ev.key.key == SDLK_BACKSPACE && !in->readOnly) {
        if (in->cursor != in->anchor) {
          eraseSelection(*in);
          changed = true;
        } else if (in->cursor > 0) {
          size_t p = previousUtf8(in->text, in->cursor);
          in->text.erase(p, in->cursor - p);
          in->cursor = in->anchor = p;
          changed = true;
        }
      } else if (ev.key.key == SDLK_DELETE && !in->readOnly) {
        if (in->cursor != in->anchor) {
          eraseSelection(*in);
          changed = true;
        } else if (in->cursor < in->text.size()) {
          in->text.erase(in->cursor,
                         nextUtf8(in->text, in->cursor) - in->cursor);
          changed = true;
        }
      } else if (ev.key.key == SDLK_RETURN) {
        if (multiline && !(ev.key.mod & SDL_KMOD_CTRL)) {
          if (in->readOnly)
            return true;
          const size_t selected = std::max(in->cursor, in->anchor) -
                                  std::min(in->cursor, in->anchor);
          if (in->text.size() - selected >= in->maxBytes)
            return true;
          eraseSelection(*in);
          in->text.insert(in->cursor, 1, '\n');
          in->anchor = ++in->cursor;
          changed = true;
        } else {
          events_.push_back({UIEventType::Submit, e->component, in->actionId});
          return true;
        }
      } else if (ev.key.key == SDLK_ESCAPE) {
        setFocus({}, window);
        return true;
      } else
        return false;
      if (changed)
        events_.push_back(
            {UIEventType::ValueChanged, e->component, in->actionId});
      dirty_ |= Visual;
      return true;
    }
    if (ev.key.key == SDLK_ESCAPE) {
      events_.push_back(
          {UIEventType::CloseRequested, e->component, actionFor(e->component)});
      return true;
    }
  }
  return false;
}
std::vector<UIEvent> UIContext::drainEvents() {
  std::vector<UIEvent> out;
  out.swap(events_);
  return out;
}
} // namespace dusk::ui
