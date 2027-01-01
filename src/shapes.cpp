#include "shapes.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <glm/fwd.hpp>
#include <limits>
#include <utility>
#include <vector>

#include "application.h"
#include "binding_group.h"
#include "glm/ext/scalar_constants.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "glm/trigonometric.hpp"
#include "linegroup.h"
#include "mesh.h"
#include "pipeline.h"
#include "utils.h"
#define GLM_ENABLE_EXPERIMENTAL
#include <webgpu/webgpu.h>

#include "glm/detail/qualifier.hpp"
#include "glm/ext/matrix_transform.hpp"
#include "glm/fwd.hpp"
#include "glm/gtx/string_cast.hpp"
#include "imgui.h"
#include "model.h"
#include "rendererResource.h"
#include "renderpass.h"
#include "wgpu_utils.h"

std::vector<uint16_t> generateCircleIndexBuffer() {
    std::vector<uint16_t> indices{};

    const uint8_t num_vertices = 64;
    for (uint8_t i = 0; i < num_vertices; ++i) {
        indices.push_back(0);
        indices.push_back(i + 1);
        indices.push_back(i + 2);
    }

    return indices;
}

std::vector<glm::vec3> generateCircleVertices() {
    std::vector<glm::vec3> points{};
    points.push_back(glm::vec3{0.0f});
    const uint8_t num_vertices = 64;
    const float radius = 0.25f;
    float steps = 4 * glm::pi<float>() / num_vertices;
    for (uint8_t i = 0; i < num_vertices; ++i) {
        points.push_back({radius * glm::cos(i * steps), radius * glm::sin(i * steps), 0.0f});
    }
    return points;
}

void LineEngine::initCirclePipeline() {
    mCircleBufferLayout.addAttribute(0, 0, WGPUVertexFormat_Float32x3)
        .configure(sizeof(glm::vec3), VertexStepMode::VERTEX);
}

