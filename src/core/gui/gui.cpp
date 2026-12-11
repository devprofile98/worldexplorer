
#include "gui.h"
#include "glm/gtx/string_cast.hpp"
#include "input_manager.h"
#include <cstdint>
#include <functional>
#include <glm/glm.hpp> // vec2/3/4, mat2/3/4, and most core functions
#include <glm/gtc/matrix_transform.hpp> // translate, rotate, scale, perspective, ortho
#include <glm/gtc/type_ptr.hpp> // glm::value_ptr, for uploading to buffers
#include <iostream>

int gui::AnchorType::resolve() const {
  if (node == nullptr)
    return 0;
  switch (edge) {
  case Edge::Top:
    return node->top();
  case Edge::Bottom:
    return node->bottom();
  case Edge::Left:
    return node->left();
  case Edge::Right:
    return node->right();
  default:
    break;
    // case Edge::CenterX:
    //   return node->centerX();
    // case Edge::CenterY:
    //   return node->centerY();
  }
  return 0;
}

GUINode::GUINode(gui::Context *ctx, nodeId id, Item item,
                 onClickCallback onClick, onHoverCallback onHover)
    : ctx(ctx), id(id), item(item), onClick(onClick), onHover(onHover) {}

int GUINode::top() { return item.center.y - item.size.y / 2; }
int GUINode::bottom() { return item.center.y + item.size.y / 2; }
int GUINode::left() { return item.center.x - item.size.x / 2; }
int GUINode::right() { return item.center.x + item.size.x / 2; }

GUINode &GUINode::setCenterX(size_t x) {
  ctx->addToPropertyUpdateList(this);
  item.center.x = x;
  return *this;
}

GUINode &GUINode::setCenterY(size_t y) {
  ctx->addToPropertyUpdateList(this);
  item.center.y = y;
  return *this;
}

Rectangle::Rectangle(gui::Context *ctx, nodeId id, size_t width, size_t height,
                     size_t centerX, size_t centerY, glm::vec4 color,
                     onClickCallback cb, onHoverCallback hcb)
    : GUINode(ctx, id,
              rectangle(width, height, centerX, centerY, color,
                        glm::vec4{0.05, 0.05, 0.05, 0.05}),
              cb, hcb) {}

Button::Button(gui::Context *ctx, nodeId id, const Item &container,
               const std::string &text, onClickCallback cb, onHoverCallback hcb)
    : GUINode(ctx, id, container, cb, hcb) {}

void Button::handleEvent(InputEvents &event) {
  if (auto *click = std::get_if<Click>(&event)) {
    if (onClick) {
      onClick(*click, this, userData);
    }
  } else if (auto *hover = std::get_if<Hover>(&event)) {
    if (onHover) {
      onHover(hover->entered, hover->move, this, userData);
    }
  }
}

Slider::Slider(gui::Context *ctx, nodeId id, float min, float max,
               float initialValue, onClickCallback cb, onValueChanged onValueCb)
    : GUINode(ctx, id,
              rectangle(500, 10, 1110, 1017.0 / 2.0 + 320,
                        glm::vec4{0.3, 0.3, 0.3, 1.0},
                        glm::vec4{0.05, 0.05, 0.05, 0.05}),
              cb),
      mOnValueChangedCb(onValueCb), min(min), max(max), value(initialValue) {

  knob = new GUINode{ctx, 301,
                     circle(20, 1110 + 200, 1017.0 / 2.0 + 320,
                            glm::vec4{0.2, 0.2, 0.9, 1.0})};
  knob->parent = this;

  childrens = {knob};
  userData = knob;
}

void Slider::setValue(float value) {
  value = std::min(std::max(value, min), max); // or just clamp
  float cvt_value = ((value - min) / (max - min)) * item.size.x;

  knob->setCenterX((item.center.x - item.size.x / 2.0) + cvt_value);
}

float Slider::getValue() const { return value; }
float *Slider::getValuePtr() { return &value; }

void Slider::setBounds(float min, float max) {
  this->min = min;
  this->max = max;
}

void Slider::handleEvent(InputEvents &event) {
  if (auto *click = std::get_if<Click>(&event)) {
    auto range =
        (float)(click->xPos - (item.center.x - item.size.x / 2)) / item.size.x;
    knob->setCenterX(click->xPos);
    std::cout << "click happend here for mouse scroll" << range << " "
              << click->yPos << std::endl;
    if (onClick) {
      onClick(*click, this, userData);
    }
  }
}

void traverseBFS(GUINode *node, std::vector<Item> &out) {
  node->bid = out.size();
  // node->item.size = {
  //     node->layout.anchor.right.resolve() -
  //     node->layout.anchor.left.resolve(),
  //     node->layout.anchor.bottom.resolve() -
  //     node->layout.anchor.top.resolve()};
  auto &anc = node->layout.anchor;
  std::cout << node->id << " -> ";
  int width = 0;
  int height = 0;
  int center_x = 0;
  int center_y = 0;
  if (anc.left.isSet && anc.right.isSet) {
    width = anc.right.resolve() - anc.left.resolve();
    center_x = anc.left.resolve() + width / 2;
  } else {
    width = node->item.size.x;
    if (anc.left.isSet) {
      center_x = anc.left.resolve() + width / 2;
    } else if (anc.right.isSet) {
      center_x = anc.right.resolve() - width / 2;
    } else {
      center_x = node->item.center.x;
    }
  }

  if (anc.top.isSet && anc.bottom.isSet) {
    height = anc.bottom.resolve() - anc.top.resolve();
    center_y = anc.top.resolve() + height / 2;
  } else {
    height = node->item.size.y;
    if (anc.top.isSet) {
      center_y = anc.top.resolve() + height / 2;
    } else if (anc.bottom.isSet) {
      center_y = anc.bottom.resolve() - height / 2;
    } else {
      center_y = node->item.center.y;
    }
  }

  std::cout << "width: " << width << " height: " << height << " center( "
            << center_x << ", " << center_y << ")" << std::endl;
  node->item.size = {width, height};
  node->item.center = {center_x, center_y};

  out.push_back(node->item);
  if (node == nullptr) {
    return;
  }

  for (auto *c : node->childrens) {
    traverseBFS(c, out);
  }
}

