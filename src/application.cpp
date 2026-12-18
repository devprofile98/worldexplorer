#include "application.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "animation.h"
#include "audio_engine.h"
#include "binding_group.h"
#include "camera.h"
#include "full_quad_converter.h"
#include "glm/detail/qualifier.hpp"
#include "glm/gtc/quaternion.hpp"
#include "glm/gtx/quaternion.hpp"
#include "glm/matrix.hpp"
#include "hdr_pass.h"
#include "mesh.h"
#include "particle_system.h"
#include "physics.h"
#include "renderpass.h"
#include "shapes.h"
#include "skybox.h"
#include "terrain.h"
#include "world.h"

#define GLM_ENABLE_EXPERIMENTAL
// #include <Jolt/Core/Factory.h>
#include <Jolt/Jolt.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_wgpu.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

#include <nfd.hpp>

#include "GLFW/glfw3.h"
#include "composition_pass.h"
#include "editor.h"
#include "frustum_culling.h"
#include "glm/ext/matrix_transform.hpp"
#include "glm/fwd.hpp"
#include "glm/geometric.hpp"
#include "glm/gtc/noise.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "glm/gtx/string_cast.hpp"
#include "glm/trigonometric.hpp"
#include "gpu_buffer.h"
#include "input_manager.h"
#include "instance.h"
#include "model.h"
#include "model_registery.h"
#include "pipeline.h"
#include "point_light.h"
#include "profiling.h"
#include "rendererResource.h"
#include "shadow_pass.h"
#include "shapes.h"
#include "terrain_pass.h"
#include "texture.h"
#include "transparency_pass.h"
#include "utils.h"
#include "water_pass.h"
#include "webgpu/webgpu.h"
#include "wgpu_utils.h"
#include "window.h"

extern BoneSocket* muzzleSocket;
glm::vec3 extern_position{0.0};

extern std::string selectedBone;

namespace {

bool cull_frustum = false;
bool simulate_particles = false;
bool show_physic_objects = true;
bool show_physic_debugs = false;
bool runPhysics = false;
bool physicSynced = false;
Model* selectedPhysicModel = nullptr;

float middle_plane_length = 11.0f;
float far_plane_length = 20.5f;
bool should_update_csm = true;
bool render_shadow = true;

FullQuadConverter* fqconverter;
Texture* shadow_converterd;

FullQuadConverter* fqconverter2;
Texture* shadow_converterd2;

WGPUSampler shadow_sampler;

}  // namespace

void loadModelFromFilesystem(World* world) {
    static bool open_popup = false;
    static nfdu8char_t* output;
    static const nfdpathset_t* paths;
    static char model_name[100];
    if (ImGui::Button("add Model")) {
        nfdresult_t result = NFD_OpenDialogMultipleU8(&paths, nullptr, 0, nullptr);
        if (result == NFD_OKAY) {
            puts("Success!");
            open_popup = true;

        } else if (result == NFD_CANCEL) {
            puts("User pressed cancel.");
        } else {
            printf("Error: %s\n", NFD_GetError());
        }
    }
    if (open_popup) {
        ImGui::OpenPopup("Import Settings");

        if (ImGui::BeginPopupModal("Import Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("Importing:\n%s", output);
            ImGui::Separator();

            static bool isAnimated = true;
            static int coordinate_system = 0;
            static CoordinateSystem cs = Z_UP;

            ImGui::InputText("Name", model_name, 100);
            ImGui::Checkbox("Is Animated", &isAnimated);
            if (ImGui::Combo("Coordinate System", &coordinate_system, "Z UP\0Y UP\0")) {
                switch (coordinate_system) {
                    case 0:
                        cs = Z_UP;
                        break;
                    case 1:
                        cs = Y_UP;
                        break;
                    default:
                        break;
                }
            }

            ImGui::Separator();
            if (ImGui::Button("Import")) {
                nfdpathsetsize_t listcount = 0;
                NFD_PathSet_GetCount(paths, &listcount);
                for (size_t i = 0; i < listcount; ++i) {
                    NFD_PathSet_GetPath(paths, i, &output);
                    std::cout << output << std::endl;

                    world->loadModel(ObjectLoaderParam{0,
                                                       model_name,
                                                       output,
                                                       isAnimated,
                                                       true,
                                                       cs,
                                                       std::array<float, 3>{0.0, 0.0, 0.0},
                                                       std::array<float, 3>{1.0, 1.0, 1.0},
                                                       std::array<float, 3>{0.0, 0.0, 0.0},
                                                       {},
                                                       "",
                                                       {},
                                                       MaterialList{},
                                                       MaterialPropsMap{}

                    });
                }

                ImGui::CloseCurrentPopup();
                open_popup = false;
                NFD_PathSet_Free(paths);
            }

            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                ImGui::CloseCurrentPopup();
                open_popup = false;
                NFD_PathSet_Free(paths);
            }

            ImGui::EndPopup();
        }
    }
}

WGPUTextureView getNextSurfaceTextureView(RendererResource& resources);
WGPULimits GetRequiredLimits(WGPUAdapter adapter);
bool initSwapChain(RendererResource& resources, uint32_t width, uint32_t height);

static LineGroup debuglinegroup;
static LineGroup instancedebuglinegroup;
static LineGroup spheredebuglines;
static LineGroup capsuledebuglines;
static LineGroup aabbDebugLines;

Application::Application(const char* runningBinaryPath, const std::string& sceneFile) {
    std::filesystem::path binary_path = std::filesystem::path(runningBinaryPath).parent_path();
    mBinaryPath = binary_path.string();
    mCWDPath = std::filesystem::current_path();
    mSceneFilePath = sceneFile;
}

WGPUTextureFormat Application::getTextureFormat() { return mSurfaceFormat; }

WGPUSampler Application::getDefaultSampler() { return mDefaultSampler; }