void LineEngine::initialize(Application* app) {
    mApp = app;
    auto& resource = app->getRendererResource();

    mLineRenderingPass = new NewRenderPass{
        .mName = "Line Rendering render pass",
        .mColorAttachment = {mApp->mCurrentTargetView, nullptr, Color::LightBlue,
                             /*, StoreOp::Store, LoadOp::Load*/},
        .mDepthStencilAttachment = DepthStencilAttachment{mApp->mDepthTextureView, StoreOp::Store, LoadOp::Load, false,
                                                          StoreOp::Undefined, LoadOp::Undefined, false},
    };
    mLineRenderingPass->init();

    //// create attribute vector
    mBindGroup
        .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::STORAGE_READONLY,
                   mMaxPoints * sizeof(LineSegment))
        .addBuffer(1, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::STORAGE_READONLY,
                   mMaxPoints * sizeof(LineGroupProperty));
    mCameraBindGroup.addBuffer(0,  //
                               BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM,
                               sizeof(CameraInfo));
    initCirclePipeline();

    auto layout = mBindGroup.createLayout(resource, "line rendering bindgroup");
    auto camera_layout = mCameraBindGroup.createLayout(resource, "camera for line rendering bindgroup");

    mVertexBufferLayout.addAttribute(0, 0, WGPUVertexFormat_Float32x2)
        .configure(sizeof(glm::vec2), VertexStepMode::VERTEX);

    mPipeline = new Pipeline{{layout, camera_layout}, "Line Drawing pipeline"};

    mCirclePipeline = new Pipeline{{layout, camera_layout}, "Line joint Circle Drawing pipeline"};

    mPipeline->setVertexBufferLayout(mVertexBufferLayout.getLayout())
        .setShader(mApp->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "shaders/line_pass.wgsl", resource)
        .setVertexState()
        .setBlendState()
        .setPrimitiveState()
        .setColorTargetState(WGPUTextureFormat_BGRA8UnormSrgb)
        .setDepthStencilState(true, 0xFF, 0xFF, WGPUTextureFormat_Depth24PlusStencil8)
        .setFragmentState()
        .createPipeline(resource);

    mCirclePipeline->setVertexBufferLayout(mCircleBufferLayout.getLayout())
        .setShader(mApp->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "shaders/line_circle_pass.wgsl", resource)
        .setVertexState()
        .setBlendState()
        .setPrimitiveState()
        .setColorTargetState(WGPUTextureFormat_BGRA8UnormSrgb)
        .setDepthStencilState(true, 0xFF, 0xFF, WGPUTextureFormat_Depth24PlusStencil8)
        .setFragmentState()
        .createPipeline(resource);

    mOffsetBuffer.setSize(mMaxPoints * sizeof(LineSegment))
        .setLabel("Instancing Shader Storage Buffer for lines")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage)
        .setMappedAtCraetion(false)
        .create(&resource);

    mTransformationBuffer.setSize(mMaxPoints * sizeof(LineGroupProperty))
        .setLabel("Transformation storage for lines")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage)
        .setMappedAtCraetion(false)
        .create(&resource);

    mVertexBuffer.setSize(sizeof(mLineInstance))
        .setLabel("Single Line Instance Vertex Buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex)
        .setMappedAtCraetion()
        .create(&resource);

    mVertexBuffer.queueWrite(0, mLineInstance.data(), sizeof(mLineInstance));

    mCircleIndexData = generateCircleIndexBuffer();
    mCircleVertexData = generateCircleVertices();

    mCircleVertexBuffer.setSize(mCircleVertexData.size() * sizeof(glm::vec3))
        .setLabel("Single Circle Instance Vertex Buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex)
        .setMappedAtCraetion()
        .create(&resource);

    mCircleVertexBuffer.queueWrite(0, mCircleVertexData.data(), mCircleVertexData.size() * sizeof(glm::vec3));

    mCircleIndexBuffer.setSize(mCircleIndexData.size() * sizeof(uint16_t))
        .setLabel("Single Circle Index Buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Index)
        .setMappedAtCraetion()
        .create(&resource);

    mCircleIndexBuffer.queueWrite(0, mCircleIndexData.data(), mCircleIndexData.size() * sizeof(uint16_t));

    mBindingData.push_back({});
    mBindingData.push_back({});
    mBindingData[0] = {};
    mBindingData[0].nextInChain = nullptr;
    mBindingData[0].buffer = mOffsetBuffer.getBuffer();
    mBindingData[0].binding = 0;
    mBindingData[0].offset = 0;
    mBindingData[0].size = mMaxPoints * sizeof(LineSegment);

    mBindingData[1] = {};
    mBindingData[1].nextInChain = nullptr;
    mBindingData[1].buffer = mTransformationBuffer.getBuffer();
    mBindingData[1].binding = 1;
    mBindingData[1].offset = 0;
    mBindingData[1].size = mMaxPoints * sizeof(LineGroupProperty);

    mCameraBindingData.push_back({});
    mCameraBindingData[0].nextInChain = nullptr;
    mCameraBindingData[0].binding = 0;
    mCameraBindingData[0].buffer = app->getUniformBuffer().getBuffer();
    mCameraBindingData[0].offset = 0;
    mCameraBindingData[0].size = sizeof(CameraInfo);

    mBindGroup.create(resource, mBindingData);
    mCameraBindGroup.create(resource, mCameraBindingData);
}

void LineEngine::draw(Application* app, WGPURenderPassEncoder encoder) {
    // Calculate total points needed
    uint32_t totalPoints = 0;
    for (const auto& [id, group] : mLineGroups) {
        totalPoints += static_cast<uint32_t>(group.segment.size());
    }

    // Resize if needed
    // resizeBufferIfNeeded(app, totalPoints);

    // Recalculate offsets if structure changed
    if (mGlobalDirty) {
        uint32_t currentOffset = 0;
        for (auto& [id, group] : mLineGroups) {
            group.buffer_offset = currentOffset;
            currentOffset += static_cast<uint32_t>(group.segment.size());
            group.dirty = true;  // Force write since offset may have changed
        }
        mGlobalDirty = false;
    }

    // Write dirty groups to buffer
    WGPUQueue queue = app->getRendererResource().queue;
    for (auto& [id, group] : mLineGroups) {
        if (group.dirty && !group.segment.empty()) {
            uint64_t byteOffset = static_cast<uint64_t>(group.buffer_offset) * sizeof(LineSegment);
            uint64_t byteSize = group.segment.size() * sizeof(LineSegment);
            mOffsetBuffer.queueWrite(byteOffset, group.segment.data(), byteSize);
            // wgpuQueueWriteBuffer(queue, mOffsetBuffer.getBuffer(), byteOffset, group.segment.data(), byteSize);
            mTransformationBuffer.queueWrite(id * sizeof(LineGroupProperty), &group.properties,
                                             sizeof(LineGroupProperty));
            // wgpuQueueWriteBuffer(queue, mTransformationBuffer.getBuffer(), id * sizeof(LineGroupProperty),
            //                      &group.properties, sizeof(LineGroupProperty));
            group.dirty = false;
            // No need to set dirty=false here; do it after successful write if you add error handling
        }
    }

    // Bind groups (as before)
    wgpuRenderPassEncoderSetBindGroup(encoder, 0, mBindGroup.getBindGroup(), 0, nullptr);
    wgpuRenderPassEncoderSetBindGroup(encoder, 1, mCameraBindGroup.getBindGroup(), 0, nullptr);

    // Set pipeline and vertex buffer (as before)
    wgpuRenderPassEncoderSetPipeline(encoder, mPipeline->getPipeline());
    wgpuRenderPassEncoderSetVertexBuffer(encoder, 0, mVertexBuffer.getBuffer(), 0, sizeof(mLineInstance));

    // Draw each group separately
    for (const auto& [id, group] : mLineGroups) {
        uint32_t instanceCount = static_cast<uint32_t>(group.segment.size()) - 1;
        if (instanceCount > 0) {
            wgpuRenderPassEncoderDraw(encoder, 6, instanceCount, 0, group.buffer_offset);
        }
    }
}

void LineEngine::executePass() {
    {
        mLineRenderingPass->setColorAttachment(
            {mApp->mCurrentTargetView, nullptr, WGPUColor{0.52, 0.80, 0.92, 1.0}, StoreOp::Store, LoadOp::Load});
        mLineRenderingPass->setDepthStencilAttachment({mApp->mDepthTextureView, StoreOp::Store, LoadOp::Load, false,
                                                       StoreOp::Undefined, LoadOp::Undefined, false});
        mLineRenderingPass->init();

        WGPURenderPassEncoder render_pass_encoder = wgpuCommandEncoderBeginRenderPass(
            mApp->getRendererResource().commandEncoder, &mLineRenderingPass->mRenderPassDesc);
        draw(mApp, render_pass_encoder);
        wgpuRenderPassEncoderEnd(render_pass_encoder);
        wgpuRenderPassEncoderRelease(render_pass_encoder);
    }
}

// Returns a handle for the new group
uint32_t LineEngine::addLines(const std::vector<glm::vec4>& points, const glm::mat4& transformation,
                              const glm::vec3& color) {
    // Invalid cases
    if (points.size() < 2 || mNextGroupId >= 1024) {
        return std::numeric_limits<uint32_t>::max();
    }

    uint32_t id = mNextGroupId++;
    mLineGroups[id] = {{transformation, glm::vec4{color, 1.0}}, color, {}, 0, true};
    auto& segments = mLineGroups[id].segment;
    for (const auto& p : points) {
        segments.emplace_back(LineSegment{p, id, true});
    }
    mGlobalDirty = true;
    return id;
}

LineGroup LineEngine::create(const std::vector<glm::vec4>& points, const glm::mat4& transformation,
                             const glm::vec3& color) {
    ::LineGroup group;
    group.mId = addLines(std::move(points), std::move(transformation), std::move(color));
    group.mInitialized = group.mId < 1024;
    group.mLineEngine = this;
    return group;
}

// Remove a group by handle
void LineEngine::removeLines(uint32_t id) {
    if (mLineGroups.erase(id)) {
        mGlobalDirty = true;
    }
}

void LineEngine::setVisibility(uint32_t id, bool visibility) {
    auto it = mLineGroups.find(id);
    if (it == mLineGroups.end()) return;

    LineGroup& group = it->second;
    for (auto& p : group.segment) {
        p.isActive = visibility;
    }
    group.dirty = true;
}

void LineEngine::updateLines(uint32_t id, const std::vector<glm::vec4>& newPoints) {
    auto it = mLineGroups.find(id);
    if (it == mLineGroups.end()) return;

    LineGroup& group = it->second;
    bool sizeChanged = (newPoints.size() != group.segment.size());
    std::vector<LineSegment> segments;
    for (const auto& p : newPoints) {
        segments.emplace_back(LineSegment{p, id, true});
    }
    group.segment = segments;
    group.dirty = true;
    if (sizeChanged) {
        mGlobalDirty = true;
    }
}

void LineEngine::updateLineTransformation(uint32_t id, const glm::mat4& trans) {
    auto it = mLineGroups.find(id);
    if (it == mLineGroups.end()) {
        std::cout << "Failed to find the line group with id " << id << '\n';
        return;
    }
    LineGroup& group = it->second;
    group.properties.transformation = trans;
    group.dirty = true;
}

void LineEngine::updateLineColor(uint32_t id, const glm::vec3& color) {
    auto it = mLineGroups.find(id);
    mLineGroups.find(id);
    std::cout << id << std::endl;
    if (it == mLineGroups.end()) return;

    LineGroup& group = it->second;
    group.properties.color = glm::vec4{color, 1.0};
    group.groupColor = color;
    group.dirty = true;
}

/// Cube impl ---------------------------------------------
/// ------------------------------------------------------

Cube::Cube(Application* app) : Model(CoordinateSystem::Z_UP) {
    BaseModel::mName = "cube22";
    BaseModel::setType(ModelTypes::CODE);
    mRc = &app->getRendererResource();
}

Model& Cube::uploadToGPU() {
    for (auto& [_mat_id, mesh] : mFlattenMeshes) {
        mesh.mVertexBuffer.setLabel("Uniform buffer for object info")
            .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex)
            .setSize((mesh.mVertexData.size() + 1) * sizeof(VertexAttributes))
            .setMappedAtCraetion()
            .create(mRc);
        mesh.mVertexBuffer.queueWrite(0, mesh.mVertexData.data(), mesh.mVertexData.size() * sizeof(VertexAttributes));

        mesh.mIndexBuffer.setLabel("index buffer for object info")
            .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex | WGPUBufferUsage_Index)
            .setSize((mesh.mIndexData.size()) * sizeof(uint32_t))
            .setMappedAtCraetion()
            .create(mRc);
        mesh.mIndexBuffer.queueWrite(0, mesh.mIndexData.data(), mesh.mIndexData.size() * sizeof(uint32_t));
    }

    mRootNode = new Node{"terrain", glm::mat4{1.0}, nullptr, {}, {0}};
    return *this;
};

