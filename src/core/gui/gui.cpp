
#include "gui.h"
#include "glm/fwd.hpp"
#include "glm/gtx/string_cast.hpp"
#include "input_manager.h"
#include "renderpass.h"
#include "utils.h"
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

GUINode::GUINode(gui::Context *ctx, gui::IdxType pid, nodeId id,
                 StateType state, onClickCallback onClick,
                 onHoverCallback onHover)
    : ctx(ctx), id(id), state(state), onClick(onClick), onHover(onHover),
      parent(pid) {}

void GUINode::handleEvent(GUINode &n, InputEvents &ev) {

  if (auto *s = std::get_if<SliderState>(&n.state)) {
    if (auto *click = std::get_if<Click>(&ev)) {

      auto &knob = n.ctx->pool[n.childrens[0]];
      auto &knob_item = n.ctx->itemPool[n.childrens[0]];
      auto lo = knob_item.center.x - knob_item.size.x / 2;
      auto hi = knob_item.center.x + knob_item.size.x / 2;
      auto ss_value = std::clamp((float)click->xPos, lo, hi);
      auto in_range_value = ((ss_value - lo) / (hi - lo)) * knob_item.size.x;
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
    std::cout << "Button: " << b->text << std::endl;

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
    auto &pitem = n.ctx->itemPool[n.parent];
    if (auto *s = std::get_if<SliderState>(&pnode.state)) {
      float cvt_value = (s->value) * pitem.size.x;
      std::cout << "--------------------- " << (s->value) << std::endl;
      n.setCenterX((pitem.center.x - pitem.size.x / 2.0) + cvt_value);
      n.setCenterY(pitem.center.y);
    } else if (auto *b = std::get_if<TextState>(&n.state)) {
      // auto &pnode = n.ctx->pool[n.parent];
      // auto &pitem = n.ctx->itemPool[n.parent];
      // for (const auto &t : pnode.childrens) {
      //   std::cout << "text button called\n";
      //   n.ctx->itemPool[t].center = pitem.center;
      // }
    }
  }
}

void GUINode::onLayoutTick(GUINode &n) {
  if (auto *s = std::get_if<SliderState>(&n.state)) {

  } else if (auto *b = std::get_if<ButtonState>(&n.state)) {
    size_t text_len = b->text.size();
    auto &item = n.ctx->itemPool[n.id];
    auto start_x = 0;
    // text_len % 2 == 1 ? (50 * (text_len / 2)) : (50 * (text_len / 2));
    for (const auto d : b->text) {
      start_x +=
          n.ctx->fmanager.fontInfoCache[{"arial", 80}].selector[d].advance;
    }
    start_x /= 2.0;
    std::cout << "Item center is " << glm::to_string(item.center) << " "
              << start_x << std::endl;
    start_x = item.center.x - start_x;
    for (const auto &t : n.childrens) {
      auto &char_node = n.ctx->pool[t];
      if (auto *c = std::get_if<TextState>(&char_node.state)) {
        auto &c_info =
            n.ctx->fmanager.fontInfoCache[{"arial", 80}].selector[c->c];

        auto &g_center = n.ctx->itemPool[t].center;
        g_center = {start_x + c_info.advance / 2.0f + c_info.bearing_left,
                    item.center.y};
        start_x += c_info.advance;
      }
    }
  }
}

int GUINode::top() {
  auto &item = ctx->itemPool[id];
  return item.center.y - item.size.y / 2;
}
int GUINode::bottom() {
  auto &item = ctx->itemPool[id];
  return item.center.y + item.size.y / 2;
}
int GUINode::left() {
  auto &item = ctx->itemPool[id];
  return item.center.x - item.size.x / 2;
}
int GUINode::right() {
  auto &item = ctx->itemPool[id];
  return item.center.x + item.size.x / 2;
}
int GUINode::centerx() {
  auto &item = ctx->itemPool[id];
  return item.center.x;
}
int GUINode::centery() {
  auto &item = ctx->itemPool[id];
  return item.center.y;
}

GUINode &GUINode::setCenterX(size_t x) {
  ctx->addToPropertyUpdateList(*this);
  ctx->itemPool[id].center.x = x;
  return *this;
}

GUINode &GUINode::setCenterY(size_t y) {
  ctx->addToPropertyUpdateList(*this);
  ctx->itemPool[id].center.y = y;
  return *this;
}

void traverseBFS(GUINode &node, std::vector<uint32_t> &drawOrder) {
  node.bid = node.id;
  auto &anc = node.layout.anchor;
  auto &lay = node.layout;

  int width = 0;
  int height = 0;
  int center_x = 0;
  int center_y = 0;
  auto &item = node.ctx->itemPool[node.id];
  if (node.id == 4) {
    std::cout << "\n";
    // item.color.a -= 0.3;
  }

  if (!node.layoutManaged) {
    node.computeLayout(node);
  } else {

    width = item.size.x;
    height = item.size.y;

    if (node.parent != gui::None) {
      GUINode &parent = node.ctx->pool[node.parent];
      auto &pitem = node.ctx->itemPool[node.parent];
      auto &sz = node.size;

      if (sz.width.type == gui::LayoutType::Relative) {
        width = (sz.width.axis == 0 ? pitem.size.x : pitem.size.y) *
                (sz.width.value / 100.0f);
      } else if (sz.width.type == gui::LayoutType::Absolute) {
        width = sz.width.value;
      }

      if (sz.height.type == gui::LayoutType::Relative) {
        height = (sz.height.axis == 0 ? pitem.size.x : pitem.size.y) *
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
        center_x = item.center.x;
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
        center_y = item.center.y;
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
    item.size = {width, height};
    item.center = {center_x + (lay.margin.left - lay.margin.right),
                   center_y + (lay.margin.top - lay.margin.bottom)};
  }

  drawOrder.push_back(node.id);

  node.onLayoutTick(node);

  for (auto &c : node.childrens) {
    traverseBFS(node.ctx->pool[c], drawOrder);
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
  auto &item = node.ctx->itemPool[node.id];
  auto cx = item.center.x;
  auto cy = item.center.y;

  auto sx = item.size.x;
  auto sy = item.size.y;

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
  auto &item = node.ctx->itemPool[node.id];
  auto cx = item.center.x;
  auto cy = item.center.y;

  auto sx = item.size.x;
  auto sy = item.size.y;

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
    // std::cout << "koooft " << c << "\n ";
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
      std::cout << "Node removed from hover watch " << (*it) << std::endl;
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

  itemStorageBuffer.setSize(sizeof(Item) * 1000)
      .setLabel("gui item storage")
      .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage)
      .create(resources);

  drawOrderIdxsBuffer.setSize(sizeof(uint32_t) * 1000)
      .setLabel("item draw order gbuffer")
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

  fmanager.load("neonika", "Neonika-Solid.ttf", 80);
  fmanager.load("neonika", "Neonika-Solid.ttf", 20);
  fmanager.load("arial", "arial.ttf", 80);
  fmanager.load("arial", "arial.ttf", 40);

  fmanager.init(rc);
  WGPUTextureView atlas_texture_view = fmanager.atlas_texture->createView();

  WGPUSamplerDescriptor samplerDesc = {};
  samplerDesc.addressModeU = WGPUAddressMode_ClampToEdge;
  samplerDesc.addressModeV = WGPUAddressMode_ClampToEdge;
  samplerDesc.addressModeW = WGPUAddressMode_ClampToEdge;
  samplerDesc.magFilter = WGPUFilterMode_Linear;
  samplerDesc.minFilter = WGPUFilterMode_Linear;
  samplerDesc.mipmapFilter = WGPUMipmapFilterMode_Nearest;
  samplerDesc.lodMinClamp = 0.0f;
  samplerDesc.lodMaxClamp = 0.0f;
  samplerDesc.compare = WGPUCompareFunction_Undefined;
  samplerDesc.maxAnisotropy = 1.0;
  auto default_sampler = wgpuDeviceCreateSampler(rc->device, &samplerDesc);

  // Initialize pipeline
  WGPUBindGroupLayout bind_group_layout =
      mBindingGroup
          .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT,
                     BufferBindingType::UNIFORM, runtimeParamsBuffer)
          .addBuffer(1, BindGroupEntryVisibility::VERTEX_FRAGMENT,
                     BufferBindingType::STORAGE_READONLY, itemStorageBuffer)
          .addBuffer(2, BindGroupEntryVisibility::VERTEX_FRAGMENT,
                     BufferBindingType::STORAGE_READONLY, drawOrderIdxsBuffer)
          .addTexture(3, BindGroupEntryVisibility::FRAGMENT,
                      TextureSampleType::FLAOT, TextureViewDimension::VIEW_2D,
                      atlas_texture_view)
          .addSampler(4, BindGroupEntryVisibility::FRAGMENT,
                      SampleType::Filtering, default_sampler)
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
        wgpuRenderPassEncoderDraw(render_pass_encoder, 6,
                                  itemPool.userStorage.size(), 0, 0);
        wgpuRenderPassEncoderEnd(render_pass_encoder);
      });
}