void Application::initializePipeline() {
    // ---------------------------- Render pipeline

#ifdef WEBGPU_BACKEND_WGPU
    shaderDesc.hintCount = 0;
    shaderDesc.hints = nullptr;
#endif

    // creating default diffuse texture
    mDefaultDiffuse = new Texture{mRendererResource->device, 1, 1, 4, TextureDimension::TEX_2D};
    WGPUTextureView default_diffuse_texture_view = mDefaultDiffuse->createView();
    mDefaultDiffuse->setDefaultTextureView(default_diffuse_texture_view);
    std::vector<uint8_t> texture_data = {255, 0, 255, 255};  // Purple color for Default texture color
    mDefaultDiffuse->setBufferData(texture_data);
    mDefaultDiffuse->uploadToGPU(mRendererResource->queue);

    // Creating default meatlic-roughness texture
    mDefaultMetallicRoughness = new Texture{mRendererResource->device, 1, 1, 4, TextureDimension::TEX_2D};
    WGPUTextureView default_metallic_roughness_texture_view = mDefaultMetallicRoughness->createView();
    mDefaultMetallicRoughness->setDefaultTextureView(default_metallic_roughness_texture_view);
    texture_data = {255, 120, 10, 255};
    mDefaultMetallicRoughness->setBufferData(texture_data);
    mDefaultMetallicRoughness->uploadToGPU(mRendererResource->queue);

    // Creating default normal-map texture
    mDefaultNormalMap = new Texture{mRendererResource->device, 1, 1, 4, TextureDimension::TEX_2D};
    WGPUTextureView default_normal_map_view = mDefaultNormalMap->createView();
    mDefaultNormalMap->setDefaultTextureView(default_normal_map_view);
    texture_data = {220, 220, 220, 255};
    mDefaultNormalMap->setBufferData(texture_data);
    mDefaultNormalMap->uploadToGPU(mRendererResource->queue);
    mTextureRegistery->addToRegistery("default normal", std::shared_ptr<Texture>(mDefaultNormalMap));

    auto& resource = getRendererResource();

    WGPUSamplerDescriptor samplerDesc = {};
    samplerDesc.addressModeU = WGPUAddressMode_Repeat;
    samplerDesc.addressModeV = WGPUAddressMode_Repeat;
    samplerDesc.addressModeW = WGPUAddressMode_ClampToEdge;
    samplerDesc.magFilter = WGPUFilterMode_Linear;
    samplerDesc.minFilter = WGPUFilterMode_Linear;
    samplerDesc.mipmapFilter = WGPUMipmapFilterMode_Linear;
    samplerDesc.lodMinClamp = 0.0f;
    samplerDesc.lodMaxClamp = 8.0f;
    samplerDesc.compare = WGPUCompareFunction_Undefined;
    samplerDesc.maxAnisotropy = 16.0;
    mDefaultSampler = wgpuDeviceCreateSampler(this->getRendererResource().device, &samplerDesc);

    WGPUSamplerDescriptor shadow_sampler_desc = {};
    shadow_sampler_desc.addressModeU = WGPUAddressMode_ClampToEdge;
    shadow_sampler_desc.addressModeV = WGPUAddressMode_ClampToEdge;
    shadow_sampler_desc.addressModeW = WGPUAddressMode_ClampToEdge;
    shadow_sampler_desc.magFilter = WGPUFilterMode_Linear;
    shadow_sampler_desc.minFilter = WGPUFilterMode_Linear;
    shadow_sampler_desc.mipmapFilter = WGPUMipmapFilterMode_Linear;
    shadow_sampler_desc.lodMinClamp = 0.0f;
    shadow_sampler_desc.lodMaxClamp = 8.0f;
    shadow_sampler_desc.compare = WGPUCompareFunction_Greater;
    shadow_sampler_desc.maxAnisotropy = 16;
    shadow_sampler = wgpuDeviceCreateSampler(this->getRendererResource().device, &shadow_sampler_desc);

    // Initializing Default bindgroups
    WGPUBindGroupLayout bind_group_layout =
        mBindingGroup
            .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, mUniformBuffer)
            .addBuffer(1, BindGroupEntryVisibility::FRAGMENT, BufferBindingType::UNIFORM,
                       mLightManager->getCountBuffer())
            .addSampler(2, BindGroupEntryVisibility::FRAGMENT, SampleType::Filtering, mDefaultSampler)
            .addBuffer(3, BindGroupEntryVisibility::FRAGMENT, BufferBindingType::UNIFORM, mDirectionalLightBuffer)
            .addBuffer(4, BindGroupEntryVisibility::FRAGMENT, BufferBindingType::UNIFORM, mLightBuffer)
            .addBuffer(5, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, mShadowCascadeCnt)
            .addTexture(6, BindGroupEntryVisibility::FRAGMENT, TextureSampleType::DEPTH, TextureViewDimension::ARRAY_2D,
                        nullptr)
            .addBuffer(7, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM,
                       mLightSpaceTransformation)
            .addSampler(8, BindGroupEntryVisibility::FRAGMENT, SampleType::Compare, shadow_sampler)
            .addBuffer(9, BindGroupEntryVisibility::VERTEX, BufferBindingType::STORAGE_READONLY,
                       mInstanceManager->getInstancingBuffer())
            .addBuffer(10, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, mTimeBuffer)
            .createLayout(resource, "binding group layout");

    /* Default textures for the render pass, if a model doenst have textures, these will be used */
    WGPUBindGroupLayout texture_bind_group_layout =
        mDefaultTextureBindingGroup
            .addTexture(0, BindGroupEntryVisibility::FRAGMENT, TextureSampleType::FLAOT, TextureViewDimension::VIEW_2D,
                        default_diffuse_texture_view)
            .addTexture(1, BindGroupEntryVisibility::FRAGMENT, TextureSampleType::FLAOT, TextureViewDimension::VIEW_2D,
                        default_metallic_roughness_texture_view)
            .addTexture(2, BindGroupEntryVisibility::VERTEX_FRAGMENT, TextureSampleType::FLAOT,
                        TextureViewDimension::VIEW_2D, default_normal_map_view)
            .createLayout(resource, "default texture bindgroup layout");

    /* Default camera index buffer
     * Each render pass could have its own camear index to use a different camera in shader
     * */
    mDefaultCameraIndex.setLabel("defualt camera index buffer")
        .setMappedAtCraetion()
        .setSize(sizeof(uint32_t))
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .create(mRendererResource);

    static uint32_t cidx = 0;
    mDefaultCameraIndex.queueWrite(&cidx);

    WGPUBindGroupLayout camera_bind_group_layout =
        mDefaultCameraIndexBindgroup
            .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, mDefaultCameraIndex)
            .createLayout(resource, "default camera index bindgroup layout");

    WGPUBindGroupLayout clipplane_bind_group_layout =
        mDefaultClipPlaneBG
            .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, mDefaultClipPlaneBuf)
            .createLayout(resource, "default clip plane bindgroup layout");

    WGPUBindGroupLayout visible_bind_group_layout =
        mDefaultVisibleBuffer
            .addBuffer(0, BindGroupEntryVisibility::VERTEX, BufferBindingType::STORAGE_READONLY, mVisibleIndexBuffer)
            .createLayout(resource, "default visible index layout");

    /* Default Object Detail bindgroup*/
    BindingGroup object_information;
    WGPUBindGroupLayout obj_transform_layout =
        object_information
            .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, sizeof(ObjectInfo))
            .addBuffer(1, BindGroupEntryVisibility::VERTEX, BufferBindingType::UNIFORM, 100 * sizeof(glm::mat4))
            .addBuffer(2, BindGroupEntryVisibility::VERTEX, BufferBindingType::STORAGE_READONLY, 0)
            .createLayout(resource, "Object Tranformation Matrix uniform");

    BindingGroup default_mesh_information;
    WGPUBindGroupLayout default_mesh_mat_layout =
        default_mesh_information
            .addBuffer(0, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, sizeof(ShaderMaterial))
            .addBuffer(1, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, sizeof(uint32_t))
            .addBuffer(2, BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM, sizeof(WindParams))
            .createLayout(resource, "mesh material Matrix uniform");

    mBindGroupLayouts = {bind_group_layout,        obj_transform_layout,        texture_bind_group_layout,
                         camera_bind_group_layout, clipplane_bind_group_layout, visible_bind_group_layout,
                         default_mesh_mat_layout};

    mPipeline = new Pipeline{{bind_group_layout, mBindGroupLayouts[1], mBindGroupLayouts[2], mBindGroupLayouts[3],
                              mBindGroupLayouts[4], mBindGroupLayouts[5], mBindGroupLayouts[6]},
                             "standard pipeline"};

    mShadowPass = new ShadowPass{this, "Shadow pass"};
    mShadowPass->createRenderPass(WGPUTextureFormat_RGBA8Unorm, 3);

    {
        auto& dd = mBindingGroup.getBindingData();
        dd[6] = {};
        dd[6].nextInChain = nullptr;
        dd[6].binding = 6;
        dd[6].textureView = mShadowPass->getShadowMapView();
    }

    mPipeline->defaultConfiguration(
        resource, mSurfaceFormat, WGPUTextureFormat_Depth24Plus,
        (getBinaryPathAbsolute() / ".." / "resources" / "shaders" / "shader.wgsl").string().c_str());
    setDefaultActiveStencil(mPipeline->getDepthStencilState());
    mPipeline->setColorTargetState(WGPUTextureFormat_RGBA16Float);
    mPipeline->setDepthStencilState(mPipeline->getDepthStencilState());
    mPipeline->createPipeline(resource);

    mHDRPipeline = new Pipeline{{bind_group_layout, mBindGroupLayouts[1], mBindGroupLayouts[2], mBindGroupLayouts[3],
                                 mBindGroupLayouts[4], mBindGroupLayouts[5], mBindGroupLayouts[6]},
                                "standard hdr pipeline"};
    mHDRPipeline->defaultConfiguration(
        resource, mSurfaceFormat, WGPUTextureFormat_Depth24Plus,
        (getBinaryPathAbsolute() / ".." / "resources" / "shaders" / "shader.wgsl").string().c_str());
    setDefaultActiveStencil(mPipeline->getDepthStencilState());
    mHDRPipeline->setDepthStencilState(mPipeline->getDepthStencilState());
    mHDRPipeline->createPipeline(resource);

    mStenctilEnabledPipeline =
        new Pipeline{{bind_group_layout, mBindGroupLayouts[1], mBindGroupLayouts[2], mBindGroupLayouts[3],
                      mBindGroupLayouts[4], mBindGroupLayouts[5], mBindGroupLayouts[6]},
                     "Draw outline pipe"};
    mStenctilEnabledPipeline
        ->defaultConfiguration(
            resource, mSurfaceFormat, WGPUTextureFormat_Depth24PlusStencil8,
            (getBinaryPathAbsolute() / ".." / "resources" / "shaders" / "shader.wgsl").string().c_str())
        .createPipeline(resource);

    /* Initializing Render Passes */
    mDepthPrePass = new DepthPrePass{this, "Depth PrePass", mDepthTextureView};
    mDepthPrePass->createRenderPass(WGPUTextureFormat_RGBA8Unorm);

    m3DviewportPass = new ViewPort3DPass{this, "ViewPort 3D Render Pass"};

    createHDRTexture();
    initDepthBuffer();

    m3DviewportPass->create(mSurfaceFormat);

    mOutlinePass = new OutlinePass{this, "Outline Render Pass"};
    mOutlinePass->create(mSurfaceFormat, mDepthTextureViewDepthOnly);

    mHDRpp = new HDRPipeline{this, "hdr pipeline"};
    // mWaterRenderPass = new WaterPass{this, "Water pass"};
    // mWaterRenderPass->createRenderPass(WGPUTextureFormat_BGRA8UnormSrgb);

    /*mTransparencyPass = new TransparencyPass{this};*/
    /*mTransparencyPass->initializePass();*/
    /**/
    /*mCompositionPass = new CompositionPass{this};*/
    /*mCompositionPass->initializePass();*/

    /* Initializing Binding Data for bindgroups */

    mBindingGroup.create(resource, mBindingGroup.getBindingData());
    mDefaultTextureBindingGroup.create(resource, mDefaultTextureBindingGroup.getBindingData());
    mDefaultCameraIndexBindgroup.create(resource, mDefaultCameraIndexBindgroup.getBindingData());
    mDefaultClipPlaneBG.create(resource, mDefaultClipPlaneBG.getBindingData());
    mDefaultVisibleBuffer.create(resource, mDefaultVisibleBuffer.getBindingData());

    mSkybox = new SkyBox{this, getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "skybox"};
}

