
#include "gui.h"
#include "input_manager.h"
#include "renderpass.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <glm/glm.hpp> // vec2/3/4, mat2/3/4, and most core functions
#include <glm/gtc/matrix_transform.hpp> // translate, rotate, scale, perspective, ortho
#include <glm/gtc/type_ptr.hpp> // glm::value_ptr, for uploading to buffers
#include <iostream>

static const std::array<float, 30> QuadVertices = {
    // Position (x, y, z)          // UV (u, v)
    -1.0f, -1.0f, 0.0f, 0.0f, 0.0f, // bottom-left
    1.0f,  -1.0f, 0.0f, 1.0f, 0.0f, // bottom-right
    1.0f,  1.0f,  0.0f, 1.0f, 1.0f, // top-right

    -1.0f, -1.0f, 0.0f, 0.0f, 0.0f, // bottom-left
    1.0f,  1.0f,  0.0f, 1.0f, 1.0f, // top-right
    -1.0f, 1.0f,  0.0f, 0.0f, 1.0f  // top-left
};

int gui::AnchorType::resolve(gui::Context *ctx) const {
  if (node == None)
    return 0;
  GUINode &fetched_node = ctx->pool[node];
  switch (edge) {
  case Anchor::Top:
    return fetched_node.top();
  case Anchor::Bottom:
    return fetched_node.bottom();
  case Anchor::Left:
    return fetched_node.left();
  case Anchor::Right:
    return fetched_node.right();
  case Anchor::CenterX:
    return fetched_node.centerx();
  case Anchor::CenterY:
    return fetched_node.centery();
  default:
    break;
  }
  return 0;
}

GUINode::GUINode(gui::Context *ctx, gui::IdxType pid, nodeId id, Item item,
                 StateType state, onClickCallback onClick,
                 onHoverCallback onHover)
    : ctx(ctx), id(id), item(item), state(state), onClick(onClick),
      onHover(onHover), parent(pid) {}

void GUINode::handleEvent(GUINode &n, InputEvents &ev) {

  if (auto *s = std::get_if<SliderState>(&n.state)) {
    if (auto *click = std::get_if<Click>(&ev)) {

      auto &knob = n.ctx->pool[n.childrens[0]];
      auto lo = n.item.center.x - n.item.size.x / 2;
      auto hi = n.item.center.x + n.item.size.x / 2;
      auto ss_value = std::clamp((float)click->xPos, lo, hi);
      auto in_range_value = ((ss_value - lo) / (hi - lo)) * n.item.size.x;
      s->value = ((ss_value - lo) / (hi - lo)) * (s->max - s->min);
      knob.setCenterX((lo) + in_range_value);
      s->mOnValueChangedCb(s->value, n.userData);
      // if (n.onClick != nullptr) {
      //   n.onClick(*click, n, userData);
      // }
    } else if (auto *hover = std::get_if<Hover>(&ev)) {
      if (n.onHover != nullptr) {
        n.onHover(hover->entered, hover->move, n, userData);
      }
    }

  } else if (auto *b = std::get_if<ButtonState>(&n.state)) {
    std::cout << "Button " << b->text << std::endl;

    if (auto *click = std::get_if<Click>(&ev)) {
      if (n.onClick != nullptr) {
        n.onClick(*click, n, userData);
      }
    } else if (auto *hover = std::get_if<Hover>(&ev)) {
      if (n.onHover != nullptr) {
        n.onHover(hover->entered, hover->move, n, userData);
      }
    }

    // onButtonEvent(n, *b, ev);
  }
}

void GUINode::computeLayout(GUINode &n) {
  if (n.parent) {
    auto &pnode = n.ctx->pool[n.parent];
    if (auto *s = std::get_if<SliderState>(&pnode.state)) {
      // auto value = std::min(std::max(s->value, s->min), s->max); // or just
      // clamp
      float cvt_value = (s->value) * pnode.item.size.x;
      std::cout << "--------------------- " << (s->value) << std::endl;
      n.setCenterX((pnode.item.center.x - pnode.item.size.x / 2.0) + cvt_value);
      n.setCenterY(pnode.item.center.y);
    } else if (auto *b = std::get_if<ButtonState>(&n.state)) {
    }
  }
}

int GUINode::top() { return item.center.y - item.size.y / 2; }
int GUINode::bottom() { return item.center.y + item.size.y / 2; }
int GUINode::left() { return item.center.x - item.size.x / 2; }
int GUINode::right() { return item.center.x + item.size.x / 2; }
int GUINode::centerx() { return item.center.x; }
int GUINode::centery() { return item.center.y; }

