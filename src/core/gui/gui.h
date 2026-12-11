
#include "glm/fwd.hpp"
#include "gpu_buffer.h"
#include "input_manager.h"
#include "rendererResource.h"
#include <cstdint>
#include <functional>
#include <glm/glm.hpp> // vec2/3/4, mat2/3/4, and most core functions
#include <glm/gtc/matrix_transform.hpp> // translate, rotate, scale, perspective, ortho
#include <glm/gtc/type_ptr.hpp> // glm::value_ptr, for uploading to buffers
#include <string>
#include <vector>

struct alignas(16) Item {
  glm::vec2 size;   // between 0 and 1
  glm::vec2 center; // in [-1, 1] is visible
  glm::vec4 color;  // in [-1, 1] is visible
  glm::vec4 radius;
  uint32_t type; // 0 for box, 1 for circle
};

struct GUINode; // forward declaration

namespace gui {
struct Context; // forward declaration
}

namespace gui {
enum class LayoutType { Absolute, Relative };

// using AnchorType = int (GUINode::*)();

enum class Edge : uint8_t { Top, Bottom, Left, Right, CenterX, CenterY };

struct AnchorType {
  GUINode *node = nullptr;
  Edge edge = Edge::Top;
  bool isSet = false;

  int resolve() const;
};
//
struct Anchor {
  AnchorType top;
  AnchorType bottom;
  AnchorType left;
  AnchorType right;
};

struct Margin {
  int top = 0;
  int bottom = 0;
  int left = 0;
  int right = 0;
};

struct Layout {
  LayoutType type = LayoutType::Relative;
  Anchor anchor{};
  Margin margin{};
};
} // namespace gui

using nodeId = uint32_t;
using gpuId = uint32_t;

struct Hover {
  Move move;
  bool entered;
};

using InputEvents = std::variant<Click, Move, Scroll, Hover>;

struct GUINode {
  using onClickCallback =
      std::function<void(const Click &, GUINode *self, void *userData)>;
  using onHoverCallback = std::function<void(bool enter, const Move &,
                                             GUINode *self, void *userData)>;
  GUINode(gui::Context *ctx, nodeId id, Item item,
          onClickCallback onClick = nullptr, onHoverCallback onHover = nullptr);
  gui::Context *ctx = nullptr;
  gui::Layout layout;
  Item item;
  onClickCallback onClick = nullptr;
  onHoverCallback onHover = nullptr;
  void *userData = nullptr;
  GUINode *parent = nullptr;
  std::vector<GUINode *> childrens;
  nodeId id;
  gpuId bid; // index into the gpu buffer

  virtual void handleEvent(InputEvents &event) {}

  int top(void);
  int bottom(void);
  int left(void);
  int right(void);

  GUINode &setCenterX(size_t x);
  GUINode &setCenterY(size_t y);
};

struct Rectangle : public GUINode {
  Rectangle(gui::Context *ctx, nodeId id, size_t width, size_t height,
            size_t centerX, size_t centerY, glm::vec4 color,
            onClickCallback cb = nullptr, onHoverCallback hcb = nullptr);
};

struct Button : public GUINode {
  Button(gui::Context *ctx, nodeId id, const Item &container,
         const std::string &text, onClickCallback cb = nullptr,
         onHoverCallback hcb = nullptr);

  void handleEvent(InputEvents &event) override;

private:
  std::string text{};
};

struct Slider : public GUINode {
  using onValueChanged = std::function<void(void *)>;
  Slider(gui::Context *ctx, nodeId id, float min, float max, float initialValue,
         onClickCallback cb, onValueChanged onValueCb = nullptr);
  void setValue(float value);
  float getValue() const;
  float *getValuePtr();
  void setBounds(float min, float max);
  void handleEvent(InputEvents &event) override;

private:
  onValueChanged mOnValueChangedCb = nullptr;
  float min = 0, max = 1, value = 0.3;
  GUINode *knob = nullptr;
};

Item rectangle(uint32_t width, uint32_t height, uint32_t center_x,
               uint32_t center_y, glm::vec4 color,
               glm::vec4 radius = glm::vec4{0.0});

Item circle(float radius, uint32_t center_x, uint32_t center_y,
            glm::vec4 color);

void traverseBFS(GUINode *node, std::vector<Item> &out);

struct GuiMouseMoveHandler : public MouseMoveListener, MouseButtonListener {
  void onMouseMove(MouseEvent event) override;
  void onMouseClick(MouseEvent event) override;

  gui::Context *ctx;
};

namespace gui {

struct Context {
  void init(RendererResource *rc, size_t width, size_t height);
  void tick();
  void addToPropertyUpdateList(GUINode *);
  Buffer itemStorageBuffer;
  std::vector<Item> itemCache = {};
  std::unordered_map<gpuId, GUINode *> propertiesUpdateQueue = {};
  GUINode *rootNode = nullptr;
  bool isDirty = false;
  std::vector<GUINode *> itemsHovered = {};

private:
  RendererResource *resources = nullptr;
};

}; // namespace gui
