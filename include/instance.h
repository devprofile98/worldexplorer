
#ifndef WEBGPUTEST_INSTANCE_H
#define WEBGPUTEST_INSTANCE_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/fwd.hpp"
#include "gpu_buffer.h"
#include "mesh.h"
#include "model.h"

struct PhysicsComponent;
class Instance;

struct alignas(16) InstanceData {
        glm::mat4 modelMatrix;
        glm::vec4 minAABB;
        glm::vec4 maxAABB;
        WindParams windParams;
};

class InstanceManager {
    public:
        explicit InstanceManager(RendererResource* rc, size_t bufferSize, size_t maxInstancePerModel);

        size_t mBufferSize = 0;
        // Getter
        Buffer& getInstancingBuffer();
        size_t getNewId();
        static inline size_t MAX_INSTANCE_COUNT = 100'000;

    private:
        Buffer mOffsetBuffer;
};

// not thread safe
struct SingleInstance : public Transformable {
        SingleInstance(size_t idx, Instance* ins);
        size_t idx;
        Instance* instance;  // this should be valid always
        Transformable& moveTo(const glm::vec3& to) override;
        Transformable& rotate(const glm::vec3& to) override;
        void setPosition(const glm::vec3& m);
        glm::vec3 getPosition();
};

class Instance {
    public:
        explicit Instance(std::vector<glm::vec3> positions, std::vector<glm::vec3> rotation,
                          std::vector<glm::vec3> scales, std::vector<bool> hasPhysics, const glm::vec4&& minAABB,
                          const glm::vec4&& maxAABB, const WindParams& windParams);

        // Getter
        size_t getInstanceCount();
        uint16_t getInstanceID();
        // uint16_t duplicateLastInstance(const Transform& originalTransform, const glm::vec3& posOffset,
        //                                const glm::vec3& min, const glm::vec3& max);
        uint16_t duplicateLastInstance(const Model* model);
        void dumpJson();
        SingleInstance createInstanceWrapper(size_t index);
        void moveTo(size_t idx, const glm::vec3& to);
        void rotate(size_t idx, const glm::vec3& to);
        glm::mat4 getGlobalTransform(size_t idx);
        std::vector<glm::vec3> mPositions;
        std::vector<glm::vec3> mRotation;
        std::vector<glm::vec3> mScale;
        std::vector<bool> mHasPhysic;

        std::vector<InstanceData> mInstanceBuffer;
        uint16_t mOffsetID = 0;
        BaseModel* parent = nullptr;
        InstanceManager* mManager = nullptr;
        std::vector<std::shared_ptr<PhysicsComponent>> mPhysicsComponents;
};

#endif  // WEBGPUTEST_INSTANCE_H
