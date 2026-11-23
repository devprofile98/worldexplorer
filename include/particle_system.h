
#ifndef WORLD_EXPLORER_CORE_PARTICLE_SYSTEM_H
#define WORLD_EXPLORER_CORE_PARTICLE_SYSTEM_H

#include <functional>
#include <memory>

#include "binding_group.h"
#include "utils.h"

class Application;
class NewRenderPass;

struct alignas(16) ParticleData {
        glm::mat4 transformation;
        glm::vec4 props;  // vec3 color and float life
        glm::vec2 uvoffset;
};

struct Particle {
        glm::vec3 position;
        glm::vec3 rotate;
        float speed;
        float life = -1.0;
        float scale;  // uniform scale factor
        glm::vec2 uvoffset = glm::vec2{0.0};
};

class ParticleSystem;
using EmitterCallback = std::function<Particle(ParticleSystem*, const glm::vec3&, void* userData)>;
using SimulationCallback =
    std::function<void(ParticleSystem*, float, std::vector<Particle>&, std::vector<ParticleData>&, void* userData)>;

struct ParticleSystemSetting {
        void setSpeedDiretcion(const glm::vec3& speedDir);
        glm::vec3& getSpeedDirection();

        glm::vec3 mExitVector{0.0f, 0.0f, -1.0f};
        glm::vec2 speedRange = glm::vec2{0.1, 0.2};
        glm::vec2 scaleRange = glm::vec2{0.008, 0.009};
        glm::vec2 tileSize = glm::vec2{1.0, 1.0};
        float mExhaustRadius = 0.0f;
        float mLifeTime = 0.4f;  // in seconds
        float mSize = 0.01;
        int ParticlePerFrame = 10;

        glm::vec2 uvoffset{0.0f};
        void* mEmitterUserData = nullptr;
        void* mSimulationUserData = nullptr;

        EmitterCallback spawnCallback = nullptr;
        SimulationCallback simulationCallback = nullptr;
};

class ParticleSystem {
    public:
        ParticleSystem(Application* app, const std::string& name, std::shared_ptr<Texture> particleTexture,
                       uint16_t particleNumber, const ParticleSystemSetting& settings);

        void updateParticleSystem(float dt, bool simulate);
        void executePass();
        void draw(WGPURenderPassEncoder encoder);

        void setEmitterSocket(BoneSocket* emitterSocket);
        BoneSocket* getEmitterSocket();

        ParticleSystemSetting& getSettings();
        const std::string_view getName() const;
        void setActive(bool active);
        bool isActive() const;
        Application* mApp;

    private:
        void simulateParticles(float dt);
        std::optional<int> lastAddedParticle();

        std::string mName;
        size_t lastAddedIdx = 0;

        uint16_t mParticleNumber = 10;
        std::vector<ParticleData> mParticlesData;
        std::vector<Particle> mParticles;
        BoneSocket* mEmitterSocket = nullptr;
        ParticleSystemSetting mSettings;
        bool mActive = true;

        BindingGroup mBindGroup{};
        Pipeline* mPipeline = nullptr;
        VertexBufferLayout mVertexBufferLayout;
        NewRenderPass* mRenderPass = nullptr;
        std::vector<WGPUBindGroupEntry> mBindingData;
        Buffer mVertexBuffer;
        Buffer mInstancingBuffer;
};

class ParticleSystemsManager {
    public:
        void userInterface(Application* app);
        bool registerSystem(ParticleSystem* system);
        void run(float dt);

    private:
        std::vector<ParticleSystem*> mParticleSystems;
        Buffer mInstancingBuffer;
        Buffer mVertexBuffer;
};

#endif  // !WORLD_EXPLORER_CORE_PARTICLE_SYSTEM_H
