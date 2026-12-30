#ifndef TEST_WGPU_UTILS_H
#define TEST_WGPU_UTILS_H

#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "camera.h"
#include "glm/ext.hpp"
#include "glm/glm.hpp"
#include "instance.h"
#include "model.h"
#include "model_registery.h"
#include "point_light.h"

namespace fs = std::filesystem;

// class Appliaction;  // forward declaration of the app class
struct LineEngine;
class LineGroup;
namespace physics {
class BoxCollider;
}

template <typename K, typename T>
class Registery;

void setDefault(WGPUDepthStencilState& depthStencilState);
void setDefault(WGPUStencilFaceState& stencilFaceState);

void setDefaultUseStencil(WGPUDepthStencilState& depthStencilState);
void setDefaultActiveStencil(WGPUDepthStencilState& depthStencilState);
void setDefaultActiveStencil2(WGPUDepthStencilState& depthStencilState);
void setDefault(WGPUBindGroupLayoutEntry& bindingLayout);
void setDefault(WGPULimits& limits);

struct DebugBox {
        glm::vec3 center{};
        glm::vec3 halfExtent{};
        LineGroup* debuglines = nullptr;
        void create(LineEngine* lineEngine, const glm::mat4& transformation, const glm::vec3& color);
        void update();
        void setPosition(const glm::vec3& m);
        glm::vec3 getPosition();

    private:
        LineEngine* mLineEngine = nullptr;
};

struct TransformProperties {
        glm::vec3 translation;
        glm::vec3 scale;
        glm::quat rotation;
};

TransformProperties decomposeTransformation(const glm::mat4& transformation);

struct Terrain {
        std::vector<VertexAttributes> vertices;
        std::vector<uint16_t> indices;

        Terrain& uploadToGpu(Application* app);
        /*
         * @brief Generate Terrain vertices and indices for the gridsize
         */
        Terrain& generate(size_t gridSize, uint8_t octaves, std::vector<glm::vec3>& output);
        void draw(Application* app, WGPURenderPassEncoder encoder, std::vector<WGPUBindGroupEntry>& bindingData);
        void createSomeBinding(Application* app);
        static float perlin(float x, float y);
        void update(Application* app, float dt);
        bool mDirty = true;

    private:
        WGPUBuffer mVertexBuffer;
        WGPUBuffer mIndexBuffer;
        std::vector<uint8_t> mPixels;
        WGPUTexture mTexture;
        WGPUTextureView mTextureView;

        glm::mat4 mScaleMatrix;
        glm::mat4 mTranslationMatrix;
        glm::mat4 mRotationMatrix;

        WGPUBindGroup mBindGroup;
        WGPUBuffer mUniformBuffer;

        WGPUBindGroup ggg = {};

        ObjectInfo mObjectInfo;

        uint32_t mGridSize = 0;
};

bool loadGeometry(const fs::path& path, std::vector<float>& pointData, std::vector<uint16_t>& indexData,
                  size_t dimensions);

enum class VertexStepMode {
    VERTEX = 0,
    INSTANCE,
    VERTEX_BUFFER_NOT_USED,
};

struct VertexBufferLayout {
        VertexBufferLayout& addAttribute(uint64_t offset, uint32_t location, WGPUVertexFormat format);
        WGPUVertexBufferLayout configure(uint64_t arrayStride, VertexStepMode stepMode);

        // Getters
        WGPUVertexBufferLayout getLayout();

    private:
        std::vector<WGPUVertexAttribute> mAttribs;
        WGPUVertexBufferLayout mLayout;
};

bool intersection(const glm::vec3& ray_origin, const glm::vec3& ray_dir, const glm::vec3& box_min,
                  const glm::vec3& box_max, glm::vec3* intersection_point = nullptr);

using SelectableObjects =
    std::variant<std::monostate, BaseModel*, physics::BoxCollider*, DebugBox*, Light*, SingleInstance>;