GUINode &GUINode::setCenterX(size_t x) {
  ctx->addToPropertyUpdateList(*this);
  item.center.x = x;
  return *this;
}

GUINode &GUINode::setCenterY(size_t y) {
  ctx->addToPropertyUpdateList(*this);
  item.center.y = y;
  return *this;
}

void traverseBFS(GUINode &node, std::vector<Item> &out,
                 std::vector<gui::IdxType> &drawOrder) {
  node.bid = out.size();
  auto &anc = node.layout.anchor;
  auto &lay = node.layout;

  int width = 0;
  int height = 0;
  int center_x = 0;
  int center_y = 0;

  if (!node.layoutManaged) {
    node.computeLayout(node);
  } else {

    width = node.item.size.x;
    height = node.item.size.y;

    if (node.parent != gui::None) {
      GUINode &parent = node.ctx->pool[node.parent];
      auto &sz = node.size;

      if (sz.width.type == gui::LayoutType::Relative) {
        width = (sz.width.axis == 0 ? parent.item.size.x : parent.item.size.y) *
                (sz.width.value / 100.0f);
      } else if (sz.width.type == gui::LayoutType::Absolute) {
        width = sz.width.value;
      }

      if (sz.height.type == gui::LayoutType::Relative) {
        height =
            (sz.height.axis == 0 ? parent.item.size.x : parent.item.size.y) *
            (sz.height.value / 100.0f);
      } else if (sz.height.type == gui::LayoutType::Absolute) {
        height = sz.height.value;
      }
    }

    if (anc.left.isSet && anc.right.isSet) {
      width = anc.right.resolve(node.ctx) - anc.left.resolve(node.ctx);
      center_x = anc.left.resolve(node.ctx) + width / 2;
    } else {
      if (anc.left.isSet) {
        center_x = anc.left.resolve(node.ctx) + width / 2;
      } else if (anc.right.isSet) {
        center_x = anc.right.resolve(node.ctx) - width / 2;
      } else {
        center_x = node.item.center.x;
      }
    }

    if (anc.top.isSet && anc.bottom.isSet) {
      height = anc.bottom.resolve(node.ctx) - anc.top.resolve(node.ctx);
      center_y = anc.top.resolve(node.ctx) + height / 2;
    } else {
      if (anc.top.isSet) {
        center_y = anc.top.resolve(node.ctx) + height / 2;
      } else if (anc.bottom.isSet) {
        center_y = anc.bottom.resolve(node.ctx) - height / 2;
      } else {
        center_y = node.item.center.y;
      }
    }

    if (anc.centerIn.isSet) {
      auto og_center = anc.centerIn.edge;
      switch (og_center) {
      case gui::Anchor::Center: {
        anc.centerIn.edge = gui::Anchor::CenterX;
        center_x = anc.centerIn.resolve(node.ctx);

        anc.centerIn.edge = gui::Anchor::CenterY;
        center_y = anc.centerIn.resolve(node.ctx);

        anc.centerIn.edge = gui::Anchor::Center;
        break;
      }
      case gui::Anchor::CenterX:
        center_x = anc.centerIn.resolve(node.ctx);
        break;
      case gui::Anchor::CenterY:
        center_y = anc.centerIn.resolve(node.ctx);
        break;
      default:
        break;
      }
    }

    // std::cout << "width: " << width << " height: " << height << " center( "
    //           << center_x << ", " << center_y << ")" << std::endl;
    node.item.size = {width, height};
    node.item.center = {center_x + (lay.margin.left - lay.margin.right),
                        center_y + (lay.margin.top - lay.margin.bottom)};
  }

  out.push_back(node.item);
  drawOrder.push_back(node.id);

  for (auto &c : node.childrens) {
    traverseBFS(node.ctx->pool[c], out, drawOrder);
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

bool clickNode(const Click &click, GUINode &node) {
  if (node.onClick != nullptr) {
    node.onClick(click, node, node.userData);
    return true;
  }
  return false;
}

void findNodeUnderMouse(GUINode &node, const Move &move,
                        std::vector<gui::IdxType> &hoveredNodeStorage) {

  auto cx = node.item.center.x;
  auto cy = node.item.center.y;

  auto sx = node.item.size.x;
  auto sy = node.item.size.y;

  bool is_hovered = false;
  if (move.xPos > cx - sx / 2.0 && move.xPos < cx + sx / 2.0) {
    if (move.yPos > cy - sy / 2.0 && move.yPos < cy + sy / 2.0) {
      hoveredNodeStorage.push_back(node.id);
      is_hovered = true;
    }
  }
  if (!is_hovered)
    return;
  for (auto &c : node.childrens) {
    findNodeUnderMouse(node.ctx->pool[c], move, hoveredNodeStorage);
  }
}

void findAndClickNodeUnderMouse(GUINode &node, const Click &click) {

  auto cx = node.item.center.x;
  auto cy = node.item.center.y;

  auto sx = node.item.size.x;
  auto sy = node.item.size.y;

  bool is_hovered = false;
  if (click.xPos > cx - sx / 2.0 && click.xPos < cx + sx / 2.0) {
    if (click.yPos > cy - sy / 2.0 && click.yPos < cy + sy / 2.0) {
      is_hovered = true;
      auto ev = InputEvents{click};
      node.handleEvent(node, ev);
    }
  }
  if (!is_hovered)
    return;
  for (auto &c : node.childrens) {
    std::cout << "koooft " << c << "\n ";
    findAndClickNodeUnderMouse(node.ctx->pool[c], click);
  }
}

void GuiMouseMoveHandler::onMouseMove(MouseEvent event) {
  auto move = std::get<Move>(event);
  // search trough elements to find which one is under mouse
  std::vector<gui::IdxType> nodes_hovered_this_frame;
  findNodeUnderMouse(ctx->pool[ctx->rootNodeIdx], move,
                     nodes_hovered_this_frame);
  // doing hoverEnter event
  for (auto &node_idx : nodes_hovered_this_frame) {
    auto &node = ctx->pool[node_idx];
    if (node.onHover != nullptr) {
      bool visited = false;
      for (auto &old_node : ctx->itemsHovered) {
        if (old_node == node_idx) {
          visited = true;
          break;
        }
      }
      if (!visited) {
        ctx->itemsHovered.push_back(node_idx);
        auto ev = InputEvents{Hover{move, true}};
        node.handleEvent(ctx->pool[node_idx], ev);
      }
    }
  }

  for (auto it = ctx->itemsHovered.begin(); it != ctx->itemsHovered.end();) {
    bool found = std::any_of(
        nodes_hovered_this_frame.begin(), nodes_hovered_this_frame.end(),
        [&](gui::IdxType other) { return other == (*it); });

    if (found) {
      ++it;
    } else {
      auto ev = InputEvents{Hover{move, false}};
      ctx->pool[*it].handleEvent(ctx->pool[*it], ev);
      std::cout << "Node removed " << (*it) << std::endl;
      it = ctx->itemsHovered.erase(it); // erase returns the next valid iterator
    }
  }
}

void GuiMouseMoveHandler::onMouseClick(MouseEvent event) {
  auto click = std::get<Click>(event);
  findAndClickNodeUnderMouse(ctx->pool[ctx->rootNodeIdx], click);
}

namespace gui {

void Context::init(RendererResource *rc, size_t width, size_t height,
                   WGPUTextureFormat format,
                   const std::filesystem::path &shaderPath) {
  resources = rc;

  itemStorageBuffer.setSize(sizeof(Item) * 100)
      .setLabel("gui item storage")
      .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage)
      .create(resources);

  // Initialized buffers
  mVertexBuffer.setSize(sizeof(QuadVertices))
      .setLabel("A Simple Reactangle")
      .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex)
      .setMappedAtCraetion()
      .create(rc);

  mVertexBuffer.queueWrite(QuadVertices.data());

  runtimeParamsBuffer.setSize(sizeof(ShaderRuntimeParams))
      .setLabel("time buffer")
      .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
      .create(rc);

  float time = 0;
  runtimeParamsBuffer.queueWrite(&time);

  // Initialize pipeline
  WGPUBindGroupLayout bind_group_layout =
      mBindingGroup
          .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT,
                     BufferBindingType::UNIFORM, runtimeParamsBuffer)
          .addBuffer(1, BindGroupEntryVisibility::VERTEX_FRAGMENT,
                     BufferBindingType::STORAGE_READONLY, itemStorageBuffer)
          .createLayout(*rc, "binding group layout");
  mBindingGroup.create(*rc, mBindingGroup.getBindingData());

  mPipeline = new Pipeline{{bind_group_layout}, "simple pipeline"};

  static VertexBufferLayout layout;
  layout.addAttribute(0, 0, WGPUVertexFormat_Float32x3)
      .addAttribute(sizeof(glm::vec3), 1, WGPUVertexFormat_Float32x2)
      .configure(sizeof(glm::vec3) + sizeof(glm::vec2), VertexStepMode::VERTEX);

  mPipeline->defaultConfiguration(*rc, format, WGPUTextureFormat_Depth24Plus,
                                  (shaderPath).string().c_str());
  mPipeline->setVertexBufferLayout(layout.getLayout());
  setDefaultActiveStencil(mPipeline->getDepthStencilState());
  mPipeline->setVertexState();
  mPipeline->setColorTargetState(WGPUTextureFormat_BGRA8UnormSrgb);
  mPipeline->setDepthStencilState(mPipeline->getDepthStencilState());
  mPipeline->getDescriptorPtr()->depthStencil = nullptr;
  mPipeline->createPipeline(*rc);
}