void Cube::drawGraph(WGPURenderPassEncoder encoder, Node* node) {
    internalDraw(encoder, node);

    for (auto* child : node->mChildrens) {
        drawGraph(encoder, child);
    }
}

void Cube::drawHirarchy(WGPURenderPassEncoder encoder) { Cube::drawGraph(encoder, mRootNode); }

Model& Cube::load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                  Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                  BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path, WGPUBindGroupLayout layout) {
    mRc = rc;
    mDefaultPipeline = defaultPipeline;
    Drawable::configure(mRc);

    mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
        .setSize(sizeof(glm::mat4))
        .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
        .create(mRc);

    mGlobalMeshTransformationData.push_back(glm::mat4{1.0});
    auto& databuffer = mGlobalMeshTransformationData;
    mGlobalMeshTransformationBuffer.queueWrite(0, databuffer.data(), sizeof(glm::mat4) * databuffer.size());

    auto& mesh = mFlattenMeshes[0];

    // 24 vertices (4 per face, 6 faces) to allow unique normals/UVs per face
    mesh.mVertexData = {
        // Front face (z = +0.5), normal = (0, 0, 1)
        {{-0.5f, -0.5f, 0.5f}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, 0.5f}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, 0.5f}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0.0f, 1.0f}},

        // Back face (z = -0.5), normal = (0, 0, -1)
        {{0.5f, -0.5f, -0.5f}, {0, 0, -1}, {0, 1, 0}, {-1, 0, 0}, {0, 1, 0}, {0.0f, 0.0f}},
        {{-0.5f, -0.5f, -0.5f}, {0, 0, -1}, {0, 1, 0}, {-1, 0, 0}, {0, 1, 0}, {1.0f, 0.0f}},
        {{-0.5f, 0.5f, -0.5f}, {0, 0, -1}, {0, 1, 0}, {-1, 0, 0}, {0, 1, 0}, {1.0f, 1.0f}},
        {{0.5f, 0.5f, -0.5f}, {0, 0, -1}, {0, 1, 0}, {-1, 0, 0}, {0, 1, 0}, {0.0f, 1.0f}},

        // Left face (x = -0.5), normal = (-1, 0, 0)
        {{-0.5f, -0.5f, -0.5f}, {-1, 0, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {0.0f, 0.0f}},
        {{-0.5f, -0.5f, 0.5f}, {-1, 0, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {1.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.5f}, {-1, 0, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, -0.5f}, {-1, 0, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {0.0f, 1.0f}},

        // Right face (x = +0.5), normal = (1, 0, 0)
        {{0.5f, -0.5f, 0.5f}, {1, 0, 0}, {1, 1, 0}, {0, 0, -1}, {0, 1, 0}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, -0.5f}, {1, 0, 0}, {1, 1, 0}, {0, 0, -1}, {0, 1, 0}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, -0.5f}, {1, 0, 0}, {1, 1, 0}, {0, 0, -1}, {0, 1, 0}, {1.0f, 1.0f}},
        {{0.5f, 0.5f, 0.5f}, {1, 0, 0}, {1, 1, 0}, {0, 0, -1}, {0, 1, 0}, {0.0f, 1.0f}},

        // Top face (y = +0.5), normal = (0, 1, 0)
        {{-0.5f, 0.5f, 0.5f}, {0, 1, 0}, {0, 1, 1}, {1, 0, 0}, {0, 0, -1}, {0.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {0, 1, 0}, {0, 1, 1}, {1, 0, 0}, {0, 0, -1}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, -0.5f}, {0, 1, 0}, {0, 1, 1}, {1, 0, 0}, {0, 0, -1}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, -0.5f}, {0, 1, 0}, {0, 1, 1}, {1, 0, 0}, {0, 0, -1}, {0.0f, 1.0f}},

        // Bottom face (y = -0.5), normal = (0, -1, 0)
        {{-0.5f, -0.5f, -0.5f}, {0, -1, 0}, {1, 0, 1}, {1, 0, 0}, {0, 0, 1}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, -0.5f}, {0, -1, 0}, {1, 0, 1}, {1, 0, 0}, {0, 0, 1}, {1.0f, 0.0f}},
        {{0.5f, -0.5f, 0.5f}, {0, -1, 0}, {1, 0, 1}, {1, 0, 0}, {0, 0, 1}, {1.0f, 1.0f}},
        {{-0.5f, -0.5f, 0.5f}, {0, -1, 0}, {1, 0, 1}, {1, 0, 0}, {0, 0, 1}, {0.0f, 1.0f}},
    };

    // 2 triangles per face, 6 faces = 36 indices
    mesh.mIndexData = {
        0,  1,  2,  0,  2,  3,   // Front
        4,  5,  6,  4,  6,  7,   // Back
        8,  9,  10, 8,  10, 11,  // Left
        12, 13, 14, 12, 14, 15,  // Right
        16, 17, 18, 16, 18, 19,  // Top
        20, 21, 22, 20, 22, 23,  // Bottom
    };
    min = glm::vec3{-0.5, -0.5, -0.5};
    max = glm::vec3{0.5, 0.5, 0.5};
    moveTo(glm::vec3{0.0, 0.0, 2});
    rotate({0.0, 0.0, 0.0}, 0.0);
    mScene = nullptr;