Item rectangle(uint32_t width, uint32_t height, uint32_t center_x,
               uint32_t center_y, glm::vec4 color, glm::vec4 radius) {

  Item item;
  item.center = {center_x, center_y};
  item.size = {width, height};
  item.type = 0;
  item.color = color;
  item.radius = radius;
  return item;
}

Item circle(float radius, uint32_t center_x, uint32_t center_y,
            glm::vec4 color) {

  Item item;
  item.center = {center_x, center_y};
  item.size = {radius, radius};
  item.type = 1;
  item.color = color;
  return item;
}

bool clickNode(const Click &click, GUINode *node) {
  if (node->onClick != nullptr) {
    node->onClick(click, node, node->userData);
    return true;
  }
  return false;
}

void findNodeUnderMouse(GUINode *node, const Move &move,
                        std::vector<GUINode *> &hoveredNodeStorage) {
  if (node == nullptr) {
    return;
  }

  auto cx = node->item.center.x;
  auto cy = node->item.center.y;

  auto sx = node->item.size.x;
  auto sy = node->item.size.y;

  bool is_hovered = false;
  if (move.xPos > cx - sx / 2.0 && move.xPos < cx + sx / 2.0) {
    if (move.yPos > cy - sy / 2.0 && move.yPos < cy + sy / 2.0) {
      hoveredNodeStorage.push_back(node);
      is_hovered = true;
    }
  }
  if (!is_hovered)
    return;
  for (auto *c : node->childrens) {
    findNodeUnderMouse(c, move, hoveredNodeStorage);
  }
}

void findAndClickNodeUnderMouse(GUINode *node, const Click &click) {
  if (node == nullptr) {
    return;
  }

  auto cx = node->item.center.x;
  auto cy = node->item.center.y;

  auto sx = node->item.size.x;
  auto sy = node->item.size.y;

  bool is_hovered = false;
  if (click.xPos > cx - sx / 2.0 && click.xPos < cx + sx / 2.0) {
    if (click.yPos > cy - sy / 2.0 && click.yPos < cy + sy / 2.0) {
      is_hovered = true;
      auto ev = InputEvents{click};
      node->handleEvent(ev);
    }
  }
  if (!is_hovered)
    return;
  for (auto *c : node->childrens) {
    findAndClickNodeUnderMouse(c, click);
  }
}
// static GUINode s_root_node;

void GuiMouseMoveHandler::onMouseMove(MouseEvent event) {
  auto move = std::get<Move>(event);
  // search trough elements to find which one is under mouse
  std::vector<GUINode *> nodes_hovered_this_frame;
  findNodeUnderMouse(ctx->rootNode, move, nodes_hovered_this_frame);
  // doing hoverEnter event
  for (auto *node : nodes_hovered_this_frame) {
    if (node->onHover != nullptr) {
      bool visited = false;
      for (auto *old_node : ctx->itemsHovered) {
        if (old_node->id == node->id) {
          visited = true;
          break;
        }
      }
      if (!visited) {
        ctx->itemsHovered.push_back(node);
        auto ev = InputEvents{Hover{move, true}};
        node->handleEvent(ev);
      }
    }
  }

  for (auto it = ctx->itemsHovered.begin(); it != ctx->itemsHovered.end();) {
    bool found = std::any_of(
        nodes_hovered_this_frame.begin(), nodes_hovered_this_frame.end(),
        [&](GUINode *other) { return other->id == (*it)->id; });

    if (found) {
      ++it;
    } else {
      auto ev = InputEvents{Hover{move, false}};
      (*it)->handleEvent(ev);
      std::cout << "Node removed " << (*it)->id << std::endl;
      it = ctx->itemsHovered.erase(it); // erase returns the next valid iterator
    }
  }
}

void GuiMouseMoveHandler::onMouseClick(MouseEvent event) {
  auto click = std::get<Click>(event);
  findAndClickNodeUnderMouse(ctx->rootNode, click);
}

namespace gui {

void Context::init(RendererResource *rc, size_t width, size_t height) {
  resources = rc;

  itemStorageBuffer.setSize(sizeof(Item) * 100)
      .setLabel("gui item storage")
      .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage)
      .create(resources);
}

void Context::tick() {

  // in case of layout change, or node addition/deletion
  if (isDirty) {
    isDirty = false;
    itemCache.clear();
    traverseBFS(rootNode, itemCache);
    std::cout << "Traversed " << itemCache.size() << " Of Items into storge\n";
    itemStorageBuffer.queueWrite(0, itemCache.data(),
                                 itemCache.size() * sizeof(Item));
  }

  // individual Nodes update the Item property
  for (auto &[bid, node] : propertiesUpdateQueue) {
    itemStorageBuffer.queueWrite((node->bid) * sizeof(Item), &node->item,
                                 sizeof(Item));
  }
  propertiesUpdateQueue.clear();
}

void Context::addToPropertyUpdateList(GUINode *node) {
  propertiesUpdateQueue[node->bid] = node;
}
} // namespace gui
