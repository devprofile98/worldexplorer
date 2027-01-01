
#ifndef WORLD_EXPLORER_APP_TERRAIN_H
#define WORLD_EXPLORER_APP_TERRAIN_H

#include "linegroup.h"
#include "model.h"
#include "model_registery.h"

class Application;

class TerrainModel : public Model {
    public:
        TerrainModel(Application* app);
        Model& uploadToGPU() override;
        Model& load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                    Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                    BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path,
                    WGPUBindGroupLayout layout) override;

        void update(float dt, float physicSimulating = true) override;
        void getCustomBindGroup(WGPURenderPassEncoder encoder, Mesh& mesh) override;
        // Pipeline* getPipeline(Application* app) override;

        void drawGraph(WGPURenderPassEncoder encoder, Node* node);
        void drawHirarchy(WGPURenderPassEncoder encoder) override;

        LineGroup wireFrame;
        Application* mApp = nullptr;
};

#endif  // !WORLD_EXPLORER_CORE_RENDERERRESOURCE_H