#ifdef WIREFRAME_ENABLED
    auto mesh_wireframe_lines = generateFromMesh(mesh.mIndexData, mesh.mVertexData);
    wireFrame = app->mLineEngine->create(mesh_wireframe_lines, mTransform.mTransformMatrix, glm::vec3{1.0, 0.0, 0.0});
#endif

    return *this;
}

void Cube::update(float dt, float physicSimulating) {
#ifdef WIREFRAME_ENABLED
    wireFrame.updateTransformation(mTransform.mTransformMatrix);
#endif
    Model::update(dt, physicSimulating);
    // if (mTransform.mDirty) {
    //     Drawable::getUniformBuffer().queueWrite(0, &mTransform.mObjectInfo, sizeof(ObjectInfo));
    //     for (auto& [id, mesh] : mFlattenMeshes) {
    //         mesh.mMaterialBuffer.queueWrite(0, &mesh.mMaterial, sizeof(ShaderMaterial));
    //     }
    //     mTransform.mDirty = false;
    // }
}

// Cylinder Impl
Cylinder::Cylinder(Application* app) : Model(CoordinateSystem::Z_UP) {
    BaseModel::mName = "cylinder";
    BaseModel::setType(ModelTypes::CODE);
    mRc = &app->getRendererResource();
}

Model& Cylinder::uploadToGPU() {
    for (auto& [_mat_id, mesh] : mFlattenMeshes) {
        mesh.mVertexBuffer.setLabel("Uniform buffer for object info")
            .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex)
            .setSize((mesh.mVertexData.size() + 1) * sizeof(VertexAttributes))
            .setMappedAtCraetion()
            .create(mRc);
        mesh.mVertexBuffer.queueWrite(0, mesh.mVertexData.data(), mesh.mVertexData.size() * sizeof(VertexAttributes));

        mesh.mIndexBuffer.setLabel("index buffer for object info")
            .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex | WGPUBufferUsage_Index)
            .setSize((mesh.mIndexData.size()) * sizeof(uint32_t))
            .setMappedAtCraetion()
            .create(mRc);
        mesh.mIndexBuffer.queueWrite(0, mesh.mIndexData.data(), mesh.mIndexData.size() * sizeof(uint32_t));
    }

    mRootNode = new Node{"terrain", glm::mat4{1.0}, nullptr, {}, {0}};
    return *this;
};

