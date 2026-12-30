
#include "binding_group.h"
#include "font.h"
#include "glm/fwd.hpp"
#include "gpu_buffer.h"
#include "input_manager.h"
#include "pipeline.h"
#include "rendererResource.h"
#include <cstdint>
#include <functional>
#include <glm/glm.hpp> // vec2/3/4, mat2/3/4, and most core functions
#include <glm/gtc/matrix_transform.hpp> // translate, rotate, scale, perspective, ortho
#include <glm/gtc/type_ptr.hpp> // glm::value_ptr, for uploading to buffers
#include <string>
#include <sys/types.h>
#include <unordered_set>
#include <vector>
#include <webgpu/webgpu.h>

struct alignas(16) ShaderRuntimeParams {
  glm::vec2 screenSize;
  glm::vec2 mouseCoords;
  float time;
};

struct alignas(16) Item {
  glm::vec2 size;   // between 0 and 1
  glm::vec2 center; // in [-1, 1] is visible
  glm::vec4 color;  // in [-1, 1] is visible
  glm::vec4 radius;
  glm::vec4 uvRect{0.0f};
  uint8_t type; // 0 for box, 1 for circle
  uint8_t textureId = 0xFF;
  uint16_t pad;
};

struct GUINode; // forward declaration

namespace gui {
struct Context; // forward declaration
}

namespace gui {
enum class LayoutType : uint8_t { Invalid, Absolute, Relative };

template <typename T> struct Pool {

  Pool(size_t initialSize) {
    userStorage.reserve(initialSize); // reserving 200 element in advance
  }

  template <typename... Arg> void consume(Arg &&...args) {
    if (freeIndexList.empty()) {
      userStorage.emplace_back(args...);
    } else {
      int v = *freeIndexList.begin();
      userStorage[v] = T{args...};
      freeIndexList.erase(freeIndexList.begin());
    }
  }

  uint16_t nextIndex() {
    if (freeIndexList.empty()) {
      return userStorage.size();
    }
    int v = *freeIndexList.begin();
    return v;
  }

  void free(size_t index) { freeIndexList.insert(index); }

  T &operator[](size_t idx) { return userStorage[idx]; }

  std::vector<T> userStorage;
  std::unordered_set<size_t> freeIndexList;
};

using IdxType = uint16_t;
static constexpr IdxType None = 0xFFFF; // std::numeric_limits<IdxType>::max();

struct AnchorType {
  IdxType node = None;
  uint8_t edge = 0;
  bool isSet = false;

  int resolve(gui::Context *) const;
};
//
struct Anchor {
  AnchorType top;
  AnchorType bottom;
  AnchorType left;
  AnchorType right;
  AnchorType centerIn;

  enum {
    Top,
    Bottom,
    Left,
    Right,
    Center,
    CenterX,
    CenterY,
  };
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

struct Center {
  LayoutType type = LayoutType::Invalid;
  uint16_t x = 0;
  uint16_t y = 0;
};

struct Size {
  struct {
    uint16_t value;
    LayoutType type = LayoutType::Invalid;
    uint8_t axis = 0;
  } width;
  struct {
    uint16_t value;
    LayoutType type = LayoutType::Invalid;
    uint8_t axis = 1;
  } height;
};

} // namespace gui

using nodeId = uint32_t;
using gpuId = uint32_t;

struct Hover {
  Move move;
  bool entered;
};

using InputEvents = std::variant<Click, Move, Scroll, Hover>;
using onValueChanged = std::function<void(float, void *)>;

struct RectState {};

struct ButtonState {
  std::string text;
  std::string fontFamily;
  int size;
};

struct TextState {
  char c;
};

struct SliderState {
  onValueChanged mOnValueChangedCb = nullptr;
  float min = 0, max = 1, value = 0.3;
};

struct GUINode {
  using onClickCallback =
      std::function<void(const Click &, GUINode &self, void *userData)>;
  using onHoverCallback = std::function<void(bool enter, const Move &,
                                             GUINode &self, void *userData)>;
  using StateType =
      std::variant<RectState, ButtonState, SliderState, TextState>;
  GUINode(gui::Context *ctx, gui::IdxType pid, nodeId id, StateType state,
          onClickCallback onClick = nullptr, onHoverCallback onHover = nullptr);
  // Item item;
  gui::Layout layout;
  onClickCallback onClick = nullptr;
  onHoverCallback onHover = nullptr;
  std::vector<gui::IdxType> childrens;
  gui::Center center;
  gui::Size size;
  StateType state;
  void *userData = nullptr;
  gui::Context *ctx = nullptr;
  bool layoutManaged = true;
  nodeId id;
  gpuId bid; // index into the gpu buffer
  gui::IdxType parent = gui::None;