// Initializing Vertex Buffers
void Application::initializeBuffers() {
    // initialize The instancing buffer
    mLightManager = LightManager::init(this);
    mInstanceManager = new InstanceManager{mRendererResource, sizeof(InstanceData) * 100000 * 10, 100000};

    mUniformBuffer.setLabel("MVP matrices matrix")
        .setSize(sizeof(CameraInfo) * 10)
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .setMappedAtCraetion()
        .create(mRendererResource);

    mUniforms.time = 0;
    mUniforms.color = {0.0f, 1.0f, 0.4f, 1.0f};
    mUniformBuffer.queueWrite(&mUniforms);

    mDirectionalLightBuffer.setLabel("Directional light buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .setSize(sizeof(LightingUniforms))
        .setMappedAtCraetion()
        .create(mRendererResource);

    mLightSpaceTransformation.setLabel("Light space transform buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .setSize(sizeof(Scene) * 5)
        .setMappedAtCraetion()
        .create(mRendererResource);

    mLightingUniforms.directions = {glm::vec4{0.5, 1.0, 1.0, 1.0}, glm::vec4{0.2, 0.4, 0.3, 1.0}};
    mLightingUniforms.colors = {glm::vec4{0.99, 1.0, 0.88, 1.0}, glm::vec4{0.6, 0.9, 1.0, 1.0}};
    mDirectionalLightBuffer.queueWrite(&mLightingUniforms);

    mLightBuffer.setLabel("Lights Buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .setSize(sizeof(Light) * 10)
        .setMappedAtCraetion(false)
        .create(mRendererResource);

    mLightManager->uploadToGpu(this, mLightBuffer.getBuffer());

    setupComputePass(this, mInstanceManager->getInstancingBuffer().getBuffer());

    mDefaultBoneFinalTransformData.setLabel("default bone final transform")
        .setSize(100 * sizeof(glm::mat4))
        .setUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst)
        .setMappedAtCraetion(false)
        .create(mRendererResource);

    static std::vector<glm::mat4> bones;
    bones.reserve(100);
    for (int i = 0; i < 100; i++) {
        bones.emplace_back(glm::mat4{1.0});
    }
    mDefaultBoneFinalTransformData.queueWrite(bones.data());

    mDefaultMeshGlobalTransformData.setLabel("default global mesh transform")
        .setSize(20 * sizeof(glm::mat4))
        .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
        .setMappedAtCraetion(false)
        .create(mRendererResource);

    // Create Default clip plane buffer
    mDefaultClipPlaneBuf.setMappedAtCraetion()
        .setLabel("default cilp plane buffer")
        .setSize(sizeof(glm::vec4))
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .create(mRendererResource);

    mDefaultClipPlaneBuf.queueWrite(glm::value_ptr(mDefaultPlane));

    mTimeBuffer.setLabel("time buffer")
        .setSize(sizeof(float))
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .create(mRendererResource);

    mShadowCascadeCnt.setLabel("number of cascades buffer")
        .setSize(sizeof(uint32_t))
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .create(mRendererResource);
}

void Application::onResize() {
    size_t width = mWindow->mWindowSize.x;
    size_t height = mWindow->mWindowSize.y;
    setWindowSize(width, height);

    // Terminate in reverse order
    terminateDepthBuffer();
    terminateSwapChain();

    // Re-init
    initSwapChain(getRendererResource(), width, height);
    createHDRTexture();
    initDepthBuffer();

    // mOutlinePass->mTextureView = mDepthTexture->createViewDepthOnly();
    auto desc = mDepthTexture->getTextureDescriptor();
    mOutlinePass->mTextureView = mDepthTexture->createView({.base = 0,
                                                            .count = 1,
                                                            .baseMip = 0,
                                                            .MipLevelCount = desc.mipLevelCount,
                                                            .format = WGPUTextureFormat_Depth24Plus,
                                                            .aspect = WGPUTextureAspect_DepthOnly});
    mOutlinePass->createSomeBinding();

    mHDRpp->onResize();

    mCamera.update(mUniforms, width, height);
}

void onWindowResize(GLFWwindow* window, int width, int height) {
    // We know that even though from GLFW's point of view this is
    // "just a pointer", in our case it is always a pointer to an
    // instance of the class `Application`
    auto that = reinterpret_cast<Application*>(glfwGetWindowUserPointer(window));
    that->setWindowSize(width, height);

    // Call the actual class-member callback
    if (that != nullptr) that->onResize();
}

static float last_frame_time = 0.0;
bool Application::initialize(const char* windowName, uint16_t width, uint16_t height) {
    // Creating the window
    mWindow = new Window<GLFWwindow>();
    mWindow->mName = windowName;
    mWindow->mWindowSize = {width, height};
    mWindow->mResizeCallback = [&]() {
        this->setWindowSize(mWindow->mWindowSize.x, mWindow->mWindowSize.y);
        this->onResize();
    };
    auto res = mWindow->create({width, height});

    if (!res.has_value()) {
        std::cout << "Faield to create windows\n";
        return false;
    }

    GLFWwindow* provided_window = res.value();

    WGPUInstanceDescriptor desc = {};
    desc.nextInChain = nullptr;

    // We create the instance using this descriptor
    WGPUInstance instance = wgpuCreateInstance(&desc);
    // We can check whether there is actually an instance created
    if (!instance) {
        std::cerr << "Could not initialize WebGPU!" << std::endl;
        return 1;
    }

    //   UserData user_data;
    WGPUSurface provided_surface{};
    std::cout << glfwGetPlatform() << std::endl;
    provided_surface = glfwCreateWindowWGPUSurface(instance, provided_window);

    setWindowSize(mWindow->mWindowSize.x, mWindow->mWindowSize.y);

    auto adapter = requestAdapterSync(instance, provided_surface);
    std::cout << std::format("WGPU instance: {:p} {:p} {:p}", (void*)instance, (void*)adapter, (void*)provided_surface)
              << std::endl;
    // Release wgpu instance
    // wgpuInstanceRelease(instance);

    inspectAdapter(adapter);
    inspectFeatures(adapter);
    inspectProperties(adapter);

    // requesting device from adaptor
    WGPUDevice render_device;
    render_device = requestDeviceSync(adapter, GetRequiredLimits(adapter));
    inspectDevice(render_device);

    // relase the adapter
    WGPUQueue render_queue = getDeviceQueue(render_device);

    mRendererResource = new RendererResource{};

    // initialize RenderResources
    this->getRendererResource().device = render_device;
    this->getRendererResource().queue = render_queue;
    this->getRendererResource().surface = provided_surface;
    this->getRendererResource().window = provided_window;

    mTextureRegistery = new Registery<std::string, Texture>{};
    mTextureRegistery->mLoader.device = render_device;

    initializeMipmapCompute(&getRendererResource(),
                            getBinaryPathAbsolute() / ".." / "resources" / "shaders" / "mipmap.wgsl");

    mMaterialRegistery = new MaterialRegistery{};

    // Configuring the surface
    WGPUSurfaceConfiguration surface_configuration = {};
    surface_configuration.nextInChain = nullptr;
    // Configure the texture created for swap chain
    auto [w_width, w_height] = getWindowSize();
    surface_configuration.width = w_width;
    surface_configuration.height = w_height;
    surface_configuration.usage = WGPUTextureUsage_RenderAttachment;

    WGPUSurfaceCapabilities capabilities = {};
    std::cout << std::format("Successfuly initialized GLFW and the surface is {:p}",
                             (void*)this->getRendererResource().surface)
              << std::endl;
    wgpuSurfaceGetCapabilities(this->getRendererResource().surface, adapter, &capabilities);
    surface_configuration.format = capabilities.formats[0];
    std::cout << "Surface texture format is : " << surface_configuration.format << std::endl;
    mSurfaceFormat = capabilities.formats[0];
    wgpuSurfaceCapabilitiesFreeMembers(capabilities);

    surface_configuration.viewFormatCount = 0;
    surface_configuration.viewFormats = nullptr;
    surface_configuration.device = this->getRendererResource().device;
    surface_configuration.presentMode = WGPUPresentMode_Fifo;
    surface_configuration.alphaMode = WGPUCompositeAlphaMode_Auto;

    wgpuSurfaceConfigure(this->getRendererResource().surface, &surface_configuration);
    wgpuAdapterRelease(adapter);

    initializeBuffers();
    initializePipeline();

    audioEngine = new AudioEngine{};
    audioEngine->init();

    mLineEngine = new LineEngine{};
    mLineEngine->initialize(this);

    mEditor = new Editor{this};

    // Set up Callbacks
    // TODO refactor these into their own files
    glfwSetWindowUserPointer(mWindow->getWindow(), this);  // set user pointer to be used in the callback function
    glfwSetFramebufferSizeCallback(mWindow->getWindow(), onWindowResize);
    glfwSetCursorPosCallback(mWindow->getWindow(), InputManager::handleMouseMove);
    glfwSetMouseButtonCallback(mWindow->getWindow(), InputManager::handleButton);
    glfwSetScrollCallback(mWindow->getWindow(), InputManager::handleScroll);
    glfwSetKeyCallback(mWindow->getWindow(), InputManager::handleKeyboard);

    initGui();

    auto& input_manager = InputManager::instance();
    input_manager.mMouseMoveListeners.push_back(&mEditor->gizmo);
    input_manager.mMouseButtonListeners.push_back(&mEditor->gizmo);
    input_manager.mMouseMoveListeners.push_back(&mEditor->editorIO);
    input_manager.mMouseButtonListeners.push_back(&mEditor->editorIO);

    Screen::instance().initialize(this);

    physics::prepareJolt();

    mParticleSystemsManager = new ParticleSystemsManager{};

    mWorld = new World{this, mSceneFilePath};

    // create and hide debug lines
    debuglinegroup = mLineEngine->create(generateBox(), glm::mat4{0.0}, {0.2, 0.0, 8.0}).updateVisibility(false);
    instancedebuglinegroup =
        mLineEngine->create(generateBox(), glm::mat4{0.0}, {0.2, 0.0, 8.0}).updateVisibility(false);

    spheredebuglines =
        mLineEngine->create(generateSphere(), glm::mat4{0.0}, glm::vec3{0.5, 0.5, 0.0}).updateVisibility(false);

    capsuledebuglines = mLineEngine->create(generateCapsule(0.05f, 0.1f), glm::mat4{0.0}, glm::vec3{0.5, 0.5, 0.0})
                            .updateVisibility(false);

    aabbDebugLines = mLineEngine->create(generateBox(), glm::mat4{1.0}, {0.8, 0.5, 0.0}).updateVisibility(false);

    debugbox.create(mLineEngine, glm::mat4{0.0}, glm::vec3{1.0});

    mCamera = Camera{{-0.0f, -0.0f, 0.0f}, glm::vec3{0.8f}, {1.0, 0.0, 0.0}, 0.0};
    mUniforms.setCamera(mCamera);

    mWorld->loadWorld();
    last_frame_time = glfwGetTime();

    // particle_system = new ParticleSystem{this};

    NFD_Init();

    // static nfdu8filteritem_t filters[2] = {{"Source code", "c,cpp,cc"}, {"Headers", "h,hpp"}};
    fqconverter = new FullQuadConverter{};
    fqconverter->initialize(this, mShadowPass->getTextureView(0, 1), shadow_sampler);

    fqconverter2 = new FullQuadConverter{};
    fqconverter2->initialize(this, mShadowPass->getTextureView(1, 1), shadow_sampler);

    shadow_converterd = new Texture{getRendererResource().device,
                                    256,
                                    256,
                                    4,
                                    TextureDimension::TEX_2D,
                                    WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                                    WGPUTextureFormat_BGRA8Unorm,
                                    1,
                                    "shadow converted texture"};
    shadow_converterd->setDefaultTextureView(shadow_converterd->createView());

    shadow_converterd2 = new Texture{getRendererResource().device,
                                     256,
                                     256,
                                     4,
                                     TextureDimension::TEX_2D,
                                     WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                                     WGPUTextureFormat_BGRA8Unorm,
                                     1,
                                     "shadow converted texture"};
    shadow_converterd2->setDefaultTextureView(shadow_converterd2->createView());

    return true;
}

void Application::mainLoop() {
    double time = glfwGetTime();
    glfwPollEvents();

    ZoneScopedNC("Main Render Loop", 0x0000FF);

    {
        ZoneScopedNC("polling events", 0xF0F0F0);
        glfwPollEvents();
    }

    double delta_time = time - last_frame_time;
    last_frame_time = time;
    mWorld->delta = delta_time;

    {
        float ttt = time;
        mTimeBuffer.queueWrite(&ttt);
    }

    {
        // PerfTimer timer{"loop timer"};
        ZoneScopedNC("next surface", 0xFFFA00);
        mCurrentTargetView = getNextSurfaceTextureView(getRendererResource());
        if (mCurrentTargetView == nullptr) {
            return;
        }
    }

    if (runPhysics) {
        if (!physicSynced) {
            for (const auto& model : ModelRegistry::instance().getLoadedModel(Visibility_User)) {
                if (model->mPhysicComponent != nullptr) {
                    model->mTransform.mEulerRotation.x *= -1.0f;
                    model->mTransform.mEulerRotation.z *= -1.0f;

                    glm::vec3 euler_radians = glm::radians(model->mTransform.mEulerRotation);

                    model->mTransform.mOrientation = glm::normalize(glm::quat(euler_radians));

                    model->mTransform.mRotationMatrix = glm::toMat4(model->mTransform.mOrientation);
                    physics::syncPhysicsFromRender(model->getName(), model->mTransform, model->mPhysicComponent);

                    if (model->instance != nullptr) {
                        auto* ins = model->instance;
                        for (size_t i = 0; i < ins->getInstanceCount(); ++i) {
                            if (ins->mPhysicsComponents[i] != nullptr) {
                                physics::syncPhysicsFromRender(ins->mPositions[i],
                                                               glm::quat(glm::radians(ins->mRotation[i])),
                                                               ins->mPhysicsComponents[i].get());
                            }
                        }
                    }
                }
            }
        }
        physicSynced = true;
        physics::JoltLoop(delta_time);
    } else {
        physicSynced = false;
        // for (const auto& model : ModelRegistry::instance().getLoadedModel(Visibility_User)) {
        //     if (model->mPhysicComponent != nullptr && model->mPhysicComponent->colliderType != ColliderType::TriList)
        //     {
        //         if (model->instance != nullptr) {
        //             auto* ins = model->instance;
        //             for (size_t i = 0; i < ins->getInstanceCount(); ++i) {
        //                 if (ins->mPhysicsComponents[i] != nullptr) {
        // physics::syncPhysicsFromRender(ins->mPositions[i],
        //                                glm::quat(glm::radians(ins->mRotation[i])),
        //                                ins->mPhysicsComponents[i].get());
        //                 }
        //             }
        //         }
        //     }
        // }
    }

    {
        // PerfTimer timer{"tick"};
        std::unordered_map<Model*, bool> calculated_transformation;
        for (auto* model : ModelRegistry::instance().getLoadedModel(Visibility_User)) {
            // First update model transformation based on their socket property. if they are socket to other models
            model->updateSocketTransformation(calculated_transformation);

            // Update heirarchy, if a model is child to another model
            reinterpret_cast<BaseModel*>(model)->updateHirarchy();

            // Update physics and other systems like animations
            model->update(this, delta_time, runPhysics);
        }
    }

    if (mSelectedModel != nullptr) {
        auto [min, max] = mSelectedModel->getWorldSpaceAABB();
        aabbDebugLines.updateLines(generateAABBLines(min, max));
    }

    if (show_physic_objects) {
        for (auto& collider : physics::PhysicSystem::mColliders) {
            auto t = collider.getTransformation();
            collider.getDebugLines()->updateTransformation(t);
        }

        if (selectedPhysicModel != nullptr) {
            auto* physic_model = selectedPhysicModel->mPhysicComponent;
            if (physic_model != nullptr) {
                if (physic_model->mDebugLines.has_value()) {
                    {
                        physic_model->mDebugLines.value().updateVisibility(true);
                    }

                    {
                        if (selectedPhysicModel->instance != nullptr) {
                            auto* ins = selectedPhysicModel->instance;
                            for (size_t i = 0; i < ins->getInstanceCount(); ++i) {
                                if (!ins->mHasPhysic[i]) {
                                    continue;
                                }
                                auto [pos, rot] =
                                    physics::getPositionAndRotationyId(ins->mPhysicsComponents[i]->bodyId);

                                auto& debuglines = ins->mPhysicsComponents[i]->mDebugLines.value();

                                debuglines
                                    .updateTransformation(glm::translate(glm::mat4{1.0}, pos) * glm::toMat4(rot) *
                                                          glm::scale(glm::mat4{1.0}, debuglines.getScaleFatcor()))
                                    .updateVisibility(true);
                            }
                        }
                    }

                } else {
                    auto [min, max] = selectedPhysicModel->getPhysicsAABB();
                    auto half_extent = (max - min) * 0.5f;
                    auto [pos, rot] = physics::getPositionAndRotationyId(physic_model->bodyId);
                    debuglinegroup
                        .updateTransformation(glm::translate(glm::mat4{1.0}, pos) * glm::toMat4(rot) *
                                              glm::scale(glm::mat4{1.0}, half_extent))
                        .updateVisibility(true);
                }
            }
        }
    }

    // create a commnad encoder
    WGPUCommandEncoderDescriptor encoder_descriptor = {};
    encoder_descriptor.nextInChain = nullptr;
    encoder_descriptor.label = createStringViewC("command encoder descriptor");
    WGPUCommandEncoder encoder =
        wgpuDeviceCreateCommandEncoder(this->getRendererResource().device, &encoder_descriptor);
    this->getRendererResource().commandEncoder = encoder;

    auto corners = getFrustumCornersWorldSpace(mCamera.getProjection(), mCamera.getView());

    // Dispaching Compute shaders to cull everything that is outside the frustum
    // -------------------------------------------------------------------------
    auto fp = create2FrustumPlanes(corners);
    getFrustumPlaneBuffer().queueWrite(0, fp.data(), sizeof(FrustumPlanesUniform));

    if (cull_frustum) {
        // runFrustumCullingTask(this, encoder);
    }
    mipmap::createMipMapComputShader(this);

    // -------------------------------------------------------------------------

    // ---------------- 1 - Preparing for shadow pass ---------------
    // The first pass is the shadow pass, only based on the opaque objects
    if (render_shadow) {
        if (should_update_csm) {
            auto all_scenes = mShadowPass->createFrustumSplits(
                corners,
                {{0.0, middle_plane_length},
                 {middle_plane_length - 2.0f, middle_plane_length + far_plane_length},
                 {middle_plane_length + far_plane_length - 2.0f, middle_plane_length + far_plane_length + 100}});
            // });

            uint32_t cascades_count = all_scenes.size();
            mShadowCascadeCnt.queueWrite(0, &cascades_count, sizeof(uint32_t));
            mLightSpaceTransformation.queueWrite(0, all_scenes.data(), sizeof(Scene) * all_scenes.size());
        }

        ZoneScoped;
        mShadowPass->sunDir = mLightingUniforms.directions[0];
        mShadowPass->renderAllCascades(encoder);
    }
    //
    //-------------- End of shadow pass
    auto* actor = mWorld->actor;
    if (!mEditor->mEditorActive && actor != nullptr && actor->mInputHandler != nullptr) {
        actor->mInputHandler->handleAttachedCamera(actor, &mCamera);
    }

    mUniforms.setCamera(mCamera);
    mUniformBuffer.queueWrite(&mUniforms);

    // mWaterRenderPass->drawWater();
    // for (const auto& model : ModelRegistry::instance().getLoadedModel(Visibility_User)) {
    //     if (model->mName == "human") {
    //     }
    // }

    // Depth pre-pass to reduce number of overdraws
    {
        WGPURenderPassEncoder render_pass_encoder = wgpuCommandEncoderBeginRenderPass(encoder, &mDepthPrePass->mDesc);
        wgpuRenderPassEncoderSetPipeline(render_pass_encoder, mDepthPrePass->getPipeline()->getPipeline());
        wgpuRenderPassEncoderSetBindGroup(render_pass_encoder, 0, mBindingGroup.getBindGroup(), 0, nullptr);

        wgpuRenderPassEncoderSetBindGroup(render_pass_encoder, 3, mDefaultCameraIndexBindgroup.getBindGroup(), 0,
                                          nullptr);
        wgpuRenderPassEncoderSetBindGroup(render_pass_encoder, 4, mDefaultClipPlaneBG.getBindGroup(), 0, nullptr);
        wgpuRenderPassEncoderSetBindGroup(render_pass_encoder, 5, mDefaultVisibleBuffer.getBindGroup(), 0, nullptr);

        {
            // PerfTimer timer{"test"};
            wgpuRenderPassEncoderSetPipeline(render_pass_encoder, mDepthPrePass->getPipeline()->getPipeline());
            // for (const auto& model : ModelRegistry::instance().getLoadedModel(ModelVisibility::Visibility_User)) {
            // model->drawHirarchy(this, render_pass_encoder);
            // }
        }

        wgpuRenderPassEncoderEnd(render_pass_encoder);
        wgpuRenderPassEncoderRelease(render_pass_encoder);
    }
    // ----------------------------------------------

    // ---- Skybox and PBR render pass
    // WGPUQuerySetDescriptor querySetDesc{};
    // querySetDesc.type = WGPUQueryType_Timestamp;
    // querySetDesc.count = 4;  // e.g., 2 passes * 2 timestamps each
    // WGPUQuerySet querySet = wgpuDeviceCreateQuerySet(getRendererResource().device, &querySetDesc);

    NewRenderPass render_pass{
        .mName = "skybox and pbr render pass",
        .mColorAttachment = {mHDRTexture->getTextureView(), nullptr, Color::LightBlue, StoreOp::Store, LoadOp::Clear},
        .mDepthStencilAttachment = DepthStencilAttachment{mDepthTextureView, StoreOp::Store, LoadOp::Load, false,
                                                          StoreOp::Store, LoadOp::Load, false}

    };
    render_pass.init();
    render_pass.beginPass(&render_pass, encoder, [&](WGPURenderPassEncoder encoder) {
        glm::mat4 viewNoTranslation = glm::mat4(glm::mat3(mUniforms.viewMatrix));
        glm::mat4 mvp = mUniforms.projectMatrix * viewNoTranslation;
        wgpuRenderPassEncoderSetPipeline(encoder, mSkybox->getPipeline()->getPipeline());
        wgpuRenderPassEncoderSetBindGroup(encoder, 0, mSkybox->mBindingGroup.getBindGroup(), 0, nullptr);
        mSkybox->draw(this, encoder, mvp);
        int32_t stencilReferenceValue = 240;
        wgpuRenderPassEncoderSetStencilReference(encoder, stencilReferenceValue);

        wgpuRenderPassEncoderSetBindGroup(encoder, 3, mDefaultCameraIndexBindgroup.getBindGroup(), 0, nullptr);
        wgpuRenderPassEncoderSetBindGroup(encoder, 4, mDefaultClipPlaneBG.getBindGroup(), 0, nullptr);
        wgpuRenderPassEncoderSetBindGroup(encoder, 5, mDefaultVisibleBuffer.getBindGroup(), 0, nullptr);

        {
            // {
            ZoneScopedNC("Color Pass", 0xFF);
            std::vector<Model*> opaques;
            std::vector<Model*> transparents;
            for (const auto& model : ModelRegistry::instance().getLoadedModel(ModelVisibility::Visibility_User)) {
                if (model->isTransparent()) {
                    transparents.push_back(model);
                } else {
                    opaques.push_back(model);
                }
                if (model->mBehaviour != nullptr && model != mWorld->actor) {
                    model->mBehaviour->onTick(model, delta_time);
                }
            }
            for (const auto& model : opaques) {
                wgpuRenderPassEncoderSetPipeline(encoder, model->getPipeline(this)->getPipeline());
                model->drawHirarchy(this, encoder);
            }

            // sorting transparent models
            glm::vec3 camera_pos = mCamera.getPos();
            // Sort transparent models back to front (farthest first)
            std::sort(transparents.begin(), transparents.end(), [&](const Model* a, const Model* b) {
                glm::vec3 pos_a = a->mTransform.mPosition;
                glm::vec3 pos_b = b->mTransform.mPosition;

                float dist_a = glm::length2(pos_a - camera_pos);
                float dist_b = glm::length2(pos_b - camera_pos);

                return dist_a > dist_b;  // farthest first
            });

            for (const auto& model : transparents) {
                std::cout << "rendering transparent objects\n";
                wgpuRenderPassEncoderSetPipeline(encoder, model->getPipeline(this)->getPipeline());
                model->drawHirarchy(this, encoder);
            }
        }

        wgpuRenderPassEncoderEnd(encoder);
    });

    mHDRpp->executePass();

    // wgpuQuerySetRelease(querySet);
    // ---------------------------------------------------------------------
    if (!mEditor->mDebuglinesEnabled) {
        mLineEngine->executePass();
    }
    // ---------------------------------------------------------------------
    if (!mEditor->mEditorActive && actor != nullptr && actor->mInputHandler != nullptr) {
        actor->mBehaviour->onTick(static_cast<Model*>(actor), delta_time);
    }

    mParticleSystemsManager->run(delta_time);
    // ---------------------------------------------------------------------
    // mWaterRenderPass->waterBlend();
    // ---------------------------------------------------------------------
    // mTerrainPass->executePass();
    // ---------------------------------------------------------------------

    {
        NewRenderPass render_pass{
            .mName = "render pass",
            .mColorAttachment = {mCurrentTargetView, nullptr, Color::LightBlue, StoreOp::Store, LoadOp::Load},
            .mDepthStencilAttachment = DepthStencilAttachment{mDepthTextureView, StoreOp::Store, LoadOp::Load, false,
                                                              StoreOp::Store, LoadOp::Load, false}

        };
        render_pass.init();

        render_pass.beginPass(&render_pass, encoder, [&](WGPURenderPassEncoder encoder) {
            wgpuRenderPassEncoderSetPipeline(encoder, m3DviewportPass->getPipeline()->getPipeline());
            wgpuRenderPassEncoderSetBindGroup(encoder, 3, mDefaultCameraIndexBindgroup.getBindGroup(), 0, nullptr);
            wgpuRenderPassEncoderSetBindGroup(encoder, 4, mDefaultClipPlaneBG.getBindGroup(), 0, nullptr);
            wgpuRenderPassEncoderSetBindGroup(encoder, 5, mDefaultVisibleBuffer.getBindGroup(), 0, nullptr);
            updateGui(encoder, delta_time);
            wgpuRenderPassEncoderEnd(encoder);
        });
    }

    // outline pass
    // mOutlinePass->setColorAttachment(
    //     {mCurrentTargetView, nullptr, WGPUColor{0.52, 0.80, 0.92, 1.0}, StoreOp::Store, LoadOp::Load});
    // mOutlinePass->setDepthStencilAttachment({mDepthTextureView, StoreOp::Undefined, LoadOp::Undefined, false,
    //                                          StoreOp::Undefined, LoadOp::Undefined, true, 0.0});
    // mOutlinePass->init();
    //
    // WGPURenderPassEncoder outline_pass_encoder =
    //     wgpuCommandEncoderBeginRenderPass(encoder, mOutlinePass->getRenderPassDescriptor());
    // wgpuRenderPassEncoderSetStencilReference(outline_pass_encoder, stencilReferenceValue);
    //
    // wgpuRenderPassEncoderSetBindGroup(outline_pass_encoder, 3,
    // mOutlinePass->mDepthTextureBindgroup.getBindGroup(), 0,
    //                                   nullptr);
    // wgpuRenderPassEncoderSetBindGroup(outline_pass_encoder, 4, mDefaultCameraIndexBindgroup.getBindGroup(), 0,
    // nullptr);
    //
    // for (const auto& [name, model] : ModelRegistry::instance().getLoadedModel(ModelVisibility::Visibility_User))
    // {
    //     if (model->isSelected()) {
    //         wgpuRenderPassEncoderSetPipeline(outline_pass_encoder, mOutlinePass->getPipeline()->getPipeline());
    //         model->draw(this, outline_pass_encoder, mBindingData);
    //     }
    // }
    //
    // wgpuRenderPassEncoderEnd(outline_pass_encoder);
    // wgpuRenderPassEncoderRelease(outline_pass_encoder);

    fqconverter->executePass(shadow_converterd);
    fqconverter2->executePass(shadow_converterd2);

    // if (mWorld->actor == nullptr) {
    if (mEditor->mEditorActive) {
        ZoneScopedNC("3D viewport and loader", 0xF0F00F);
        // 3D editor elements pass
        m3DviewportPass->execute(encoder);
    }
    // polling if any model loading process is done and append it to loaded model list
    ModelRegistry::instance().tick(this);

    mTextureRegistery->mLoader.fetchQueue();

    // ------------ 3- Transparent pass
    // Calculate the Accumulation Buffer from the transparent object, this pass does not draw
    // on the render Target
    /*auto transparency_pass_desc = mTransparencyPass->getRenderPassDescriptor();*/
    /*mTransparencyPass->mRenderPassDepthStencilAttachment.view = mDepthTextureView;*/
    /*WGPURenderPassEncoder transparency_pass_encoder =*/
    /*    wgpuCommandEncoderBeginRenderPass(encoder, transparency_pass_desc);*/
    /*wgpuRenderPassEncoderSetPipeline(transparency_pass_encoder,
     * mTransparencyPass->getPipeline()->getPipeline());*/

    /*mShadowPass->setupScene({1.0f, 1.0f, 4.0f});*/
    /*mTransparencyPass->render(mLoadedModel, transparency_pass_encoder, mDepthTextureView);*/

    /*wgpuRenderPassEncoderEnd(transparency_pass_encoder);*/
    /*wgpuRenderPassEncoderRelease(transparency_pass_encoder);*/

    // ------------ 4- Composition pass
    // In this pass we will compose the result from opaque pass and the transparent pass
    /*auto ssbo_buffers = mTransparencyPass->getSSBOBuffers();*/
    /*mCompositionPass->setSSBOBuffers(ssbo_buffers.first, ssbo_buffers.second);*/
    /*mCompositionPass->mRenderPassDepthStencilAttachment.view = mDepthTextureView;*/
    /*mCompositionPass->mRenderPassColorAttachment.view = mCurrentTargetView;*/
    /*auto composition_pass_desc = mCompositionPass->getRenderPassDescriptor();*/
    /*WGPURenderPassEncoder composition_pass_encoder = wgpuCommandEncoderBeginRenderPass(encoder,
     * composition_pass_desc);*/
    /*wgpuRenderPassEncoderSetPipeline(composition_pass_encoder, mCompositionPass->getPipeline()->getPipeline());*/

    /*mCompositionPass->render(mLoadedModel, composition_pass_encoder, &render_pass_color_attachment);*/

    /*wgpuRenderPassEncoderEnd(composition_pass_encoder);*/
    /*wgpuRenderPassEncoderRelease(composition_pass_encoder);*/

    static WGPUCommandBufferDescriptor command_buffer_descriptor = {};
    command_buffer_descriptor.nextInChain = nullptr;
    command_buffer_descriptor.label = {"command buffer", WGPU_STRLEN};
    WGPUCommandBuffer command = wgpuCommandEncoderFinish(encoder, &command_buffer_descriptor);

    {
        ZoneScopedNC("terrain for refraction", 0x00F00F);
        wgpuDevicePoll(this->getRendererResource().device, true, nullptr);
    }
    wgpuQueueSubmit(this->getRendererResource().queue, 1, &command);

    // wgpuQueueOnSubmittedWorkDone(this->getRendererResource().queue, cbinfo);
    wgpuCommandBufferRelease(command);
    wgpuCommandEncoderRelease(encoder);

    wgpuTextureViewRelease(mCurrentTargetView);

#ifndef __EMSCRIPTEN__
    wgpuSurfacePresent(this->getRendererResource().surface);
#endif

#if defined(WEBGPU_BACKEND_DAWN)
    wgpuDeviceTick(device);
#elif defined(WEBGPU_BACKEND_WGPU)
    wgpuDevicePoll(device, false, nullptr);
#endif
    // std::cout << "Perf timer shows " << std::endl;
}

void Application::terminate() {
    wgpuBufferRelease(mLightBuffer.getBuffer());
    wgpuBufferRelease(mUniformBuffer.getBuffer());
    terminateGui();
    wgpuRenderPipelineRelease(mPipeline->getPipeline());
    wgpuSurfaceUnconfigure(this->getRendererResource().surface);
    wgpuQueueRelease(this->getRendererResource().queue);
    wgpuSurfaceRelease(this->getRendererResource().surface);
    wgpuDeviceRelease(this->getRendererResource().device);
    glfwDestroyWindow(this->getRendererResource().window);
    glfwTerminate();
}

bool Application::isRunning() { return !glfwWindowShouldClose(this->getRendererResource().window); }

WGPUTextureView getNextSurfaceTextureView(RendererResource& resources) {
    WGPUSurfaceTexture surface_texture = {};
    wgpuSurfaceGetCurrentTexture(resources.surface, &surface_texture);
    if (surface_texture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
        surface_texture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        return nullptr;
    }

    WGPUTextureViewDescriptor descriptor = {};
    descriptor.nextInChain = nullptr;
    descriptor.label = createStringViewC("surface texture view");
    descriptor.format = wgpuTextureGetFormat(surface_texture.texture);
    descriptor.dimension = WGPUTextureViewDimension_2D;
    descriptor.baseMipLevel = 0;
    descriptor.mipLevelCount = 1;
    descriptor.baseArrayLayer = 0;
    descriptor.arrayLayerCount = 1;
    descriptor.aspect = WGPUTextureAspect_All;

    return wgpuTextureCreateView(surface_texture.texture, &descriptor);
}

WGPULimits GetRequiredLimits(WGPUAdapter adapter) {
    WGPULimits supported_limits = {};
    supported_limits.nextInChain = nullptr;
    wgpuAdapterGetLimits(adapter, &supported_limits);

    WGPULimits required_limits = {};
    setDefault(required_limits);

    required_limits.maxVertexAttributes = 10;
    required_limits.maxVertexBuffers = 1;
    required_limits.maxBufferSize = 134217728;  // 1000000 * sizeof(VertexAttributes);
    required_limits.maxVertexBufferArrayStride = sizeof(VertexAttributes);
    required_limits.maxSampledTexturesPerShaderStage = 8;
    // required_limits.maxInterStageShaderComponents = 116;

    // Binding groups
    required_limits.maxBindGroups = 7;
    required_limits.maxUniformBuffersPerShaderStage = 7;
    required_limits.maxUniformBufferBindingSize = 2048 * 4;  // 16 * 4 * sizeof(float);

    required_limits.maxTextureDimension1D = 4096;
    required_limits.maxTextureDimension2D = 4096;
    required_limits.maxTextureArrayLayers = 6;
    required_limits.maxSamplersPerShaderStage = 2;

    return required_limits;
}

bool initSwapChain(RendererResource& resources, uint32_t width, uint32_t height) {
    WGPUSurfaceConfiguration surface_configuration = {};
    // Configure the texture created for swap chain
    surface_configuration.nextInChain = nullptr;
    surface_configuration.width = width;
    surface_configuration.height = height;
    surface_configuration.usage = WGPUTextureUsage_RenderAttachment;
    surface_configuration.format = WGPUTextureFormat_BGRA8UnormSrgb;
    surface_configuration.viewFormatCount = 0;
    surface_configuration.viewFormats = nullptr;
    surface_configuration.device = resources.device;
    surface_configuration.presentMode = WGPUPresentMode_Fifo;
    surface_configuration.alphaMode = WGPUCompositeAlphaMode_Auto;

    wgpuSurfaceConfigure(resources.surface, &surface_configuration);
    return resources.surface != nullptr;
}

void Application::terminateSwapChain() {
    // wgpuSurfaceRelease(this->getRendererResource().surface);
}

bool Application::initDepthBuffer() {
    WGPUTextureFormat depth_texture_format = WGPUTextureFormat_Depth24PlusStencil8;
    mDepthTexture = new Texture{this->getRendererResource().device,
                                static_cast<uint32_t>(mWindow->mWindowSize.x),
                                static_cast<uint32_t>(mWindow->mWindowSize.y),
                                4,
                                TextureDimension::TEX_2D,
                                WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                                depth_texture_format,
                                1,
                                "Standard depth texture"};

    // Create the view of the depth texture manipulated by the rasterizer
    // mDepthTextureView = mDepthTexture->createViewDepthStencil();
    mDepthTextureView = mDepthTexture->createView(
        Texture::ViewDesc{.base = 0,
                          .count = 1,
                          .baseMip = 0,
                          .MipLevelCount = mDepthTexture->getTextureDescriptor().mipLevelCount,
                          .format = WGPUTextureFormat_Depth24PlusStencil8});

    mDepthTexture->setDefaultTextureView(mDepthTextureView);

    mDepthPrePass->getRenderDesc(mDepthTextureView);
    m3DviewportPass->initTargets();

    mDepthTextureViewDepthOnly = mDepthTexture->createView(
        {.label = "Depth-Only View", .format = WGPUTextureFormat_Depth24Plus, .aspect = WGPUTextureAspect_DepthOnly});

    return mDepthTextureView != nullptr;
}

bool Application::createHDRTexture() {
    WGPUTextureFormat hdrFormat = WGPUTextureFormat_RGBA16Float;

    // Create / recreate the HDR texture with same dimensions as window/swapchain
    if (mHDRTexture) {
        delete mHDRTexture;
    }

    mHDRTexture = new Texture{getRendererResource().device,
                              static_cast<uint32_t>(mWindow->mWindowSize.x),
                              static_cast<uint32_t>(mWindow->mWindowSize.y),
                              4,
                              TextureDimension::TEX_2D,
                              WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,  // important: both
                              hdrFormat,
                              1,  // sampleCount
                              "HDR Color Texture"};

    mHDRTexture->setDefaultTextureView(mHDRTexture->createView());
    return true;
}

void Application::terminateDepthBuffer() {
    wgpuTextureViewRelease(mDepthTextureView);
    wgpuTextureDestroy(mDepthTexture->getTexture());
    delete mDepthTexture;
}

// called in onInit
bool Application::initGui() {
    static ImGui_ImplWGPU_InitInfo imgui_device{};
    imgui_device.Device = this->getRendererResource().device;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.MouseDoubleClickTime = 2.0f;
    io.MouseDoubleClickMaxDist = 10.0f;

    // Setup Platform/Renderer backends
    ImGui_ImplGlfw_InitForOther(this->getRendererResource().window, true);
    ImGui_ImplWGPU_InitInfo init_info;
    init_info.Device = this->getRendererResource().device;
    init_info.NumFramesInFlight = 3;
    init_info.RenderTargetFormat = WGPUTextureFormat_BGRA8UnormSrgb;
    // init_info.RenderTargetFormat = WGPUTextureFormat_RGBA16Float;
    init_info.DepthStencilFormat = WGPUTextureFormat_Depth24PlusStencil8;
    ImGui_ImplWGPU_Init(&init_info);
    return true;
}

void Application::terminateGui() {
    ImGui_ImplGlfw_Shutdown();
    ImGui_ImplWGPU_Shutdown();
}  // called in onFinish

void Application::updateGui(WGPURenderPassEncoder renderPass, double time) {
    // Start the Dear ImGui frame
    ImGui_ImplWGPU_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    ImGuiIO& io = ImGui::GetIO();
    io.MouseDoubleClickTime = 2.0f;
    io.MouseDoubleClickMaxDist = 10.0f;
    if (!mEditor->mEditorActive) {
        // if (!true) {
        // io.ClearInputKeys();
        ImGui::EndFrame();
        return;
    }
    if (mEditor->mEditorActive) {
        mEditor->renderEditor();
    }

    if (ImGui::BeginTabBar("ObjectTabs")) {
        if (ImGui::BeginTabItem("Scene")) {
            ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", time * 1000.0f, 1.0 / time);

            ImGui::Checkbox("simulate particles", &simulate_particles);

            if (ImGui::CollapsingHeader("Cameras", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::DragFloat("z-near", &mCamera.mZnear, 1.0, 0.0, 180.0f) ||
                    ImGui::DragFloat("z-far", &mCamera.mZfar, 1.0, 0.0, 1000.0f) ||
                    ImGui::DragFloat("FOV", &mCamera.mFov, 0.1, 0.0, 1000.0f)) {
                    mCamera.update(mUniforms, mWindow->mWindowSize.x, mWindow->mWindowSize.y);
                }

                if (ImGui::Button("Reset to default Params")) {
                    mCamera.mFov = 60.0f;
                    mCamera.mZnear = 0.01f;
                    mCamera.mZfar = 200.0f;
                    mCamera.update(mUniforms, mWindow->mWindowSize.x, mWindow->mWindowSize.y);
                }

                ImGui::Checkbox("cull frustum", &cull_frustum);
            }

            if (ImGui::CollapsingHeader("Sun", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::SliderFloat("frustum split factor", &middle_plane_length, 1.0, 100);
                ImGui::SliderFloat("far split factor", &far_plane_length, 1.0, 200);
                // ImGui::SliderFloat("visualizer", &mUniforms.time, -1.0, 1.0);
            }
            ImGui::Checkbox("shoud update csm", &should_update_csm);
            ImGui::Text("\nClip Plane");

            if (ImGui::CollapsingHeader("Skybox", ImGuiTreeNodeFlags_DefaultOpen)) {
            }

            if (ImGui::CollapsingHeader("Add Resources", ImGuiTreeNodeFlags_DefaultOpen)) {
                loadModelFromFilesystem(mWorld);
                loadTextureFromFilesystem(this);
            }
            if (ImGui::DragFloat4("clip plane:", glm::value_ptr(mDefaultPlane))) {
                mDefaultClipPlaneBuf.queueWrite(glm::value_ptr(mDefaultPlane));
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Objects")) {
            ImGui::BeginChild("ScrollableList", ImVec2(0, 200),
                              ImGuiChildFlags_Border | ImGuiChildFlags_ResizeX | ImGuiChildFlags_ResizeY);

            for (const auto& item : ModelRegistry::instance().getLoadedModel(Visibility_User)) {
                // Create a unique ID for each selectable item based on its unique item.id
                ImGui::PushID((void*)item);

                if (ImGui::Selectable(item->getName().c_str(),
                                      mSelectedModel && item->getName() == mSelectedModel->getName())) {
                    ImGui::Text("%s", item->getName().c_str());

                    if (mSelectedModel) {
                        mSelectedModel->selected(false);
                    }
                    mSelectedModel = item;
                    mSelectedModel->selected(true);
                }

                ImGui::PopID();  // Pop the unique ID for this item
            }
            ImGui::EndChild();  // End the scrollable list

            if (mSelectedModel) {
                ImGui::Text("Model: %s, Meshes: %zu", mSelectedModel->getName().c_str(),
                            mSelectedModel->mFlattenMeshes.size());

#ifdef DEVELOPMENT_BUILD
                mSelectedModel->userInterface();
#endif  // DEVELOPMENT_BUILD
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Lights")) {
            mShadowPass->sunDir = mLightingUniforms.directions[0];

            ImGui::Text("Directional Light");
            if (ImGui::ColorEdit3("Color", glm::value_ptr(mLightingUniforms.colors[0])) ||
                ImGui::DragFloat3("Direction", glm::value_ptr(mLightingUniforms.directions[0]), 0.1, -1.0, 1.0)) {
                mDirectionalLightBuffer.queueWrite(&mLightingUniforms);
            }

            ImGui::Text("    ");
            ImGui::Text("Environment Lights");

            mLightManager->renderGUI();
            if (ImGui::CollapsingHeader("HDR and ToneMapping",
                                        ImGuiTreeNodeFlags_DefaultOpen)) {  // DefaultOpen makes it open initially
                mHDRpp->userInterface();
            }
            if (ImGui::CollapsingHeader("Cascaded Shadow Map",
                                        ImGuiTreeNodeFlags_DefaultOpen)) {  // DefaultOpen makes it open initially
                                                                            //
                ImGui::SliderFloat("frustum split factor", &middle_plane_length, 1.0, 100);
                ImGui::SliderFloat("far split factor", &far_plane_length, 1.0, 200);
                ImGui::DragFloat("push back factor", &mShadowPass->mPushBackFactor, 0.0, 100, 0.1);

                ImGui::Image((ImTextureID)(intptr_t)shadow_converterd->getTextureView(), ImVec2(200.0, 200.0));
                ImGui::Image((ImTextureID)(intptr_t)shadow_converterd2->getTextureView(), ImVec2(200.0, 200.0));
                ImGui::SameLine();
                if (ImGui::Button("Zoom")) {
                }
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("socket")) {
            static BaseModel* target_socket = nullptr;

            if (ImGui::Button("Create box")) {
                ModelRegistry::instance().registerModel("cube my", [](Application* app) -> LoadModelResult {
                    CubeLoader model = CubeLoader{app};
                    model.onLoad(app, nullptr);
                    return {model.getModel(), Visibility_User};
                });
            }

            for (const auto& item : mWorld->rootContainer) {
                if (item->mSocket != nullptr) {
                    ImGui::PushID((void*)item);
                    // Create a unique ID for each selectable item based on its unique item.id
                    static glm::vec3 euler_rot{0.0f};
                    if (ImGui::Selectable(
                            std::format("{} to {} Bone of: {} {}", item->getName().c_str(),
                                        item->mSocket->anchorName.c_str(), item->mSocket->model->getName().c_str(),
                                        static_cast<int>(item->mSocket->type))
                                .c_str(),
                            target_socket == item)) {
                    }
                    if (ImGui::BeginPopupContextItem()) {
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.15f, 0.18f, 0.22f, 1.0f));
                        if (ImGui::MenuItem("Modify")) {
                            target_socket = item;
                            euler_rot = glm::eulerAngles(item->mSocket->rotationOffset);
                        };
                        ImGui::PopStyleColor();
                        ImGui::EndPopup();
                    }

                    if (target_socket == item) {
                        bool modified = false;
                        float speed = ImGui::IsKeyPressed(ImGuiKey_LeftShift) ? 0.001 : 0.5;
                        modified |=
                            ImGui::DragFloat3("Pos offset", glm::value_ptr(item->mSocket->positionOffset), speed);
                        if (ImGui::DragFloat3("Rotation offset", glm::value_ptr(euler_rot),
                                              ImGui::IsKeyPressed(ImGuiKey_LeftShift) ? 0.1 : 5.0)) {
                            modified = true;
                            item->mSocket->rotationOffset = glm::quat(glm::vec3{
                                glm::radians(euler_rot.x), glm::radians(euler_rot.y), glm::radians(euler_rot.z)});
                        }
                        modified |=
                            ImGui::DragFloat3("scale offset", glm::value_ptr(item->mSocket->scaleOffset), speed);
                        if (modified) {
                            item->mSocket->calculateTransform();
                        }
                        ImGui::NewLine();

                        switch (static_cast<int>(item->mSocket->type)) {
                            case 0:
                                item->mSocket->anchorName = "";
                                break;

                            case 1:
                                break;

                            case 2: {
                                auto* base_model = reinterpret_cast<Model*>(item->mSocket->model);

                                auto& selected_name = item->mSocket->anchorName;
                                if (ImGui::BeginCombo("Bone", selected_name.c_str())) {
                                    for (auto& [key, value] : base_model->getAnimation()->getActiveAction()->Bonemap) {
                                        bool selected = (key == selected_name);
                                        if (ImGui::Selectable(key.c_str(), selected)) {
                                            selected_name = key;
                                        }

                                        if (selected) ImGui::SetItemDefaultFocus();
                                    }
                                    ImGui::EndCombo();
                                }

                                break;
                            }
                        }
                    }

                    ImGui::PopID();  // Pop the unique ID for this item
                }
            }
            ImGui::Separator();

            static BaseModel* child = nullptr;
            static BaseModel* base = nullptr;
            if (mSelectedModel != nullptr) {
                ImGui::TextColored(ImVec4{1.0, 0.0, 0.0, 1.0}, "%s is selected as child.",
                                   mSelectedModel->getName().c_str());
                ImGui::SameLine();
                if (ImGui::Button("Ok##chid")) {
                    child = mSelectedModel;
                }
                static int current_item = 0;
                static std::string anchor_name = "";

                if (child != nullptr) {
                    ImGui::Text("Select %s as base.", mSelectedModel->getName().c_str());
                    ImGui::SameLine();
                    if (ImGui::Button("Ok##base")) {
                        base = mSelectedModel;
                    }

                    if (child != nullptr && base != nullptr) {
                        const char* items[] = {"Model", "Mesh", "Bone"};

                        if (ImGui::Combo("Type", &current_item, items, IM_ARRAYSIZE(items))) {
                            // This runs when selection changes
                        }
                        ImGui::Text("child=%s and base=%s for Bone: %s", child->getName().c_str(),
                                    base->getName().c_str(), anchor_name.c_str());
                        switch (current_item) {
                            case 0:
                                anchor_name = "";
                                break;

                            case 1:
                                break;

                            case 2: {
                                auto* base_model = reinterpret_cast<Model*>(base);
                                if (base_model->getAnimation() && base_model->getAnimation()->getActiveAction()) {
                                    static std::string selectedKey;

                                    if (ImGui::BeginCombo("Bone", selectedKey.c_str())) {
                                        for (auto& [key, value] :
                                             base_model->getAnimation()->getActiveAction()->Bonemap) {
                                            bool selected = (key == selectedKey);
                                            if (ImGui::Selectable(key.c_str(), selected)) {
                                                anchor_name = key;
                                            }
                                            selectedKey = key;

                                            if (selected) ImGui::SetItemDefaultFocus();
                                        }
                                        ImGui::EndCombo();
                                    }
                                }
                                break;
                            }
                        }
                    }

                    if (ImGui::Button("Create Socket")) {
                        // auto diff_pos = base->mTransform.getPosition() - child->mTransform.getPosition();
                        child->mSocket = new BoneSocket{reinterpret_cast<Model*>(mSelectedModel),
                                                        anchor_name,
                                                        glm::vec3{0.0},
                                                        glm::vec3{0.02},
                                                        glm::vec3{0.0},
                                                        static_cast<AnchorType>(current_item)};
                        child = nullptr;
                        base = nullptr;
                    }
                }
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Physics")) {
            if (ImGui::Checkbox("Run Physics", &runPhysics) && runPhysics == true) {
            }

            ImGui::NewLine();
            ImGui::Separator();
            if (ImGui::DragFloat3("Center", glm::value_ptr(debugbox.center), 0.01) ||
                ImGui::DragFloat3("Half extent", glm::value_ptr(debugbox.halfExtent), 0.01)) {
                if (debugbox.debuglines != nullptr && debugbox.debuglines->isInitialized()) {
                    debugbox.update();
                    mEditor->mSelectedObject = &debugbox;
                    mEditor->gizmo.moveTo(debugbox.center);
                }
            }
            static bool is_sensor = false;
            static int current_physic_type = 0;
            static MotionType motion_type = MotionType::Static;

            const char* physic_types[] = {"Static", "Kimematic", "Dynamic"};
            if (ImGui::Combo("Motion Type", &current_physic_type, physic_types, IM_ARRAYSIZE(physic_types))) {
                // This runs when selection changes
                motion_type = static_cast<MotionType>(current_physic_type);
            }
            ImGui::Checkbox("is Sensor?", &is_sensor);
            if (ImGui::Button("Create box")) {
                physics::PhysicSystem::createCollider(this, "new collider", debugbox.center, debugbox.halfExtent,
                                                      motion_type, is_sensor, nullptr);
            }

            {
                static glm::vec3 scale{0.0};
                static glm::vec3 translation{0.0};
                if (ImGui::DragFloat3("sphere center", glm::value_ptr(translation), 0.01) ||
                    ImGui::DragFloat3("sphere scale ", glm::value_ptr(scale), 0.01)) {
                    spheredebuglines.updateTransformation(glm::translate(glm::mat4{1.0}, translation) *
                                                          glm::scale(glm::mat4{1.0}, scale));
                }
            }
            if (ImGui::Button("Create sphere")) {
                spheredebuglines.updateVisibility(true);
            }

            {
                static glm::vec3 scale{0.0};
                static glm::vec3 translation{0.0};
                static float half_height = 0.05f;
                static float radius = 0.01;
                {
                    if (ImGui::DragFloat3("capsule center", glm::value_ptr(translation), 0.01) ||
                        ImGui::DragFloat3("capsule scale ", glm::value_ptr(scale), 0.01)) {
                        capsuledebuglines.updateTransformation(glm::translate(glm::mat4{1.0}, translation) *
                                                               glm::scale(glm::mat4{1.0}, scale));
                    }
                    if (ImGui::DragFloat("half height", &half_height, 0.01) ||
                        ImGui::DragFloat("radius", &radius, 0.01)) {
                        capsuledebuglines.updateLines(generateCapsule(half_height, radius));
                        capsuledebuglines.updateVisibility(true);
                    }
                }
                if (ImGui::Button("Create capsule")) {
                    // physics::CreatePhysicsCapsule(translation, half_height, radius, mSelectedModel);
                    physics::CreatePhysicsCylinder(translation, half_height, radius, MotionType::Static,
                                                   mSelectedModel);
                }
            }

            ImGui::NewLine();
            ImGui::Separator();
            if (ImGui::Checkbox("show physics objects", &show_physic_objects)) {
                if (selectedPhysicModel != nullptr) {
                    debuglinegroup.updateVisibility(show_physic_objects);
                }
            }
            if (selectedPhysicModel != nullptr) {
                auto& interface = physics::getPhysicsSystem()->GetBodyInterface();
                auto& bodyid = selectedPhysicModel->mPhysicComponent->bodyId;
                MotionType etype = (MotionType)interface.GetMotionType(bodyid);
                if (etype == MotionType::Kinematic) {
                    if (ImGui::Button("Add velocity")) {
                        interface.AddLinearVelocity(bodyid, {-.5f, 0.0f, 0.00f});
                    }
                }
            }

            if (ImGui::BeginCombo("Physic objects", selectedPhysicModel == nullptr
                                                        ? "Choose one##1"
                                                        : selectedPhysicModel->getName().c_str())) {
                auto& interface = physics::getPhysicsSystem()->GetBodyInterface();
                for (const auto& item : ModelRegistry::instance().getLoadedModel(Visibility_User)) {
                    if (item->mPhysicComponent != nullptr) {
                        ImGui::PushID((void*)item);
                        // Create a unique ID for each selectable item based on its unique item.id
                        if (ImGui::Button(item->getName().c_str())) {
                            if (selectedPhysicModel != nullptr &&
                                selectedPhysicModel->mPhysicComponent->mDebugLines.has_value()) {
                                selectedPhysicModel->mPhysicComponent->mDebugLines.value().updateVisibility(false);
                            }
                            selectedPhysicModel = item;
                        }
                        ImGui::SameLine();
                        if (item != nullptr) {
                            auto& bodyid = item->mPhysicComponent->bodyId;
                            MotionType etype = (MotionType)interface.GetMotionType(bodyid);
                            ImGui::Text("%s %d",
                                        etype == MotionType::Static
                                            ? "Static"
                                            : (etype == MotionType::Dynamic ? "Dynamic " : "Kinematic"),
                                        interface.GetObjectLayer(bodyid));
                        }
                        ImGui::PopID();  // Pop the unique ID for this item
                    }
                }
                ImGui::EndCombo();
            }
            if (selectedPhysicModel != nullptr && selectedPhysicModel->instance != nullptr) {
                auto* ins = selectedPhysicModel->instance;
                for (size_t i = 0; i < ins->getInstanceCount(); ++i) {
                    ImGui::PushID(i);
                    std::shared_ptr<PhysicsComponent> physic_comp = ins->mPhysicsComponents[i];
                    if (physic_comp != nullptr) {
                        if (ImGui::Button(selectedPhysicModel->getName().c_str())) {
                            if (physic_comp->mDebugLines.has_value()) {
                                auto [pos, rot] = ins->mPhysicsComponents[i]->getPositionAndRotation();
                                std::cout << "The scale factor for instance " << i << " for "
                                          << selectedPhysicModel->getName() << " is "
                                          << glm::to_string(physic_comp->mDebugLines.value().getScaleFatcor())
                                          << std::endl;

                                physic_comp->mDebugLines
                                    .value()
                                    // .updateTransformation(
                                    //     glm::translate(glm::mat4{1.0}, pos) * glm::toMat4(rot) *
                                    //     glm::scale(glm::mat4{1.0}, glm::vec3{1.0f}
                                    //                ))
                                    .updateVisibility(true);
                            }
                        }
                        ImGui::SameLine();
                        ImGui::Text(" instance #%zu", i);
                    } else {
                        ImGui::Text("Has no physic for instance %zu", i);
                    }
                    ImGui::PopID();
                }
            }

            ImGui::NewLine();
            ImGui::Separator();
            if (ImGui::Checkbox("Show Colliders Debug lines", &show_physic_debugs)) {
                for (auto& collider : physics::PhysicSystem::mColliders) {
                    collider.getDebugLines()->updateVisibility(show_physic_debugs);
                }
            }
            static LineGroup* selectedGroup = nullptr;
            if (ImGui::BeginCombo("Colliders", "Choose one##2")) {
                physics::BoxCollider* removeItem = nullptr;
                for (auto& collider : physics::PhysicSystem::mColliders) {
                    ImGui::PushID((void*)&collider);

                    if (ImGui::Button(
                            std::format("{} #{}", collider.mName.c_str(), collider.getDebugLines()->mId).c_str())) {
                        if (selectedGroup != nullptr) {
                            selectedGroup->updateColor({1.0, 0.0, 0.0});
                        }
                        selectedGroup = collider.getDebugLines();
                        selectedGroup->updateColor({0.1, 0.0, 0.9});
                    }

                    if (ImGui::BeginPopupContextItem()) {
                        if (ImGui::MenuItem("Remove")) {
                            // collider.getDebugLines()->remove();
                            // physics::PhysicSystem::removeCollider(collider);
                            removeItem = &collider;
                        };
                        if (ImGui::MenuItem("Modify")) {
                            auto cld = collider;
                            collider.getDebugLines()->remove();
                            physics::PhysicSystem::removeCollider(collider);

                            debugbox.center = cld.mCenter;
                            debugbox.halfExtent = cld.mHalfExtent;

                            if (debugbox.debuglines != nullptr && debugbox.debuglines->isInitialized()) {
                                debugbox.update();
                                mEditor->mSelectedObject = &debugbox;
                                mEditor->gizmo.moveTo(debugbox.center);
                            }
                        };
                        if (ImGui::MenuItem("Duplicate")) {
                            debugbox.center = collider.mCenter;
                            debugbox.halfExtent = collider.mHalfExtent;

                            if (debugbox.debuglines != nullptr && debugbox.debuglines->isInitialized()) {
                                debugbox.update();
                                mEditor->mSelectedObject = &debugbox;
                                mEditor->gizmo.moveTo(debugbox.center);
                            }
                        };
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();  // Pop the unique ID for this item
                }
                if (removeItem != nullptr) {
                    removeItem->getDebugLines()->remove();
                    physics::PhysicSystem::removeCollider(*removeItem);
                    removeItem = nullptr;
                }

                ImGui::EndCombo();
            }
            ImGui::NewLine();
            ImGui::Separator();

            if (ImGui::Button("export colliders to json")) {
                for (auto& collider : physics::PhysicSystem::mColliders) {
                    std::cout << "{\n";
                    std::cout << "\"active\": " << "true" << ",\n";
                    std::cout << "\"name\": \"" << collider.mName << "\",\n";
                    std::cout << "\"type\": \"static\",\n";
                    std::cout << "\"shape\": \"box\",\n";
                    std::cout << "\"center\":"
                              << std::format("[{},{},{}]", collider.mCenter.x, collider.mCenter.y, collider.mCenter.z)
                              << ",\n";
                    std::cout << "\"half_extent\":"
                              << std::format("[{},{},{}]", collider.mHalfExtent.x, collider.mHalfExtent.y,
                                             collider.mHalfExtent.z)
                              << "\n";
                    std::cout << "},\n";
                }
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Shadows")) {
            ImGui::BeginDisabled(!ModelRegistry::instance().everythingLoaded());
            if (ImGui::Button("Save scene")) {
                mWorld->exportScene();
            }
            ImGui::EndDisabled();

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Material")) {
            ImGui::Text("%zu materials ", mMaterialRegistery->list().size());

            loadTextureFromFilesystem(this);
            if (ImGui::CollapsingHeader("Create Material", ImGuiTreeNodeFlags_DefaultOpen)) {
                static char mat_name[128];
                static Material* new_mat = new Material{"", nullptr, nullptr, nullptr};
                static int which_texture = -1;
                ImGui::InputText("Name", mat_name, 128);

                static bool open_popup = false;
                if (open_popup) {
                    ImGui::OpenPopup("Create Material");

                    if (ImGui::BeginPopupModal("Create Material", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                        auto tex = which_texture == 0
                                       ? new_mat->mDiffuseMap
                                       : (which_texture == 1 ? new_mat->mNormalMap : new_mat->mSpecularMap);
                        auto diff_tex = DrawTexturePicker("Texture", tex, mTextureRegistery);
                        if (diff_tex && diff_tex->isValid()) {
                            if (which_texture == 0) {
                                new_mat->mDiffuseMap = diff_tex;
                            } else if (which_texture == 1) {
                                new_mat->mNormalMap = diff_tex;
                            } else if (which_texture == 2) {
                                new_mat->mSpecularMap = diff_tex;
                            }
                        }

                        if (ImGui::Button("Close")) {
                            open_popup = false;
                        }
                        ImGui::EndPopup();
                    }
                }

                if (ImGui::BeginTable("material##mat_table", 3, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    if (new_mat->mDiffuseMap && new_mat->mDiffuseMap->isValid()) {
                        ImGui::Image((ImTextureID)(intptr_t)new_mat->mDiffuseMap->getTextureView(), ImVec2(40.0, 40.0));
                    } else {
                        ImGui::Button("+##dif", ImVec2(40.0, 40.0));
                    }
                    ImGui::TableSetColumnIndex(1);
                    if (new_mat->mNormalMap && new_mat->mNormalMap->isValid()) {
                        ImGui::Image((ImTextureID)(intptr_t)new_mat->mNormalMap->getTextureView(), ImVec2(40.0, 40.0));
                    } else {
                        ImGui::Button("+##nor", ImVec2(40.0, 40.0));
                    }
                    ImGui::TableSetColumnIndex(2);
                    if (new_mat->mSpecularMap && new_mat->mSpecularMap->isValid()) {
                        ImGui::Image((ImTextureID)(intptr_t)new_mat->mSpecularMap->getTextureView(),
                                     ImVec2(40.0, 40.0));
                    } else {
                        ImGui::Button("+##spec", ImVec2(40.0, 40.0));
                    }
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    if (ImGui::Button("edit##dif")) {
                        open_popup = true;
                        which_texture = 0;
                    }
                    ImGui::TableSetColumnIndex(1);
                    if (ImGui::Button("edit##nor")) {
                        open_popup = true;
                        which_texture = 1;
                    }
                    ImGui::TableSetColumnIndex(2);
                    if (ImGui::Button("edit##spec")) {
                        open_popup = true;
                        which_texture = 2;
                    }
                    ImGui::EndTable();

                    if (ImGui::Button("Register Material")) {
                        mMaterialRegistery->addToRegistery(mat_name, std::shared_ptr<Material>(new_mat));
                        new_mat = new Material{mat_name, nullptr, nullptr, nullptr};
                    }
                }
            }

            if (ImGui::CollapsingHeader("Material Viewer", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::BeginTable("material##mat_table", 4, ImGuiTableFlags_SizingStretchProp)) {
                    for (const auto& [name, material] : mMaterialRegistery->list()) {
                        ImGui::PushID(material.get());
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%s", name.c_str());
                        ImGui::TableSetColumnIndex(1);
                        if (material->mDiffuseMap && material->mDiffuseMap->isValid()) {
                            ImGui::Image((ImTextureID)(intptr_t)material->mDiffuseMap->getTextureView(),
                                         ImVec2(40.0, 40.0));
                        } else {
                            ImGui::Button("+##dif", ImVec2(40.0, 40.0));
                        }
                        ImGui::TableSetColumnIndex(2);

                        if (material->mNormalMap && material->mNormalMap->isValid()) {
                            ImGui::Image((ImTextureID)(intptr_t)material->mNormalMap->getTextureView(),
                                         ImVec2(40.0, 40.0));
                        } else {
                            ImGui::Button("+##nor", ImVec2(40.0, 40.0));
                        }
                        ImGui::TableSetColumnIndex(3);
                        if (material->mSpecularMap && material->mSpecularMap->isValid()) {
                            ImGui::Image((ImTextureID)(intptr_t)material->mSpecularMap->getTextureView(),
                                         ImVec2(40.0, 40.0));
                        } else {
                            ImGui::Button("+##spec", ImVec2(40.0, 40.0));
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
            }

            ImGui::EndTabItem();
        }
        mParticleSystemsManager->userInterface(this);

        ImGui::EndTabBar();
    }

    // Draw the UI
    ImGui::EndFrame();
    // Convert the UI defined above into low-level drawing commands
    ImGui::Render();
    // Execute the low-level drawing commands on the WebGPU backend
    ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), renderPass);
}

Camera& Application::getCamera() { return mCamera; }

RendererResource& Application::getRendererResource() { return *mRendererResource; }

BindingGroup& Application::getBindingGroup() { return mBindingGroup; }

Buffer& Application::getUniformBuffer() { return mUniformBuffer; }

CameraInfo& Application::getUniformData() { return mUniforms; }

const WGPUBindGroupLayout& Application::getObjectBindGroupLayout() const { return mBindGroupLayouts[1]; }

const WGPUBindGroupLayout* Application::getBindGroupLayouts() const { return mBindGroupLayouts.data(); }

std::pair<size_t, size_t> Application::getWindowSize() { return {mWindow->mWindowSize.x, mWindow->mWindowSize.y}; }

void Application::setWindowSize(size_t width, size_t height) { mWindow->mWindowSize = {width, height}; }

const std::vector<WGPUBindGroupEntry> Application::getDefaultTextureBindingData() const {
    return mDefaultTextureBindingData;
};

WGPUTextureView Application::getDepthStencilTarget() { return mDepthTextureView; }
WGPUTextureView Application::getColorTarget() { return mCurrentTargetView; }

std::filesystem::path Application::getWorkingDirectoryPath() const { return mCWDPath; }
std::filesystem::path Application::getBinaryPathAbsolute() const {
    return std::filesystem::current_path() / mBinaryPath;
}
std::filesystem::path Application::getBinaryPathRelative() const { return mBinaryPath; }

Pipeline* Application::getPipeline() { return mPipeline; }

AudioEngine* Application::getAudioEngine() { return audioEngine; }