void Cylinder::drawGraph(WGPURenderPassEncoder encoder, Node* node) {
    internalDraw(encoder, node);

    for (auto* child : node->mChildrens) {
        drawGraph(encoder, child);
    }
}

void Cylinder::drawHirarchy(WGPURenderPassEncoder encoder) { Cylinder::drawGraph(encoder, mRootNode); }

Model& Cylinder::load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                      Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                      BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path,
                      WGPUBindGroupLayout layout) {
    mRc = rc;
    mDefaultPipeline = defaultPipeline;
    Drawable::configure(mRc);

    mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
        .setSize(sizeof(glm::mat4))
        .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
        .create(mRc);

    mGlobalMeshTransformationData.push_back(glm::mat4{1.0});
    auto& databuffer = mGlobalMeshTransformationData;
    mGlobalMeshTransformationBuffer.queueWrite(0, databuffer.data(), sizeof(glm::mat4) * databuffer.size());

    auto& mesh = mFlattenMeshes[0];

    int steps = 32;
    float step_degree = 360.0f / steps;

    std::vector<VertexAttributes> points{
        {{0.0f, 0.0f, -.5f}, {0, 0, -1}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0.0f, 0.0f}}};

    for (int i = 0; i < steps; ++i) {
        float d = glm::radians(i * step_degree);
        points.push_back(
            {{glm::cos(d) / 2.0, glm::sin(d) / 2.0, -.5f}, {0, 0, -1}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0.0f, 0.0f}});
    }

    points.push_back({{0.0, 0.0, .5f}, {0, 0, 1}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0.0f, 0.0f}});

    for (int i = 0; i < steps; ++i) {
        float d = glm::radians(i * step_degree);
        points.push_back(
            {{glm::cos(d) / 2.0, glm::sin(d) / 2.0, 0.5f}, {0, 0, 1}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0.0f, 0.0f}});
    }

    for (int i = 0; i < steps; ++i) {
        float d = glm::radians(i * step_degree);
        points.push_back({{glm::cos(d) / 2.0, glm::sin(d) / 2.0, -.5f},
                          {glm::cos(d), glm::sin(d), 0},
                          {1, 1, 1},
                          {1, 0, 0},
                          {0, 1, 0},
                          {0.0f, 0.0f}});
    }

    for (int i = 0; i < steps; ++i) {
        float d = glm::radians(i * step_degree);
        points.push_back({{glm::cos(d) / 2.0, glm::sin(d) / 2.0, 0.5f},
                          {glm::cos(d), glm::sin(d), 0},
                          {1, 1, 1},
                          {1, 0, 0},
                          {0, 1, 0},
                          {0.0f, 0.0f}});
    }

    mesh.mVertexData = points;

    // bottom base
    for (int i = 0; i < steps - 1; ++i) {
        mesh.mIndexData.push_back(0);
        mesh.mIndexData.push_back(i + 1);
        mesh.mIndexData.push_back(i + 2);
    }
    mesh.mIndexData.push_back(0);
    mesh.mIndexData.push_back(steps);
    mesh.mIndexData.push_back(1);

    // top base
    for (int i = steps + 1; i < steps * 2; ++i) {
        mesh.mIndexData.push_back(steps + 1);
        mesh.mIndexData.push_back(i + 1);
        mesh.mIndexData.push_back(i + 2);
    }
    mesh.mIndexData.push_back(steps + 1);
    mesh.mIndexData.push_back(steps * 2 + 1);
    mesh.mIndexData.push_back(steps + 2);

    // sides
    auto side_points_offset = 2 + 2 * steps;

    mesh.mIndexData.push_back(side_points_offset);
    mesh.mIndexData.push_back(side_points_offset + steps - 1);
    mesh.mIndexData.push_back(side_points_offset + steps * 2 - 1);

    for (int i = side_points_offset; i < side_points_offset + steps - 1; ++i) {
        mesh.mIndexData.push_back(i);
        mesh.mIndexData.push_back(i + 1);
        mesh.mIndexData.push_back(i + steps);

        mesh.mIndexData.push_back(i + 1);
        mesh.mIndexData.push_back(i + steps);
        mesh.mIndexData.push_back(i + steps + 1);
    }

    mesh.mIndexData.push_back(side_points_offset + steps);
    mesh.mIndexData.push_back(side_points_offset + steps * 2 - 1);
    mesh.mIndexData.push_back(side_points_offset);

    min = glm::vec3{-0.5, -0.5, -0.5};
    max = glm::vec3{0.5, 0.5, 0.5};
    moveTo(glm::vec3{0.0, 0.0, 2});
    rotate({0.0, 0.0, 0.0}, 0.0);
    mScene = nullptr;