void Context::draw(WGPUCommandEncoder encoder, WGPUTextureView target) {

  NewRenderPass render_pass{.mName = "render pass",
                            .mColorAttachment = {target,
                                                 nullptr,
                                                 {0.05, 0.05, 0.05, 1.0},
                                                 StoreOp::Store,
                                                 LoadOp::Load}};
  render_pass.init();
  render_pass.beginPass(
      &render_pass, encoder, [this](WGPURenderPassEncoder render_pass_encoder) {
        wgpuRenderPassEncoderSetPipeline(render_pass_encoder,
                                         mPipeline->getPipeline());
        wgpuRenderPassEncoderSetVertexBuffer(render_pass_encoder, 0,
                                             mVertexBuffer.getBuffer(), 0,
                                             sizeof(QuadVertices));
        wgpuRenderPassEncoderSetBindGroup(
            render_pass_encoder, 0, mBindingGroup.getBindGroup(), 0, nullptr);
        wgpuRenderPassEncoderDraw(render_pass_encoder, 6, itemCache.size(), 0,
                                  0);
        wgpuRenderPassEncoderEnd(render_pass_encoder);
      });
}

void Context::tick() {

  runtimeParams.time = glfwGetTime();
  runtimeParamsBuffer.queueWrite(&runtimeParams);

  // in case of layout change, or node addition/deletion
  if (isDirty) {
    isDirty = false;
    itemCache.clear();
    drawOrderIdxs.clear();
    traverseBFS(pool[rootNodeIdx], itemCache, drawOrderIdxs);
    itemStorageBuffer.queueWrite(0, itemCache.data(),
                                 itemCache.size() * sizeof(Item));
  }

  // individual Nodes update the Item property
  for (auto &[bid, node_idx] : propertiesUpdateQueue) {
    auto &node = pool[node_idx];
    itemStorageBuffer.queueWrite(bid * sizeof(Item), &node.item, sizeof(Item));
  }
  propertiesUpdateQueue.clear();
}

