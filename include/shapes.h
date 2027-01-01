#ifndef WEBGPUTEST_SHAPE_H
#define WEBGPUTEST_SHAPE_H

#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

#include <cstdint>
#include <vector>

#include "binding_group.h"
#include "glm/fwd.hpp"
#include "gpu_buffer.h"
#include "linegroup.h"
#include "mesh.h"
#include "model.h"
#include "pipeline.h"
#include "utils.h"

class Application;
class NewRenderPass;

struct LineEngine {
        struct alignas(16) LineSegment {
                glm::vec4 point;
                uint32_t transformationId;
                uint32_t isActive;
        };
        struct alignas(16) LineGroupProperty {
                glm::mat4 transformation;
                glm::vec4 color;
        };

        struct LineGroup {
                LineGroupProperty properties;
                glm::vec3 groupColor;
                std::vector<LineSegment> segment;
                uint32_t buffer_offset = 0;  // Starting index in the storage buffer
                bool dirty = true;           // Needs write to buffer?
        };
        void initialize(Application* app);
        void draw(Application* app, WGPURenderPassEncoder encoder);
        void executePass();
        uint32_t addLines(const std::vector<glm::vec4>& points, const glm::mat4& transformation = glm::mat4{1.0},
                          const glm::vec3& color = {0.0, 1.0, 0.0});
        ::LineGroup create(const std::vector<glm::vec4>& points, const glm::mat4& transformation = glm::mat4{1.0},
                           const glm::vec3& color = {0.0, 1.0, 0.0});
        void removeLines(uint32_t id);
        void setVisibility(uint32_t id, bool visibility);
        void updateLines(uint32_t id, const std::vector<glm::vec4>& newPoints);
        void updateLineTransformation(uint32_t id, const glm::mat4& trans);
        void updateLineColor(uint32_t id, const glm::vec3& color);

        std::array<float, 12> mLineInstance = {0, -0.5, 1, -0.5, 1, 0.5, 0, -0.5, 1, 0.5, 0, 0.5};
        WGPURenderPipeline mRenderPipeline;

        BindingGroup mBindGroup{};
        BindingGroup mCameraBindGroup{};
        Pipeline* mPipeline;
        Pipeline* mCirclePipeline;
        VertexBufferLayout mVertexBufferLayout;
        VertexBufferLayout mCircleBufferLayout;
        Buffer mVertexBuffer = {};

        Buffer mCircleVertexBuffer = {};
        Buffer mCircleIndexBuffer = {};

        std::vector<uint16_t> mCircleIndexData;
        std::vector<glm::vec3> mCircleVertexData;

        std::vector<WGPUBindGroupEntry> mBindingData;
        std::vector<WGPUBindGroupEntry> mCameraBindingData;
        Buffer mOffsetBuffer;
        Buffer mTransformationBuffer;
        NewRenderPass* mLineRenderingPass;

        std::unordered_map<uint32_t, LineGroup> mLineGroups;
        uint32_t mNextGroupId = 0;         // For assigning handles
        bool mGlobalDirty = false;         // Needs offset recalculation and potential buffer resize?
        uint32_t mMaxPoints = 300 * 1024;  // Initial capacity; grow as needed

    private:
        Application* mApp;
        void initCirclePipeline();
};

class Cube : public Model {
    public:
        Cube(Application* app);
        Model& uploadToGPU() override;
        Model& load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                    Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                    BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path,
                    WGPUBindGroupLayout layout) override;

        void update(float dt, float physicSimulating = true) override;

        void drawGraph(WGPURenderPassEncoder encoder, Node* node);
        void drawHirarchy(WGPURenderPassEncoder encoder) override;
        LineGroup wireFrame;
};

class Cylinder : public Model {
    public:
        Cylinder(Application* app);
        Model& uploadToGPU() override;
        Model& load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                    Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                    BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path,
                    WGPUBindGroupLayout layout) override;

        void update(float dt, float physicSimulating = true) override;

        void drawGraph(WGPURenderPassEncoder encoder, Node* node);
        void drawHirarchy(WGPURenderPassEncoder encoder) override;
        LineGroup wireFrame;
};

class Plane : public Model {
    public:
        Plane(Application* app);
        Model& uploadToGPU() override;
        Model& load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                    Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                    BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path,
                    WGPUBindGroupLayout layout) override;

        void update(float dt, float physicSimulating = true) override;

        void drawGraph(WGPURenderPassEncoder encoder, Node* node);
        void drawHirarchy(WGPURenderPassEncoder encoder) override;
        LineGroup wireFrame;
};

struct CubeLoader : public IModel {
        CubeLoader(Application* app);
        Model* getModel();
        void onLoad(Application* app, void* params);
};

struct CylinderLoader : public IModel {
        CylinderLoader(Application* app);
        Model* getModel();
        void onLoad(Application* app, void* params);
};

struct PlaneLoader : public IModel {
        PlaneLoader(Application* app);
        Model* getModel();
        void onLoad(Application* app, void* params);
};

#endif  // WEBGPUTEST_SHAPE_H