#ifdef WIREFRAME_ENABLED
    auto mesh_wireframe_lines = generateFromMesh(mesh.mIndexData, mesh.mVertexData);
    wireFrame = app->mLineEngine->create(mesh_wireframe_lines, mTransform.mTransformMatrix, glm::vec3{1.0, 0.0, 0.0});
#endif

    return *this;
}

void Cylinder::update(float dt, float physicSimulating) {
#ifdef WIREFRAME_ENABLED
    wireFrame.updateTransformation(mTransform.mTransformMatrix);
#endif
    Model::update(dt, physicSimulating);
}

Plane::Plane(Application* app) : Model(CoordinateSystem::Z_UP) {
    BaseModel::mName = "plane";
    BaseModel::setType(ModelTypes::CODE);
    mRc = &app->getRendererResource();
    // mApp = app;
}

Model& Plane::uploadToGPU() {
    for (auto& [_mat_id, mesh] : mFlattenMeshes) {
        mesh.mVertexBuffer.setLabel("Uniform buffer for object info")
            .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex)
            .setSize((mesh.mVertexData.size() + 1) * sizeof(VertexAttributes))
            .setMappedAtCraetion()
            .create(mRc);
        mesh.mVertexBuffer.queueWrite(0, mesh.mVertexData.data(), mesh.mVertexData.size() * sizeof(VertexAttributes));

        mesh.mIndexBuffer.setLabel("index buffer for object info")
            .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex | WGPUBufferUsage_Index)
            .setSize((mesh.mIndexData.size()) * sizeof(uint32_t))
            .setMappedAtCraetion()
            .create(mRc);
        mesh.mIndexBuffer.queueWrite(0, mesh.mIndexData.data(), mesh.mIndexData.size() * sizeof(uint32_t));
    }

    mRootNode = new Node{"plane", glm::mat4{1.0}, nullptr, {}, {0}};
    return *this;
};