glm::vec3 screenCoordToCameraRay(Camera& camera, size_t width, size_t height, std::pair<size_t, size_t> mouseCoord);

SelectableObjects testIntersection(Camera& camera, size_t width, size_t height, std::pair<size_t, size_t> mouseCoord,
                                   const ModelRegistry::ModelContainer& models, std::vector<DebugBox*>&& debugBoxes);

BaseModel* testIntersection2(Camera& camera, size_t width, size_t height, std::pair<size_t, size_t> mouseCoord,
                             const std::vector<BaseModel*>& models);

float rayDotVector(Camera& camera, size_t width, size_t height, std::pair<size_t, size_t> mouseCoord,
                   const glm::vec3& vec);

glm::vec3 worldToClip(const glm::mat4& viewproj, const glm::vec3& vector);
glm::vec4 toClipSpace(size_t width, size_t height, const std::pair<size_t, size_t>& mouseCoord);

std::pair<bool, glm::vec3> testIntersectionWithBox(Camera& camera, size_t width, size_t height,
                                                   std::pair<size_t, size_t> mouseCoord, const glm::vec3& min,
                                                   const glm::vec3& max);
// Terrain generateTerrainVertices(size_t gridSize);
std::vector<glm::vec4> generateAABBLines(const glm::vec3& min, const glm::vec3& max);
std::vector<glm::vec4> generateCone();
std::vector<glm::vec4> generateBox(const glm::vec3& center = {0, 0, 0}, const glm::vec3& halfExtents = {1.0, 1.0, 1.0});
std::vector<glm::vec4> generateSphere(uint8_t numLong = 16, uint8_t numLat = 12, uint8_t numLongSegments = 8);
std::vector<glm::vec4> generateCapsule(float halfHeight, float factor = 1.0, uint8_t numLong = 16,
                                       uint8_t numLongSegments = 8);

std::vector<glm::vec4> generateLine();
std::vector<glm::vec4> generateFromMesh(const std::vector<uint32_t>& indices,
                                        const std::vector<VertexAttributes>& vertices);

glm::quat rotationBetweenVectors(glm::vec3 start, glm::vec3 dest);
void loadTextureFromFilesystem(Application* app);
std::shared_ptr<Texture> DrawTexturePicker(const char* label, std::shared_ptr<Texture>& slot,
                                           Registery<std::string, Texture>* registry);

std::filesystem::path normalizePath(Application* app, std::string& path);

std::vector<uint8_t> GenerateSoftCircleTexture(int size);
class PerfTimer {
    public:
        explicit PerfTimer(std::string_view label);
        ~PerfTimer();

    private:
        std::string_view mLabel;
        std::chrono::time_point<std::chrono::high_resolution_clock> mStart;
};

namespace Color {
inline glm::vec4 toVec4(WGPUColor c) { return glm::vec4{c.r, c.g, c.b, c.a}; }
constexpr WGPUColor LightBlue{0.52, 0.80, 0.92, 1.0};
constexpr WGPUColor Transparent{0.0, 0.0, 0.0, 0.0};
constexpr WGPUColor Red{1.0, 0.0, 0.0, 1.0};
constexpr WGPUColor Green{0.0, 1.0, 0.0, 1.0};
constexpr WGPUColor Blue{0.0, 0.0, 1.0, 1.0};
constexpr WGPUColor Yellow{1.0, 1.0, 0.0, 1.0};
constexpr WGPUColor Purple{0.5, 0.0, 0.5, 1.0};
constexpr WGPUColor Magenta{1.0, 0.0, 1.0, 1.0};
constexpr WGPUColor Black{0.0, 0.0, 0.0, 1.0};
constexpr WGPUColor Grey{0.1, 0.1, 0.1, 1.0};
constexpr WGPUColor White{1.0, 1.0, 1.0, 1.0};
}  // namespace Color

#endif  //  TEST_WGPU_UTILS_H