void Context::addToPropertyUpdateList(GUINode &node) {

  propertiesUpdateQueue[node.bid] = node.id;
}

IdxType Context::CreateNode(IdxType parent, Item item,
                            GUINode::onClickCallback onClick,
                            GUINode::onHoverCallback onHover) {
  IdxType iid = pool.nextIndex();
  pool.consume(this, parent, iid, item, GUINode::StateType{}, onClick, onHover);
  if (parent != None) {
    pool[parent].childrens.push_back(iid);
  }
  return iid;
}

IdxType Context::CreateButton(IdxType parent, Item item,
                              const std::string &text,
                              GUINode::onClickCallback onClick,
                              GUINode::onHoverCallback onHover) {

  GUINode::StateType state = ButtonState{.text = text};
  IdxType iid = pool.nextIndex();
  pool.consume(this, parent, iid, item, state, onClick, onHover);
  if (parent != None) {
    pool[parent].childrens.push_back(iid);
  }
  return iid;
}

IdxType Context::CreateSlider(IdxType parent, Item bar, float min, float max,
                              float value, GUINode::onClickCallback onClick,
                              onValueChanged onValueChange

) {

  GUINode::StateType state = SliderState{.mOnValueChangedCb = onValueChange,
                                         .min = min,
                                         .max = max,
                                         .value = value};
  IdxType barid = pool.nextIndex();
  pool.consume(this, parent, barid, bar, state, onClick, nullptr);
  if (parent != None) {
    pool[parent].childrens.push_back(barid);
  }

  IdxType knob_id = pool.nextIndex();
  pool.consume(
      this, barid, knob_id,
      circle(20, 1110 + 200, 1017.0 / 2.0 + 320, glm::vec4{0.2, 0.2, 0.9, 1.0}),
      GUINode::StateType{}, onClick, nullptr);

  // std::cout << "knob id is " << knob_id << " " << pool.userStorage.size()
  //           << std::endl;
  pool[barid].childrens.push_back(knob_id);

  {
    using namespace gui;
    auto &knob = pool[knob_id];
    knob.layoutManaged = false;
    auto &layout = knob.layout;
    layout.type = gui::LayoutType::Relative;
    layout.anchor.centerIn = {barid, gui::Anchor::Center, true};
  }

  return barid;
}

IdxType Context::CreateRect() {}
} // namespace gui