void Plane::drawGraph(WGPURenderPassEncoder encoder, Node* node) {
    internalDraw(encoder, node);

    for (auto* child : node->mChildrens) {
        drawGraph(encoder, child);
    }
}

void Plane::drawHirarchy(WGPURenderPassEncoder encoder) { Plane::drawGraph(encoder, mRootNode); }

Model& Plane::load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                   Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                   BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path, WGPUBindGroupLayout layout) {
    mRc = rc;
    mDefaultPipeline = defaultPipeline;
    Drawable::configure(mRc);

    mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
        .setSize(sizeof(glm::mat4))
        .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
        .create(mRc);

    mGlobalMeshTransformationData.push_back(glm::mat4{1.0});
    auto& databuffer = mGlobalMeshTransformationData;
    mGlobalMeshTransformationBuffer.queueWrite(0, databuffer.data(), sizeof(glm::mat4) * databuffer.size());

    auto& mesh = mFlattenMeshes[0];

    mesh.mVertexData = {
        {{0.5f, -0.5f, 0.0f}, {0, 1, 0}, {1, 1, 1}, {1, 0, 0}, {0, 0, -1}, {0.0f, 0.0f}},
        {{-0.5f, -0.5f, 0.0f}, {0, 1, 0}, {1, 1, 1}, {1, 0, 0}, {0, 0, -1}, {1.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.0f}, {0, 1, 0}, {1, 1, 1}, {1, 0, 0}, {0, 0, -1}, {1.0f, 1.0f}},
        {{0.5f, 0.5f, 0.0f}, {0, 1, 0}, {1, 1, 1}, {1, 0, 0}, {0, 0, -1}, {0.0f, 1.0f}},

    };

    // 2 triangles per face, 6 faces = 36 indices
    mesh.mIndexData = {
        0, 1, 2, 0, 2, 3,  // Front
    };
    min = glm::vec3{-0.5, -0.5, -0.01};
    max = glm::vec3{0.5, 0.5, 0.01};
    moveTo(glm::vec3{0.0, 0.0, 2});
    rotate({0.0, 0.0, 0.0}, 0.0);
    mScene = nullptr;

#ifdef WIREFRAME_ENABLED
    auto mesh_wireframe_lines = generateFromMesh(mesh.mIndexData, mesh.mVertexData);
    wireFrame = app->mLineEngine->create(mesh_wireframe_lines, mTransform.mTransformMatrix, glm::vec3{1.0, 0.0, 0.0});
#endif

    return *this;
}