void Context::tick() {

  runtimeParams.time = glfwGetTime();
  runtimeParamsBuffer.queueWrite(&runtimeParams);

  // in case of layout change, or node addition/deletion
  if (isDirty) {
    isDirty = false;
    // itemCache.clear();
    drawOrderIdxs.clear();
    traverseBFS(pool[rootNodeIdx], drawOrderIdxs);

    itemStorageBuffer.queueWrite(0, itemPool.userStorage.data(),
                                 itemPool.userStorage.size() * sizeof(Item));
    drawOrderIdxsBuffer.queueWrite(0, drawOrderIdxs.data(),
                                   drawOrderIdxs.size() * sizeof(uint32_t));
  }

  // individual Nodes update the Item property
  for (auto &[bid, node_idx] : propertiesUpdateQueue) {
    // auto &node = pool[node_idx];
    auto &item = itemPool[node_idx];
    itemStorageBuffer.queueWrite(bid * sizeof(Item), &item, sizeof(Item));
  }
  propertiesUpdateQueue.clear();
}

void Context::addToPropertyUpdateList(GUINode &node) {
  propertiesUpdateQueue[node.id] = node.id;
}

IdxType Context::CreateNode(IdxType parent, Item item,
                            GUINode::onClickCallback onClick,
                            GUINode::onHoverCallback onHover) {
  return setupNode(parent, item, GUINode::StateType{}, onClick, onHover);
}

