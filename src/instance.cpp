#include "instance.h"

#include <atomic>
#include <string>

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/matrix_transform.hpp"
#include "glm/gtc/quaternion.hpp"
#include "glm/gtx/quaternion.hpp"
#include "mesh.h"
#include "rendererResource.h"

InstanceManager::InstanceManager(RendererResource* rc, size_t bufferSize, size_t maxInstancePerModel) {
    (void)maxInstancePerModel;
    mOffsetBuffer.setSize(bufferSize)
        .setLabel("Instancing Shader Storage Buffer")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage)
        .setMappedAtCraetion()
        .create(rc);

    mBufferSize = bufferSize;
}

Buffer& InstanceManager::getInstancingBuffer() { return mOffsetBuffer; }
static std::atomic<size_t> mUsedIds{0};
size_t InstanceManager::getNewId() {
    std::cout << "Instance offset id is at " << mUsedIds.load(std::memory_order_seq_cst) << std::endl;
    return mUsedIds.fetch_add(1, std::memory_order_seq_cst);
}

Instance::Instance(std::vector<glm::vec3> positions, std::vector<glm::vec3> rotation, std::vector<glm::vec3> scales,
                   std::vector<bool> hasPhysics, const glm::vec4&& minAABB, const glm::vec4&& maxAABB,
                   const WindParams& windParams) {
    for (size_t i = 0; i < positions.size(); i++) {
        mPositions.push_back(positions[i]);
        mScale.push_back(scales[i]);
        mRotation.push_back(rotation[i]);
        mHasPhysic.push_back(hasPhysics[i]);
        mPhysicsComponents.push_back(nullptr);
        auto trans = glm::translate(glm::mat4{1.0f}, positions[i]);
        auto rotate = glm::toMat4(glm::normalize(glm::quat(glm::radians(rotation[i]))));
        auto scale = glm::scale(glm::mat4{1.0f}, scales[i]);
        auto model_matrix = trans * rotate * scale;
        mInstanceBuffer.emplace_back(model_matrix, model_matrix * minAABB, model_matrix * maxAABB, windParams);
    }
}

// uint16_t Instance::duplicateLastInstance(const Transform& originalTransform, const glm::vec3& posOffset,
//                                          const glm::vec3& min, const glm::vec3& max) {
uint16_t Instance::duplicateLastInstance(const Model* model) {
    size_t new_idx = mPositions.size();
    auto new_pos = new_idx == 0 ? model->mTransform.mPosition : mPositions.back();
    auto new_scale = new_idx == 0 ? model->mTransform.mScale : mScale.back();
    auto new_rotate = new_idx == 0 ? model->mTransform.mEulerRotation : mRotation.back();

    mPositions.push_back(new_pos);
    mScale.push_back(new_scale);
    mRotation.push_back(new_rotate);

    glm::mat4 t = glm::translate(glm::mat4{1.0}, new_pos);
    t = glm::rotate(t, 0.f, {1.0, 0.0, 0.0});
    t = glm::scale(t, new_scale);
    std::cout << "Adding here\n";

    auto wind_param =
        model->mFlattenMeshes.size() == 0 ? WindParams{} : model->mFlattenMeshes.begin()->second.mWindParams;
    mInstanceBuffer.push_back({t, t * glm::vec4{model->min, 1.0f}, t * glm::vec4{model->max, 1.0f}, wind_param});
    mPhysicsComponents.push_back(nullptr);

    return new_idx;
}

void Instance::dumpJson() {
    std::cout << "[\n";
    for (size_t i = 0; i < mInstanceBuffer.size(); ++i) {
        std::cout << "{\n";
        std::cout << "\"position\": [" << mPositions[i].x << ", " << mPositions[i].y << ", " << mPositions[i].z
                  << "],\n";
        std::cout << "\"scale\": [" << mScale[i].x << ", " << mScale[i].y << ", " << mScale[i].z << "],\n";
        std::cout << "\"rotation\": [" << 0.0 << ", " << 0.0 << ", " << 0.0 << "]\n";
        std::cout << "},\n";
    }
    std::cout << "]\n";
}

size_t Instance::getInstanceCount() { return mInstanceBuffer.size(); }

uint16_t Instance::getInstanceID() { return mOffsetID; }

SingleInstance Instance::createInstanceWrapper(size_t index) { return SingleInstance(index, this); }

void Instance::moveTo(size_t idx, const glm::vec3& to) {
    mPositions[idx] = to;
    auto& ins_pos = mPositions[idx];
    ins_pos = to;

    glm::mat4 trans = glm::translate(glm::mat4{1.0}, mPositions[idx]);
    auto r = glm::toMat4(glm::quat(glm::radians(mRotation[idx])));
    auto s = glm::scale(glm::mat4{1.0}, mScale[idx]);
    auto t = trans * r * s;

    auto wind = mInstanceBuffer[idx].windParams;
    mInstanceBuffer[idx] = {t, t * glm::vec4{parent->min, 1.0f}, t * glm::vec4{parent->max, 1.0f}, wind};

    mManager->getInstancingBuffer().queueWrite(
        ((InstanceManager::MAX_INSTANCE_COUNT * mOffsetID) + idx) * sizeof(InstanceData), &mInstanceBuffer[idx],
        sizeof(InstanceData));
}

void Instance::rotate(size_t idx, const glm::vec3& to) {
    mRotation[idx] = to;
    // auto& ins_rot = mRotation[idx];
    // ins_rot = to;

    glm::mat4 trans = glm::translate(glm::mat4{1.0}, mPositions[idx]);
    auto r = glm::toMat4(glm::quat(glm::radians(mRotation[idx])));
    auto s = glm::scale(glm::mat4{1.0}, mScale[idx]);

    auto t = trans * r * s;

    auto wind = mInstanceBuffer[idx].windParams;
    mInstanceBuffer[idx] = {t, t * glm::vec4{parent->min, 1.0f}, t * glm::vec4{parent->max, 1.0f}, wind};

    mManager->getInstancingBuffer().queueWrite(
        ((InstanceManager::MAX_INSTANCE_COUNT * mOffsetID) + idx) * sizeof(InstanceData), &mInstanceBuffer[idx],
        sizeof(InstanceData));
}

glm::mat4 Instance::getGlobalTransform(size_t idx) {
    glm::mat4 t = glm::translate(glm::mat4{1.0}, mPositions[idx]);
    auto r = glm::toMat4(glm::quat(glm::radians(mRotation[idx])));
    glm::mat4 s = glm::scale(glm::mat4{1.0}, mScale[idx]);
    return t * r * s;
}

SingleInstance::SingleInstance(size_t idx, Instance* ins) : idx(idx), instance(ins) {}

Transformable& SingleInstance::moveTo(const glm::vec3& to) {
    instance->moveTo(idx, to);
    return *this;
}

Transformable& SingleInstance::rotate(const glm::vec3& to) {
    instance->rotate(idx, to);
    return *this;
}

void SingleInstance::setPosition(const glm::vec3& m) { moveTo(m); }

glm::vec3 SingleInstance::getPosition() { return instance->mPositions[idx]; }