void Plane::update(float dt, float physicSimulating) {
#ifdef WIREFRAME_ENABLED
    wireFrame.updateTransformation(mTransform.mTransformMatrix);
#endif
    Model::update(dt, physicSimulating);
}

CubeLoader::CubeLoader(Application* app) {
    mModel = new Cube{app};
    mModel->load("cube", &app->getRendererResource(), app->getPipeline(), app->mTextureRegistery,
                 &app->mDefaultTextureBindingGroup, &app->mBindingGroup, "", nullptr);
    mModel->uploadToGPU();
    mModel->createSomeBinding(&app->mDefaultBoneFinalTransformData, app->mBindGroupLayouts.data(), app->mDefaultDiffuse,
                              app->mDefaultMetallicRoughness, app->mDefaultNormalMap,
                              app->getDefaultTextureBindingData());
}

Model* CubeLoader::getModel() { return mModel; }

void CubeLoader::onLoad(Application* app, void* params) {
    (void)params;
    (void)app;
};

CylinderLoader::CylinderLoader(Application* app) {
    mModel = new Cylinder{app};
    mModel->load("cylinder", &app->getRendererResource(), app->getPipeline(), app->mTextureRegistery,
                 &app->mDefaultTextureBindingGroup, &app->mBindingGroup, "", nullptr);
    mModel->uploadToGPU();
    mModel->createSomeBinding(&app->mDefaultBoneFinalTransformData, app->mBindGroupLayouts.data(), app->mDefaultDiffuse,
                              app->mDefaultMetallicRoughness, app->mDefaultNormalMap,
                              app->getDefaultTextureBindingData());
}

Model* CylinderLoader::getModel() { return mModel; }

void CylinderLoader::onLoad(Application* app, void* params) {
    (void)params;
    (void)app;
};

PlaneLoader::PlaneLoader(Application* app) {
    mModel = new Plane{app};
    mModel->load("plane", &app->getRendererResource(), app->getPipeline(), app->mTextureRegistery,
                 &app->mDefaultTextureBindingGroup, &app->mBindingGroup, "", nullptr);
    mModel->uploadToGPU();
    mModel->createSomeBinding(&app->mDefaultBoneFinalTransformData, app->mBindGroupLayouts.data(), app->mDefaultDiffuse,
                              app->mDefaultMetallicRoughness, app->mDefaultNormalMap,
                              app->getDefaultTextureBindingData());
}

Model* PlaneLoader::getModel() { return mModel; }

void PlaneLoader::onLoad(Application* app, void* params) {
    (void)params;
    (void)app;
};
