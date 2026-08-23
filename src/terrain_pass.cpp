
#include "terrain_pass.h"

#include <webgpu/webgpu.h>

#include <cstdint>
#include <filesystem>

#include "application.h"
// #include "profiling.h"
// #include "rendererResource.h"
#include "renderpass.h"
#include "texture.h"
#include "utils.h"

// ifdef WEBGPU_BACKEND

OutlinePass::OutlinePass(Application* app, const std::string& name) : RenderPass(name) {
    mApp = app;

    mDepthTextureBindgroup.addTexture(0,  //
                                      BindGroupEntryVisibility::FRAGMENT, TextureSampleType::DEPTH,
                                      TextureViewDimension::VIEW_2D);

    mLayerThree = mDepthTextureBindgroup.createLayout(mApp->getRendererResource(), "layer three bidngroup");
}

void OutlinePass::createRenderPass(WGPUTextureFormat textureFormat) {
    mDepthTextureBindgroup.create(mApp->getRendererResource(), mOutlineSpecificBindingData);
    auto* layouts = mApp->getBindGroupLayouts();
    mRenderPipeline =
        new Pipeline{mApp, {layouts[0], layouts[1], layouts[2], mLayerThree, layouts[3], layouts[5]}, "Outline Pass"};
    mRenderPipeline->defaultConfiguration(mApp->getRendererResource(), textureFormat);
    mRenderPipeline->setShader(mApp->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "shaders/outline.wgsl",
                               mApp->getRendererResource());
    setDefaultUseStencil(mRenderPipeline->getDepthStencilState());
    /*setDefaultActiveStencil(mRenderPipeline->getDepthStencilState());*/
    mRenderPipeline->setDepthStencilState(mRenderPipeline->getDepthStencilState());
    mRenderPipeline->createPipeline(mApp->getRendererResource());
}

void OutlinePass::createSomeBinding() {
    mOutlineSpecificBindingData[0] = {};
    mOutlineSpecificBindingData[0].nextInChain = nullptr;
    mOutlineSpecificBindingData[0].binding = 0;
    mOutlineSpecificBindingData[0].textureView = mTextureView;

    mDepthTextureBindgroup.create(mApp->getRendererResource(), mOutlineSpecificBindingData);
}

Pipeline* OutlinePass::create(WGPUTextureFormat textureFormat, WGPUTextureView textureview) {
    mTextureView = textureview;
    mOutlineSpecificBindingData[0] = {};
    mOutlineSpecificBindingData[0].nextInChain = nullptr;
    mOutlineSpecificBindingData[0].binding = 0;
    mOutlineSpecificBindingData[0].textureView = mTextureView;
    createRenderPass(textureFormat);
    return mRenderPipeline;
}

// ----------------------------------- 3D viewport item render pass
ViewPort3DPass::ViewPort3DPass(Application* app, const std::string& name) : RenderPass(name) {
    mApp = app;
    mLayerThreeBindgroup.addBuffer(0,  //
                                   BindGroupEntryVisibility::VERTEX_FRAGMENT, BufferBindingType::UNIFORM,
                                   sizeof(int32_t));

    mLayerThree = mLayerThreeBindgroup.createLayout(app->getRendererResource(), "layer three bidngroup");
    mRenderPipeline = nullptr;
}

void ViewPort3DPass::initTargets() {
    setColorAttachment(
        {mApp->getColorTarget(), nullptr, WGPUColor{0.52, 0.80, 0.92, 1.0}, StoreOp::Store, LoadOp::Load});
    setDepthStencilAttachment({mApp->getDepthStencilTarget(), StoreOp::Undefined, LoadOp::Undefined, false,
                               StoreOp::Undefined, LoadOp::Undefined, false, 0.0});
    init();
}

void ViewPort3DPass::createRenderPass(WGPUTextureFormat textureFormat) {
    auto* layouts = mApp->getBindGroupLayouts();
    mRenderPipeline = new Pipeline{mApp, {layouts[0], layouts[1], layouts[2] /*, mLayerThree*/}, "3D ViewPort Pass"};
    mRenderPipeline->defaultConfiguration(mApp->getRendererResource(), textureFormat);
    mRenderPipeline->setShader(mApp->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "shaders/editor.wgsl",
                               mApp->getRendererResource());
    mRenderPipeline->setDepthStencilState(mRenderPipeline->getDepthStencilState());
    setDefault(mRenderPipeline->getDepthStencilState());
    mRenderPipeline->getDepthStencilState().format = WGPUTextureFormat_Depth24PlusStencil8;
    mRenderPipeline->createPipeline(mApp->getRendererResource());
    initTargets();
}

Pipeline* ViewPort3DPass::create(WGPUTextureFormat textureFormat) {
    createRenderPass(textureFormat);
    return mRenderPipeline;
}

static uint32_t stencilRefValue = 240;
void ViewPort3DPass::execute(WGPUCommandEncoder encoder) {
    initTargets();
    WGPURenderPassEncoder pass_encoder = wgpuCommandEncoderBeginRenderPass(encoder, getRenderPassDescriptor());
    wgpuRenderPassEncoderSetStencilReference(pass_encoder, stencilRefValue);

    for (const auto& model : ModelRegistry::instance().getLoadedModel(ModelVisibility::Visibility_Editor)) {
        model->update(mApp, 0.0, false);
        wgpuRenderPassEncoderSetPipeline(pass_encoder, getPipeline()->getPipeline());
        model->drawHirarchy(mApp, pass_encoder);
    }

    wgpuRenderPassEncoderEnd(pass_encoder);
    wgpuRenderPassEncoderRelease(pass_encoder);
}