  void handleEvent(GUINode &n, InputEvents &ev);
  void computeLayout(GUINode &n);
  void onLayoutTick(GUINode &n);

  int top(void);
  int bottom(void);
  int left(void);
  int right(void);
  int centerx(void);
  int centery(void);

  GUINode &setCenterX(size_t x);
  GUINode &setCenterY(size_t y);
};

Item rectangle(uint32_t width, uint32_t height, uint32_t center_x,
               uint32_t center_y, glm::vec4 color,
               glm::vec4 radius = glm::vec4{0.0});

Item circle(float radius, uint32_t center_x, uint32_t center_y,
            glm::vec4 color);

void traverseBFS(GUINode &node, std::vector<Item> &out,
                 std::vector<uint32_t> &drawOrder);

struct GuiMouseMoveHandler : public MouseMoveListener, MouseButtonListener {
  void onMouseMove(MouseEvent event) override;
  void onMouseClick(MouseEvent event) override;

  gui::Context *ctx;
};

namespace gui {

struct Context {
  void init(RendererResource *rc, size_t width, size_t height,
            WGPUTextureFormat format, const std::filesystem::path &shaderPath);
  void draw(WGPUCommandEncoder encoder, WGPUTextureView target);
  void tick();
  void addToPropertyUpdateList(GUINode &node);

  IdxType CreateNode(IdxType parent, Item item,
                     GUINode::onClickCallback onClick = nullptr,
                     GUINode::onHoverCallback onHover = nullptr);
  IdxType CreateButton(IdxType parent, Item item, const std::string &text,
                       const std::string fontFamily, int fontSize,
                       const glm::vec4 &foregroundColor,
                       GUINode::onClickCallback onClick = nullptr,
                       GUINode::onHoverCallback onHover = nullptr);
  // IdxType CreateText(IdxType parent, const std::string &text,
  //                    const std::string fontFamily, int fontSize,
  //                    const glm::vec4 &foregroundColor,
  //                    GUINode::onClickCallback onClick = nullptr,
  //                    GUINode::onHoverCallback onHover = nullptr);
  IdxType CreateSlider(IdxType parent, Item item, float min, float max,
                       float value, GUINode::onClickCallback onClick,
                       onValueChanged onValueChange);
  IdxType CreateRect();
  FontManager fmanager;
  Buffer itemStorageBuffer;
  Buffer drawOrderIdxsBuffer;
  std::vector<uint32_t> drawOrderIdxs =
      {}; // indices used to index the gpubuffer of Node:item, cheaper to
          // recompute the layouts
  std::unordered_map<gpuId, IdxType> propertiesUpdateQueue = {};
  IdxType rootNodeIdx;
  bool isDirty = false;
  std::vector<IdxType> itemsHovered = {};
  Pool<GUINode> pool{200};
  Pool<Item> itemPool{200};
  ShaderRuntimeParams runtimeParams = {};

private:
  IdxType setupNode(gui::IdxType pid, Item item, GUINode::StateType state,
                    GUINode::onClickCallback onClick = nullptr,
                    GUINode::onHoverCallback onHover = nullptr);
  RendererResource *resources = nullptr;
  Pipeline *mPipeline;
  BindingGroup mBindingGroup;
  Buffer mVertexBuffer;
  Buffer runtimeParamsBuffer;
};

}; // namespace gui