IdxType Context::CreateButton(IdxType parent, Item item,
                              const std::string &text,
                              const std::string fontFamily, int fontSize,
                              const glm::vec4 &foregroundColor,
                              GUINode::onClickCallback onClick,
                              GUINode::onHoverCallback onHover) {

  GUINode::StateType state =
      ButtonState{.text = text, .fontFamily = fontFamily, .size = fontSize};
  auto btn_idx = setupNode(parent, item, state, onClick, onHover);
  auto &btn_node = pool[btn_idx];
  int i = 0;
  for (const auto &t : text) {
    std::cout << "Node setup for characetr: " << t << std::endl;
    auto t_id = setupNode(
        btn_idx,
        rectangle(
            fmanager.fontInfoCache[{fontFamily, fontSize}].selector[t].width,
            fmanager.fontInfoCache[{fontFamily, fontSize}].selector[t].height,
            50 + i, 50 + item.center.y, foregroundColor),
        TextState{.c = t}, nullptr, nullptr);
    pool[t_id].layoutManaged = false;
    auto &node_item = itemPool[t_id];
    node_item.textureId = 0;
    auto cbuf = fmanager.fontInfoCache[{fontFamily, fontSize}].selector[t];
    node_item.uvRect = cbuf.uvRect;
  }

  std::cout << "Button node childs are : " << btn_node.childrens.size()
            << std::endl;
  return btn_idx;
}

// IdxType Context::CreateText(IdxType parent, const std::string &text,
//                             const std::string fontFamily, int fontSize,
//                             const glm::vec4 &foregroundColor,
//                             GUINode::onClickCallback onClick,
//                             GUINode::onHoverCallback onHover) {
//
//   auto container_node_idx = setupNode(parent, item, state, onClick, onHover);
//   for (const auto &t : text) {
//     std::cout << "Node setup for characetr: " << t << std::endl;
//     auto t_id = setupNode(
//         container_node_idx,
//         rectangle(
//             fmanager.fontInfoCache[{fontFamily, fontSize}].selector[t].width,
//             fmanager.fontInfoCache[{fontFamily,
//             fontSize}].selector[t].height, 50 + i, 50 + item.center.y,
//             foregroundColor),
//         TextState{.c = t}, nullptr, nullptr);
//     pool[t_id].layoutManaged = false;
//     auto &node_item = itemPool[t_id];
//     node_item.textureId = 0;
//     auto cbuf = fmanager.fontInfoCache[{fontFamily, fontSize}].selector[t];
//     node_item.uvRect = cbuf.uvRect;
//   }
//
//   std::cout << "Button node childs are : " << btn_node.childrens.size()
//             << std::endl;
//   return btn_idx;
// }

IdxType Context::CreateSlider(IdxType parent, Item bar, float min, float max,
                              float value, GUINode::onClickCallback onClick,
                              onValueChanged onValueChange

) {

  GUINode::StateType state = SliderState{.mOnValueChangedCb = onValueChange,
                                         .min = min,
                                         .max = max,
                                         .value = value};

  IdxType barid = setupNode(parent, bar, state, onClick, nullptr);
  IdxType knob_id = setupNode(
      barid,
      circle(20, 1110 + 200, 1017.0 / 2.0 + 320, glm::vec4{0.2, 0.2, 0.9, 1.0}),
      GUINode::StateType{}, onClick, nullptr);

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

IdxType Context::setupNode(gui::IdxType pid, Item item,
                           GUINode::StateType state,
                           GUINode::onClickCallback onClick,
                           GUINode::onHoverCallback onHover) {

  // Node and Item stored in differnet pool for efficient access, but their
  // indices should be in sync, node_id == item_id assign the item
  IdxType node_id = pool.nextIndex();
  pool.consume(this, pid, node_id, state, onClick, onHover);
  if (pid != None) {
    pool[pid].childrens.push_back(node_id);
  }

  // assign the item
  IdxType item_id = itemPool.nextIndex();
  itemPool.consume(item);

  isDirty = true;

  assert(node_id == item_id && "Node and Item IDS are not synced!");
  return node_id;
}
} // namespace gui
