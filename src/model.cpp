#include "model.h"

#include <assimp/anim.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <assimp/Importer.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "animation.h"
#include "assimp/matrix4x4.h"
#include "assimp/mesh.h"
#include "assimp/quaternion.h"
#include "assimp/vector3.h"
#include "glm/common.hpp"
#include "glm/ext/matrix_common.hpp"
#include "glm/gtc/quaternion.hpp"
#include "glm/matrix.hpp"
#include "gpu_buffer.h"
#include "instance.h"
#include "mesh.h"
#include "physics.h"
#include "texture.h"
// #include "tracy/Tracy.hpp"
#include "profiling.h"
#include "utils.h"
#include "wgpu_utils.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <webgpu/webgpu.h>

#include "../tinyobjloader/tiny_obj_loader.h"
#include "application.h"
#include "glm/ext/matrix_transform.hpp"
#include "glm/ext/quaternion_trigonometric.hpp"
#include "glm/fwd.hpp"
#include "glm/geometric.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "glm/gtx/quaternion.hpp"
#include "glm/gtx/string_cast.hpp"
#include "glm/trigonometric.hpp"
#include "imgui.h"
#include "rendererResource.h"
#include "webgpu/webgpu.h"

std::string selectedBone = "";
bool runBlenTest = false;
std::map<std::string, Action*> selectedanimation;

extern bool flip_x;
extern bool flip_y;
extern bool flip_z;

extern std::pair<LineGroup*, LineGroup*> getbonelinegroup();  // { return {boneDebugLines, boneDebugLinesGreen}; }

Drawable::Drawable() {}

void Drawable::configure(RendererResource* rc) {
    mUniformBuffer.setLabel("Uniform buffer for object info")
        .setUsage(WGPUBufferUsage_CopyDst | WGPUBufferUsage_Uniform)
        .setSize(sizeof(ObjectInfo))
        .setMappedAtCraetion()
        .create(rc);
}

Transformable& Transformable::moveTo(const glm::vec3&) { return *this; }
Transformable& Transformable::rotate(const glm::vec3&) { return *this; }

void Drawable::draw(WGPURenderPassEncoder encoder) { (void)encoder; }

void Drawable::drawHirarchy(WGPURenderPassEncoder encoder) { (void)encoder; }

Node* Node::buildNodeTree(aiNode* ainode, Node* parent, std::unordered_map<std::string, Node*>& nodemap) {
    Node* node = new Node{};

    node->mName = ainode->mName.C_Str();
    node->mLocalTransform = AiToGlm(ainode->mTransformation);
    node->mParent = parent;

    // store mesh indices attached to this node
    for (size_t i = 0; i < ainode->mNumMeshes; ++i) {
        node->mMeshIndices.push_back(ainode->mMeshes[i]);
    }
    nodemap[node->mName] = node;

    // add child nodes to this newly created node for its children recursively
    for (size_t i = 0; i < ainode->mNumChildren; ++i) {
        node->mChildrens.emplace_back(buildNodeTree(ainode->mChildren[i], node, nodemap));
    }
    return node;
}

void populateGlobalMeshesTransformationBuffer(Node* node, std::vector<glm::mat4>& buffer,
                                              std::unordered_map<int, Mesh>& meshes,
                                              const std::unordered_map<std::string, glm::mat4>& animation) {
    if (node == nullptr) {
        return;
    }

    for (auto idx : node->mMeshIndices) {
        glm::mat4 anim{1.0};
        if (animation.contains(node->mName)) {
            anim = animation.at(node->mName);
        }
        buffer[idx] = node->getGlobalTransform() * anim;
    }
    for (auto* child : node->mChildrens) {
        populateGlobalMeshesTransformationBuffer(child, buffer, meshes, animation);
    }
}

void populateGlobalMeshesTransformationBufferForAnim(Node* node, std::vector<glm::mat4>& buffer,
                                                     std::unordered_map<int, Mesh>& meshes,
                                                     const std::unordered_map<std::string, glm::mat4>& animation) {
    if (node == nullptr) {
        return;
    }

    for (auto idx : node->mMeshIndices) {
        glm::mat4 anim{1.0};
        if (animation.contains(node->mName)) {
            anim = animation.at(node->mName);
        }
        buffer[idx] = anim;
    }
    for (auto* child : node->mChildrens) {
        populateGlobalMeshesTransformationBufferForAnim(child, buffer, meshes, animation);
    }
}

glm::mat4 Node::getGlobalTransform() const {
    if (mParent) {
        return mParent->getGlobalTransform() * mLocalTransform;
    }
    return mLocalTransform;
}

Buffer& Drawable::getUniformBuffer() { return mUniformBuffer; }

Model::Model(CoordinateSystem cs) : BaseModel() {
    BaseModel::setCoordinateSystem(cs);
    BaseModel::setType(ModelTypes::FS);
    mTransform.mScaleMatrix = glm::scale(mTransform.mScaleMatrix, mTransform.mScale);
    mTransform.mTransformMatrix = mTransform.mRotationMatrix * mTransform.mTranslationMatrix * mTransform.mScaleMatrix;
    mTransform.mObjectInfo.transformation = mTransform.mTransformMatrix;
    mTransform.mObjectInfo.isAnimated = 0;
    mTransform.mDirty = true;
    anim = new Animation{};
}

glm::mat3x3 computeTBN(VertexAttributes* vertex, const glm::vec3& expectedN) {
    const auto& pos1 = vertex[0].position;
    const auto& pos2 = vertex[1].position;
    const auto& pos3 = vertex[2].position;

    const auto& uv1 = vertex[0].uv;
    const auto& uv2 = vertex[1].uv;
    const auto& uv3 = vertex[2].uv;

    glm::vec3 edge1 = pos2 - pos1;
    glm::vec3 edge2 = pos3 - pos1;
    glm::vec2 deltaUV1 = uv2 - uv1;
    glm::vec2 deltaUV2 = uv3 - uv1;

    float f = 1.0f / (deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y);

    glm::vec3 tangent{};
    tangent.x = f * (deltaUV2.y * edge1.x - deltaUV1.y * edge2.x);
    tangent.y = f * (deltaUV2.y * edge1.y - deltaUV1.y * edge2.y);
    tangent.z = f * (deltaUV2.y * edge1.z - deltaUV1.y * edge2.z);

    glm::vec3 bitangent{};
    bitangent.x = f * (-deltaUV2.x * edge1.x + deltaUV1.x * edge2.x);
    bitangent.y = f * (-deltaUV2.x * edge1.y + deltaUV1.x * edge2.y);
    bitangent.z = f * (-deltaUV2.x * edge1.z + deltaUV1.x * edge2.z);

    glm::vec3 cnormal = glm::cross(tangent, bitangent);
    /*const auto& expectedN = mMeshes[materialId].mVertexData[i].normal;*/

    if (glm::dot(expectedN, cnormal) < 0.0) {
        tangent = -tangent;
        bitangent = -bitangent;
        cnormal = -cnormal;
    }

    /*cnormal = expectedN;*/
    /*tangent = normalize(tangent - dot(tangent, cnormal) * cnormal);*/
    /*bitangent = cross(cnormal, tangent);*/

    return glm::mat3x3(tangent, bitangent, cnormal);
}

void Model::updateAnimation(float dt) {
    auto* action = anim->getActiveAction();
    if (action == nullptr) {
        return;
    }
    if (mTransform.mObjectInfo.isAnimated) {
        action->mAnimationSecond += dt * 1000.0;
        auto duration_ms = action->mAnimationDuration * 1000.0;

        if (action->loop) {
            // wrap aroun when looping
            action->mAnimationSecond = std::fmod(action->mAnimationSecond, duration_ms);
        } else {
            // Clamp to end
            if (action->mAnimationSecond >= duration_ms) {
                action->mAnimationSecond = duration_ms;
            }
        }
        anim->update(mScene);

    } else {
        return;
    }

    if (action->hasSkining) {
        if (action != nullptr) {
            for (const auto& [boneName, _] : action->Bonemap) {
                const auto& global = anim->calculatedTransform[boneName];
                const auto& offset = action->Bonemap[boneName]->offsetMatrix;

                auto final = global * offset;

                // if (std::isfinite(final[0][0])) {
                anim->mFinalTransformations[action->Bonemap[boneName]->id] = final;
                // }
            }
        } else {
            for (auto& transformation : anim->mFinalTransformations) {
                transformation = glm::mat4{1.0};
            }
        }
    } else {
        bool shoulddo = false;
        std::unordered_map<std::string, glm::mat4> anims;
        for (const auto& [node_name, node] : mNodeNameMap) {
            shoulddo = true;
            const auto& animation_transform = anim->localTransformation.at(node_name);
            anims[node_name] = animation_transform;
        }
        if (shoulddo) {
            auto& databuffer = mGlobalMeshTransformationData;
            populateGlobalMeshesTransformationBufferForAnim(mRootNode, databuffer, mFlattenMeshes, anims);
            mGlobalMeshTransformationBuffer.queueWrite(databuffer.data());

            mTransform.mDirty = true;
        }
    }
}

Animation* Model::getAnimation() { return anim; }
Action* Model::getDefaultAction() { return mDefaultAction; }
void Model::setDefaultAction(Action* defaultAction) { mDefaultAction = defaultAction; }

CoordinateSystem BaseModel::getCoordinateSystem() const { return mCoordinateSystem; }
void BaseModel::setCoordinateSystem(const CoordinateSystem& cs) { mCoordinateSystem = cs; }

ModelTypes BaseModel::getType() const { return mType; }
void BaseModel::setType(ModelTypes type) { mType = type; }

glm::mat4 aiMatrix4x4ToGlm(const aiMatrix4x4& from) {
    glm::mat4 to;
    // Assimp is row-major, GLM is column-major, so transpose
    to[0][0] = from.a1;
    to[0][1] = from.b1;
    to[0][2] = from.c1;
    to[0][3] = from.d1;
    to[1][0] = from.a2;
    to[1][1] = from.b2;
    to[1][2] = from.c2;
    to[1][3] = from.d2;
    to[2][0] = from.a3;
    to[2][1] = from.b3;
    to[2][2] = from.c3;
    to[2][3] = from.d3;
    to[3][0] = from.a4;
    to[3][1] = from.b4;
    to[3][2] = from.c4;
    to[3][3] = from.d4;
    return to;
}
// Modified processNode to pass parent transformation
void Model::processNode(Registery<std::string, Texture>* textureReg, aiNode* node, const aiScene* scene,
                        const glm::mat4& parentTransform) {
    // Compute global transformation for this node
    // glm::mat4 nodeTransform =;
    // aiMatrix4x4ToGlm(node->mTransformation);
    glm::mat4 globalTransform = parentTransform * AiToGlm(node->mTransformation);

    if (getName() == "house") {
        std::cout << glm::to_string(globalTransform) << "\n";
    }

    // Process meshes in this node
    for (uint32_t i = 0; i < node->mNumMeshes; i++) {
        unsigned int mid = node->mMeshes[i];
        aiMesh* mesh = scene->mMeshes[mid];
        processMesh(textureReg, mesh, scene, mid, glm::mat4{1.0});
    }

    // Recursively process child nodes
    for (uint32_t i = 0; i < node->mNumChildren; i++) {
        processNode(textureReg, node->mChildren[i], scene, glm::mat4{1.0});
    }
}

void loaderCallback(TextureLoader::LoadRequest* request) {
    // Heavy work: read file + generate mipmaps on CPU
    request->baseTexture->writeBaseTexture(request->path);
    request->baseTexture->uploadToGPU(request->queue);
    request->promise.set_value(request->baseTexture);
}

void Model::processMesh(Registery<std::string, Texture>* textureReg, aiMesh* mesh, const aiScene* scene,
                        unsigned int meshId, const glm::mat4& globalTransform) {
    aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];
    {
        float opacity = 1.0f;
        material->Get(AI_MATKEY_OPACITY, opacity);
        // std::cout << ")))))))))))))))))))) Opacity for this mesh is " << opacity << std::endl;
    }
    std::map<size_t, std::vector<std::pair<size_t, float>>> vertex_weights;
    mFlattenMeshes[mMeshNumber] = {};
    size_t index_offset = mFlattenMeshes[mMeshNumber].mVertexData.size();

    if (mesh->HasBones() && !anim->actions.empty()) {
        Action* action = anim->actions.begin()->second;
        for (uint32_t i = 0; i < mesh->mNumBones; ++i) {
            const auto* bone = mesh->mBones[i];
            for (size_t j = 0; j < bone->mNumWeights; ++j) {
                const char* name = bone->mName.C_Str();

                auto& vid = bone->mWeights[j].mVertexId;
                if (vertex_weights.count(vid) == 0) {
                    vertex_weights[vid] = {};
                }
                if (action && action->Bonemap.contains(name)) {
                    vertex_weights[vid].emplace_back(action->Bonemap[name]->id, bone->mWeights[j].mWeight);
                }
            }
        }
    }

    // Compute normal transformation (inverse transpose for normals)
    // glm::mat4 normalTransform = glm::transpose(glm::inverse(globalTransform));
    glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(globalTransform)));

    glm::mat4 yUpToZUp = glm::mat4(1.0f);
    yUpToZUp = glm::rotate(yUpToZUp, glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));  // 90° around X
    glm::mat3 rot3 = glm::mat3(yUpToZUp);
    //
    for (uint32_t i = 0; i < mesh->mNumVertices; i++) {
        VertexAttributes vertex;

        // Transform vertex position
        glm::vec4 pos(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z, 1.0f);

        pos = globalTransform * pos;
        glm::vec3 vector(pos.x, pos.y, pos.z);
        pos = yUpToZUp * pos;
        vertex.position = glm::vec3{std::move(pos)};

        glm::mat4 swap{1.0};  // identity matrix for default case
        if (getCoordinateSystem() == CoordinateSystem::Z_UP) {
            swap = {{1, 0, 0, 0}, {0, 0, -1, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}};
        }
        auto temp = swap * glm::vec4{vertex.position, 1.0};
        vertex.position = glm::vec3{temp};

        size_t bid_cnt = 0;
        if (mesh->HasBones()) {
            for (const auto& [bid, bwg] : vertex_weights[i]) {
                vertex.boneIds[bid_cnt % 4] = bid;
                vertex.weights[bid_cnt % 4] = bwg;
                ++bid_cnt;
            }
        }

        // Update bounding box
        min.x = std::min(min.x, vertex.position.x);
        min.y = std::min(min.y, vertex.position.y);
        min.z = std::min(min.z, vertex.position.z);
        max.x = std::max(max.x, vertex.position.x);
        max.y = std::max(max.y, vertex.position.y);
        max.z = std::max(max.z, vertex.position.z);

        if (mesh->HasNormals()) {
            // Transform normal
            glm::vec3 normal(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
            normal = normalMatrix * normal;
            vertex.normal = rot3 * normal;
            auto temp = swap * glm::vec4{vertex.normal, 0.0};
            vertex.normal = glm::vec3{std::move(temp)};
        }

        aiColor4D baseColor(1.0f, 0.0f, 1.0f, 1.0f);
        material->Get(AI_MATKEY_COLOR_DIFFUSE, baseColor);
        vertex.color = glm::vec3(baseColor.r, baseColor.g, baseColor.b);

        if (mesh->mTextureCoords[0]) {
            glm::vec2 vec;
            vec.x = mesh->mTextureCoords[0][i].x;
            vec.y = mesh->mTextureCoords[0][i].y;
            vertex.uv = vec;
            if (mesh->mTangents && mesh->mBitangents) {
                // Transform tangent
                glm::vec3 tangent(mesh->mTangents[i].x, mesh->mTangents[i].y, mesh->mTangents[i].z);
                tangent = normalMatrix * tangent;
                vertex.tangent = rot3 * tangent;
                vertex.tangent = glm::vec3{swap * glm::vec4{vertex.tangent, 0.0}};
                vertex.tangent =
                    glm::normalize(vertex.tangent - vertex.normal * glm::dot(vertex.normal, vertex.tangent));

                // Transform bitangent
                glm::vec3 bitangent(mesh->mBitangents[i].x, mesh->mBitangents[i].y, mesh->mBitangents[i].z);
                bitangent = normalMatrix * bitangent;
                vertex.biTangent = rot3 * bitangent;
                vertex.biTangent = glm::vec3{swap * glm::vec4{vertex.biTangent, 0.0}};
                vertex.biTangent = glm::cross(vertex.normal, vertex.tangent);
            }
        } else {
            vertex.uv = glm::vec2{0.0f, 0.0f};
        }

        mFlattenMeshes[mMeshNumber].mVertexData.push_back(vertex);
    }
    mFlattenMeshes[mMeshNumber].mName = mesh->mName.C_Str();

    for (uint32_t i = 0; i < mesh->mNumFaces; i++) {
        aiFace face = mesh->mFaces[i];
        for (uint32_t j = 0; j < face.mNumIndices; j++) {
            mFlattenMeshes[mMeshNumber].mIndexData.push_back((uint32_t)face.mIndices[j] + index_offset);
        }
    }

    auto& mmesh = mFlattenMeshes[mMeshNumber];

    auto base_path = std::filesystem::path(mPath).parent_path();

    auto load_texture = [&](aiTextureType type, MaterialProps flag, std::shared_ptr<Texture>* target) {
        for (uint32_t i = 0; i < material->GetTextureCount(type); i++) {
            mmesh.mMaterial.setFlag(flag, true);
            mmesh.mMaterialName = material->GetName().C_Str();

            aiString str;
            material->GetTexture(type, i, &str);
            std::string texture_path = (std::filesystem::path(base_path) / std::string(str.C_Str())).string();

            size_t pos = 0;
            while ((pos = texture_path.find("%20", pos)) != std::string::npos) {
                texture_path.replace(pos, 3, " ");  // replace 3 chars ("%20") with 1 space
                pos += 1;                           // move past the inserted space
            }

            auto texture = Texture::asyncLoadTexture(
                textureReg, *mRc, texture_path, "",
                [](std::shared_ptr<Texture> texture, void* arg) {
                    reinterpret_cast<Mesh*>(arg)->isTransparent = texture->isTransparent();
                },
                (void*)&mmesh);
            if (texture != nullptr) {
                *target = texture;
                setTransparent(mmesh.isTransparent);
            }
        }
    };

    if (mmesh.mTexture == nullptr) {
        load_texture(aiTextureType_DIFFUSE, MaterialProps::HasDiffuseMap, &mmesh.mTexture);
    }
    if (mmesh.mSpecularTexture == nullptr) {
        load_texture(aiTextureType_DIFFUSE_ROUGHNESS, MaterialProps::HasRoughnessMap, &mmesh.mSpecularTexture);
    }
    if (mmesh.mNormalMapTexture == nullptr) {
        load_texture(aiTextureType_HEIGHT, MaterialProps::HasNormalMap, &mmesh.mNormalMapTexture);
    }
    if (mmesh.mNormalMapTexture == nullptr) {
        load_texture(aiTextureType_NORMALS, MaterialProps::HasNormalMap, &mmesh.mNormalMapTexture);
    }
    mFlattenMeshes[mMeshNumber].meshId = meshId;
    mMeshNumber++;
}

std::unique_ptr<ImportNode> computeImportNodes(const aiNode* node) {
    auto imp = std::make_unique<ImportNode>();
    imp->mName = node->mName.C_Str();
    imp->mTransformation = node->mTransformation;

    imp->mChildren.reserve(node->mNumChildren);
    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        imp->mChildren.push_back(computeImportNodes(node->mChildren[i]));
    }
    return imp;
}

Model& Model::load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                   Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                   BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path, WGPUBindGroupLayout layout) {
    // load model from disk
    (void)layout;
    mName = name;
    mRc = rc;
    mDefaultPipeline = defaultPipeline;
    mRendererDefaultTextureBindGroup = defaultTextureBindGroup;
    mRendererGeneralInfoBindGroup = GeneralInfoBindgroup;

    // app: resources
    Drawable::configure(rc);

    std::string warn;
    std::string err;

    Assimp::Importer importer{};
    const aiScene* const scene =
        importer.ReadFile(path.string().c_str(), aiProcess_Triangulate | aiProcess_FlipUVs |
                                                     aiProcess_CalcTangentSpace | aiProcess_JoinIdenticalVertices);
    if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
        std::cout << std::format("Assimp - Error while loading model {} : {}\n", (const char*)path.c_str(),
                                 importer.GetErrorString());
    } else {
        std::cout << std::format("Assimp - Succesfully loaded model {}\n", (const char*)path.c_str());
    }
    mTransform.mObjectInfo.isAnimated = anim->initAnimation(scene, getName());
    updateAnimation(0);

    mRootNode = Node::buildNodeTree(scene->mRootNode, nullptr, mNodeNameMap);

    // app: texture registery and resource
    processNode(textureReg, scene->mRootNode, scene, glm::mat4{1.0});

    mHasAnimation = scene->HasAnimations();
    mScene = computeImportNodes(scene->mRootNode).release();

    mGlobalMeshTransformationData.reserve(mFlattenMeshes.size());
    mGlobalMeshTransformationData.resize(mFlattenMeshes.size());
    populateGlobalMeshesTransformationBuffer(mRootNode, mGlobalMeshTransformationData, mFlattenMeshes, {});

    return *this;
}

void BaseModel::setInstanced(Instance* instance) { this->instance = instance; }
void BaseModel::setVisible(bool visibility) { mIsVisible = visibility; }
bool BaseModel::getVisible() const { return mIsVisible; }

void BaseModel::addChildren(BaseModel* child) {
    auto new_local_transform = glm::inverse(getGlobalTransform()) * child->mTransform.mTransformMatrix;

    glm::vec3 position = glm::vec3(new_local_transform[3]);
    // child->mTransform.mPosition = position;
    child->moveTo(position);

    glm::vec3 scale;
    scale.x = glm::length(glm::vec3(new_local_transform[0]));
    scale.y = glm::length(glm::vec3(new_local_transform[1]));
    scale.z = glm::length(glm::vec3(new_local_transform[2]));
    // child->mTransform.mScale = scale;
    child->mParent = this;
    child->scale(scale);
    child->mTransform.getLocalTransform();

    mChildrens.push_back(child);
}

Model& Model::setFoliage() {
    mTransform.mDirty = true;
    // mTransform.mObjectInfo.isFoliage = 1;
    return *this;
}

Model& Model::useTexture(bool use) {
    mTransform.mDirty = true;
    // mTransform.mObjectInfo.useTexture = use ? 1 : 0;
    return *this;
}

BaseModel& BaseModel::moveBy(const glm::vec3& translationVec) {
    // justify position by the factor `m`
    mTransform.mDirty = true;
    mTransform.mPosition += translationVec;
    mTransform.mTranslationMatrix = glm::translate(glm::mat4{1.0}, mTransform.mPosition);
    // getLocalTransform();
    getGlobalTransform();
    return *this;
}

BaseModel& BaseModel::moveTo(const glm::vec3& moveVec) {
    mTransform.mDirty = true;
    mTransform.mPosition = moveVec;
    mTransform.mTranslationMatrix = glm::translate(glm::mat4{1.0}, mTransform.mPosition);
    // getLocalTransform();
    getGlobalTransform();
    return *this;
}

void BaseModel::setPosition(const glm::vec3& m) { moveTo(m); }
glm::vec3 BaseModel::getPosition() { return mTransform.getPosition(); }

Model& Model::uploadToGPU() {
    for (auto& [_mat_id, mesh] : mFlattenMeshes) {
        // std::cout << getName() << " mesh has " << mesh.mVertexData.size() << '\n';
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
    // }
    return *this;
};

size_t BaseModel::getVertexCount() const { return mFlattenMeshes.at(0).mVertexData.size(); }

Buffer BaseModel::getIndexBuffer() { return mIndexBuffer; }

void BaseModel::setTransparent(bool value) {
    // for (auto& [mat_id, mesh] : mFlattenMeshes) {
    //     mesh.isTransparent = value;
    // }
    mIsTransparent = value;
}

bool BaseModel::isTransparent() { return mIsTransparent; }

void BaseModel::selected(bool selected) {
    mTransform.mDirty = true;
    mTransform.mObjectInfo.isSelected = selected;
}
bool BaseModel::isSelected() const { return mTransform.mObjectInfo.isSelected; }

void Model::createSomeBinding(Buffer* defaultBoneBuffer, WGPUBindGroupLayout* rendererBGLayouts,
                              Texture* defaultDiffuse, Texture* defaultMetallic, Texture* defaultNormal,
                              std::vector<WGPUBindGroupEntry> bindingData) {
    // release the old bindgroup, if any
    if (mObjectInfoBindGroup != nullptr) {
        wgpuBindGroupRelease(mObjectInfoBindGroup);
        mObjectInfoBindGroup = nullptr;
    }
    std::array<WGPUBindGroupEntry, 3> mBindGroupEntry = {};
    mBindGroupEntry[0].nextInChain = nullptr;
    mBindGroupEntry[0].binding = 0;
    mBindGroupEntry[0].buffer = Drawable::getUniformBuffer().getBuffer();
    mBindGroupEntry[0].offset = 0;
    mBindGroupEntry[0].size = sizeof(ObjectInfo);

    mBindGroupEntry[1].nextInChain = nullptr;
    mBindGroupEntry[1].buffer =
        mTransform.mObjectInfo.isAnimated ? mSkiningTransformationBuffer.getBuffer() : defaultBoneBuffer->getBuffer();
    mBindGroupEntry[1].binding = 1;
    mBindGroupEntry[1].offset = 0;
    mBindGroupEntry[1].size = 100 * sizeof(glm::mat4);

    mBindGroupEntry[2].nextInChain = nullptr;
    mBindGroupEntry[2].buffer = mGlobalMeshTransformationBuffer.getBuffer();
    mBindGroupEntry[2].binding = 2;
    mBindGroupEntry[2].offset = 0;
    mBindGroupEntry[2].size = mFlattenMeshes.size() * sizeof(glm::mat4);

    const auto& databuffer = mGlobalMeshTransformationData;
    mGlobalMeshTransformationBuffer.queueWrite(0, mGlobalMeshTransformationData.data(),
                                               sizeof(glm::mat4) * databuffer.size());

    WGPUBindGroupDescriptor mTrasBindGroupDesc = {};
    mTrasBindGroupDesc.nextInChain = nullptr;
    mTrasBindGroupDesc.entries = mBindGroupEntry.data();
    mTrasBindGroupDesc.entryCount = 3;
    mTrasBindGroupDesc.label = WGPUStringView{"translation bind group", WGPU_STRLEN};
    mTrasBindGroupDesc.layout = rendererBGLayouts[1];

    mObjectInfoBindGroup = wgpuDeviceCreateBindGroup(mRc->device, &mTrasBindGroupDesc);

    for (auto& [mat_id, mesh] : mFlattenMeshes) {
        mesh.binding_data = bindingData;
        // if (mesh.isTransparent) {
        //     continue;
        // }

        auto diffuse_texture_valid = mesh.mTexture != nullptr && mesh.mTexture->isValid();
        mesh.binding_data[0].nextInChain = nullptr;
        mesh.binding_data[0].binding = 0;
        mesh.binding_data[0].textureView =
            diffuse_texture_valid ? mesh.mTexture->getTextureView() : defaultDiffuse->getTextureView();
        mesh.mMaterial.setFlag(MaterialProps::HasDiffuseMap, diffuse_texture_valid);

        auto specular_map_valid = mesh.mSpecularTexture != nullptr && mesh.mSpecularTexture->isValid();
        mesh.binding_data[1].nextInChain = nullptr;
        mesh.binding_data[1].binding = 1;
        mesh.binding_data[1].textureView =
            specular_map_valid ? mesh.mSpecularTexture->getTextureView() : defaultMetallic->getTextureView();
        mesh.mMaterial.setFlag(MaterialProps::HasRoughnessMap, specular_map_valid);

        auto normal_map_valid = mesh.mNormalMapTexture != nullptr && mesh.mNormalMapTexture->isValid();
        mesh.binding_data[2].nextInChain = nullptr;
        mesh.binding_data[2].binding = 2;
        mesh.binding_data[2].textureView =
            normal_map_valid ? mesh.mNormalMapTexture->getTextureView() : defaultNormal->getTextureView();
        mesh.mMaterial.setFlag(MaterialProps::HasNormalMap, normal_map_valid);

        auto& desc = mRendererDefaultTextureBindGroup->getDescriptor();
        desc.entries = mesh.binding_data.data();
        desc.entryCount = mesh.binding_data.size();
        mesh.mTextureBindGroup = wgpuDeviceCreateBindGroup(mRc->device, &desc);

        // Also create and initialize material buffer
        mesh.mMaterialBuffer.setLabel("")
            .setSize(sizeof(ShaderMaterial))
            .setUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst)
            .setMappedAtCraetion(false)
            .create(mRc);
        mesh.mMaterialBuffer.queueWrite(&mesh.mMaterial);

        std::array<WGPUBindGroupEntry, 3> material_bg_entries = {};
        material_bg_entries[0].nextInChain = nullptr;
        material_bg_entries[0].buffer = mesh.mMaterialBuffer.getBuffer();
        material_bg_entries[0].binding = 0;
        material_bg_entries[0].offset = 0;
        material_bg_entries[0].size = sizeof(ShaderMaterial);

        // Also create and initialize material buffer
        mesh.mMeshMapIdx.setLabel("mesh map index")
            .setSize(sizeof(uint32_t))
            .setUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst)
            .setMappedAtCraetion(false)
            .create(mRc);
        mesh.mMeshMapIdx.queueWrite(&mesh.meshId);

        material_bg_entries[1].nextInChain = nullptr;
        material_bg_entries[1].buffer = mesh.mMeshMapIdx.getBuffer();
        material_bg_entries[1].binding = 1;
        material_bg_entries[1].offset = 0;
        material_bg_entries[1].size = sizeof(uint32_t);

        mesh.mWindBuffer.setLabel("wind buffer")
            .setSize(sizeof(WindParams))
            .setUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst)
            .setMappedAtCraetion(false)
            .create(mRc);
        mesh.mWindBuffer.queueWrite(&mesh.mWindParams);

        material_bg_entries[2].nextInChain = nullptr;
        material_bg_entries[2].buffer = mesh.mWindBuffer.getBuffer();
        material_bg_entries[2].binding = 2;
        material_bg_entries[2].offset = 0;
        material_bg_entries[2].size = sizeof(WindParams);

        WGPUBindGroupDescriptor mat_desc = {};
        mat_desc.nextInChain = nullptr;
        mat_desc.entries = material_bg_entries.data();
        mat_desc.entryCount = 3;
        mat_desc.label = WGPUStringView{"mesh material bind group", WGPU_STRLEN};
        mat_desc.layout = rendererBGLayouts[6];

        mesh.mMaterialBindGroup = wgpuDeviceCreateBindGroup(mRc->device, &mat_desc);
    }
}

void updateSocketTransformation(Model* self, BoneSocket* const socket,
                                std::unordered_map<Model*, bool>& calculatedTransform) {
    // Recursively calculate parent socket transformation if parent is socketed also
    if (calculatedTransform.contains(self)) {
        return;
    }
    if (socket->model->mSocket != nullptr) {
        if (!calculatedTransform.contains(self)) {
            updateSocketTransformation(socket->model, socket->model->mSocket, calculatedTransform);
        }
    }
    auto [t, s, r] = decomposeTransformation(socket->update());
    self->moveTo(t);
    self->scale(s);
    self->rotate(normalize(r));
    calculatedTransform[self] = true;
}

void Model::updateSocketTransformation(std::unordered_map<Model*, bool>& calculatedTransforms) {
    if (mSocket != nullptr && !calculatedTransforms.contains(this)) {
        ::updateSocketTransformation(this, mSocket, calculatedTransforms);
    }
}

void Model::update(float dt, float physicSimulating) {
    updateAnimation(dt);

    if (mHasAnimation && anim->getActiveAction() && anim->getActiveAction()->hasSkining) {
        mSkiningTransformationBuffer.queueWrite(0, anim->mFinalTransformations.data(),
                                                anim->mFinalTransformations.size() * sizeof(glm::mat4));
    }

    // Apply position/Rotation changes to the meshes
    if (mPhysicComponent != nullptr && physicSimulating) {
        auto [new_pos, rotation] = mPhysicComponent->getPositionAndRotation();

        glm::vec3 com_pos = new_pos - rotation * mPhysicComponent->localOffset;
        moveTo(com_pos);

        glm::quat flipY = glm::angleAxis(glm::pi<float>(), glm::vec3(0, 1, 0));
        auto end_flip = flipY;
        rotation = (end_flip)*rotation * glm::inverse(end_flip);
        rotate(glm::normalize(rotation));
        if (mPhysicComponent->mDebugLines.has_value()) {
            if (mPhysicComponent->colliderType != ColliderType::TriList) {
                auto [min, max] = getPhysicsAABB();
                auto half_extent = (max - min) * 0.5f;

                glm::mat4 trans{1.0f};
                trans = glm::translate(trans, mTransform.mPosition);
                trans = trans * glm::mat4_cast(mTransform.mOrientation);
                trans = glm::scale(trans, half_extent);

                mPhysicComponent->mDebugLines.value().updateTransformation(trans);
            } else {
                mPhysicComponent->mDebugLines.value().updateTransformation(getGlobalTransform());
            }
        }
    }
    if (instance != nullptr && physicSimulating) {
        for (size_t i = 0; i < instance->getInstanceCount(); ++i) {
            if (instance->mPhysicsComponents[i] == nullptr) {
                continue;
            }
            auto [new_pos, rotation] = instance->mPhysicsComponents[i]->getPositionAndRotation();

            glm::vec3 com_pos = new_pos - rotation * instance->mPhysicsComponents[i]->localOffset;
            instance->moveTo(i, com_pos);

            glm::quat flipY = glm::angleAxis(glm::pi<float>(), glm::vec3(0, 1, 0));
            auto end_flip = flipY;
            rotation = (end_flip)*rotation * glm::inverse(end_flip);
            instance->rotate(i, glm::degrees(glm::eulerAngles(glm::normalize(rotation))));
            instance->mPhysicsComponents[i]
                ->mDebugLines.value()
                .updateTransformation(instance->getGlobalTransform(i))
                .updateVisibility(true);
        }
    }

    // If object is diry, then update its buffer
    if (mTransform.mDirty) {
        Drawable::getUniformBuffer().queueWrite(0, &mTransform.mObjectInfo, sizeof(ObjectInfo));
        for (auto& [id, mesh] : mFlattenMeshes) {
            // TODO, can we write all of these in one batch?
            mesh.mMaterialBuffer.queueWrite(0, &mesh.mMaterial, sizeof(ShaderMaterial));
        }
        mTransform.mDirty = false;
    }
}

void Model::internalDraw(WGPURenderPassEncoder encoder, Node* node) {
    if (!getVisible()) {
        return;
    }

    std::reverse(node->mMeshIndices.begin(), node->mMeshIndices.end());
    for (auto& mid : node->mMeshIndices) {
        auto& mesh = mFlattenMeshes[mid];

        if (!mesh.getVisible()) {
            continue;
        }

        wgpuRenderPassEncoderSetVertexBuffer(encoder, 0, mesh.mVertexBuffer.getBuffer(), 0,
                                             wgpuBufferGetSize(mesh.mVertexBuffer.getBuffer()));
        wgpuRenderPassEncoderSetIndexBuffer(encoder, mesh.mIndexBuffer.getBuffer(), WGPUIndexFormat_Uint32, 0,
                                            wgpuBufferGetSize(mesh.mIndexBuffer.getBuffer()));

        getCustomBindGroup(encoder, mesh);
        if (this->instance != nullptr) {
            wgpuRenderPassEncoderDrawIndexed(encoder, mesh.mIndexData.size(), instance->getInstanceCount(), 0, 0, 0);
        } else {
            wgpuRenderPassEncoderDrawIndexed(encoder, mesh.mIndexData.size(), 1, 0, 0, 0);
        }
    }
}

void Model::drawGraph(WGPURenderPassEncoder encoder, Node* node) {
    if (node == nullptr) {
        return;
    }

    // Draw the node itself
    internalDraw(encoder, node);

    // Draw its childs
    for (auto* child : node->mChildrens) {
        // Drawing functionality
        drawGraph(encoder, child);
    }
}

void Model::drawHirarchy(WGPURenderPassEncoder encoder) { drawGraph(encoder, mRootNode); }

void Model::draw(WGPURenderPassEncoder encoder) {
    // WGPUBindGroup active_bind_group = nullptr;
    if (!getVisible()) {
        return;
    }

    for (auto& [mat_id, mesh] : mFlattenMeshes) {
        if (!mesh.getVisible()) {
            continue;
        }
        // active_bind_group = app->getBindingGroup().getBindGroup();

        wgpuRenderPassEncoderSetVertexBuffer(encoder, 0, mesh.mVertexBuffer.getBuffer(), 0,
                                             wgpuBufferGetSize(mesh.mVertexBuffer.getBuffer()));
        wgpuRenderPassEncoderSetIndexBuffer(encoder, mesh.mIndexBuffer.getBuffer(), WGPUIndexFormat_Uint32, 0,
                                            wgpuBufferGetSize(mesh.mIndexBuffer.getBuffer()));
        wgpuRenderPassEncoderSetBindGroup(encoder, 0, mRendererGeneralInfoBindGroup->getBindGroup(), 0, nullptr);

        wgpuRenderPassEncoderSetBindGroup(encoder, 1, mObjectInfoBindGroup, 0, nullptr);
        wgpuRenderPassEncoderSetBindGroup(encoder, 2,
                                          mesh.mTextureBindGroup == nullptr
                                              ? mRendererDefaultTextureBindGroup->getBindGroup()
                                              : mesh.mTextureBindGroup,
                                          0, nullptr);

        wgpuRenderPassEncoderSetBindGroup(encoder, 6, mesh.mMaterialBindGroup, 0, nullptr);
        if (this->instance != nullptr) {
            wgpuRenderPassEncoderDrawIndexedIndirect(encoder, mIndirectDrawArgsBuffer.getBuffer(), 0);
        } else {
            wgpuRenderPassEncoderDrawIndexed(encoder, mesh.mIndexData.size(), 1, 0, 0, 0);
        }
    }
}

#ifdef DEVELOPMENT_BUILD
/*
void Model::userInterface() {
    ImGuiIO& io = ImGui::GetIO();

    // Determine the drag speed based on modifier keys
    float drag_speed = 1.0f;  // Default speed
    bool lock_scale = false;
    if (io.KeyCtrl) {
        drag_speed = 0.1f;  // Finer control when Ctrl is held
    } else if (io.KeyShift) {
        lock_scale = true;
    }

    if (ImGui::CollapsingHeader("Transformations",
                                ImGuiTreeNodeFlags_DefaultOpen)) {  // DefaultOpen makes it open initially
        bool happend = false;
        ImGui::Text("Coordinate sysmte is :");
        ImGui::SameLine();
        switch (getCoordinateSystem()) {
            case Y_UP: {
                ImGui::TextColored(ImVec4{0.0, 1.0, 0.0, 1.0}, "%s", "Y UP");
                break;
            }
            case Z_UP: {
                ImGui::TextColored(ImVec4{0.0, 0.0, 1.0, 1.0}, "%s", "Z UP");
                break;
            }
            default:
                break;
        }

        ImGui::Text("Path is : %s", mPath.c_str());
        if (ImGui::DragFloat3("Position2", glm::value_ptr(mTransform.mPosition), 0.1)) {
            happend = true;
        }

        if (ImGui::DragFloat("Scale x", &mTransform.mScale.x, 0.01)) {
            if (lock_scale) {
                mTransform.mScale = glm::vec3{mTransform.mScale.x};
            }
            happend = true;
        }
        if (ImGui::DragFloat("Scale y", &mTransform.mScale.y, 0.01)) {
            if (lock_scale) {
                mTransform.mScale = glm::vec3{mTransform.mScale.y};
            }
            happend = true;
        }
        if (ImGui::DragFloat("Scale z", &mTransform.mScale.z, 0.01)) {
            if (lock_scale) {
                mTransform.mScale = glm::vec3{mTransform.mScale.z};
            }
            happend = true;
        }

        if (ImGui::DragFloat3("Rotation", glm::value_ptr(mTransform.mEulerRotation), 0.1, -360.0f, 360.0f)) {
            glm::vec3 euler_radians =
                // glm::eulerAngles(glm::normalize(mTransform.mOrientation));
                glm::radians(mTransform.mEulerRotation);

            if (mTransform.mEulerRotation.x < 0) mTransform.mEulerRotation.x += 360.0f;
            if (mTransform.mEulerRotation.y < 0) mTransform.mEulerRotation.y += 360.0f;
            if (mTransform.mEulerRotation.z < 0) mTransform.mEulerRotation.z += 360.0f;
            if (mTransform.mEulerRotation.x > 360.0) mTransform.mEulerRotation.x -= 360.0f;
            if (mTransform.mEulerRotation.y > 360.0) mTransform.mEulerRotation.y -= 360.0f;
            if (mTransform.mEulerRotation.z > 360.0) mTransform.mEulerRotation.z -= 360.0f;

            // euler_radians.y *= -1.0f;
            mTransform.mOrientation = glm::normalize(glm::quat(euler_radians));
            mTransform.mRotationMatrix = glm::toMat4(mTransform.mOrientation);

            happend = true;
        }

        if (happend) {
            moveTo(mTransform.mPosition);
            scale(mTransform.mScale);
            getGlobalTransform();
        }
    }

    {
        static bool vis = false;
        vis = getVisible();
        if (ImGui::Checkbox("is Visible", &vis)) {
            setVisible(vis);
        }
    }
    bool is_animated = mTransform.mObjectInfo.isAnimated;
    if (ImGui::Checkbox("Animated /Rest Pose", &is_animated)) {
        mTransform.mObjectInfo.isAnimated = is_animated;
        mTransform.mDirty = true;
    }

    if (mTransform.mObjectInfo.isAnimated) {
        if (ImGui::CollapsingHeader("Available Actions:  (press to play)", ImGuiTreeNodeFlags_DefaultOpen)) {
            const std::string active_name =
                anim->activeAction == nullptr ? "Select one##selected" : anim->activeAction->name.c_str();
            if (ImGui::BeginCombo("Clips", active_name.c_str())) {
                for (auto& [name, action] : anim->actions) {
                    ImGui::PushID((void*)&action);
                    bool selected = (name == active_name);
                    if (ImGui::Selectable(name.c_str(), selected)) {
                        mTransform.mObjectInfo.isAnimated = true;
                        mTransform.mDirty = true;
                        anim->playAction(name, true);
                    }
                    ImGui::PopID();  // Pop the unique ID for this item
                }
                ImGui::EndCombo();
            }

            ImGui::SameLine();
            if (ImGui::Button("set as default")) {
                mDefaultAction = anim->activeAction;
            }
        }
        ImGui::Text("Default action: %s", mDefaultAction == nullptr ? "None" : mDefaultAction->name.c_str());
    }

    // if (anim != nullptr && anim->getActiveAction() != nullptr && anim->getActiveAction()->hasSkining) {
    //     std::vector<glm::vec4> lines;
    //     std::vector<glm::vec4> linesGreen;
    //
    //     // std::cout << "::::::::::" << std::endl;
    //     for (const auto& [k, i] : anim->calculatedTransform) {
    //         auto trans = mTransform.mTransformMatrix * i;
    //         auto vec = trans * glm::vec4{0.0, 0.0, 0.0, 1.0};
    //         auto vec2 = trans * glm::vec4{0.0, 0.0, k == selectedBone ? 0.3 : 0.2, 1.0};
    //         vec.w = 0;
    //         vec2.w = 1;
    //         // std::cout << ":::::::::: " << glm::to_string(vec) << "   " << glm::to_string(vec2) << std::endl;
    //         if (k == selectedBone) {
    //             linesGreen.push_back(vec);
    //             linesGreen.push_back(vec2);
    //         } else {
    //             lines.push_back(vec);
    //             lines.push_back(vec2);
    //         }
    //     }
    //     auto debuglines = getbonelinegroup();
    //     debuglines.first->updateLines(lines).updateVisibility(true);
    //     if (linesGreen.size() > 0) {
    //         debuglines.second->updateLines(linesGreen).updateVisibility(true);
    //     }
    // }

    if (ImGui::CollapsingHeader("Animations")) {
        if (anim != nullptr && anim->getActiveAction() != nullptr) {
            ImGui::Checkbox("Run Blend test", &runBlenTest);
            for (auto& [name, bone] : anim->getActiveAction()->Bonemap) {
                ImGui::PushID(bone);  // or &mesh
                                      //
                if (ImGui::Button(name.c_str())) {
                    selectedBone = name;
                }
                ImGui::SameLine();

                if (ImGui::Button("walking")) {
                    selectedanimation[name] = anim->getAction("Walk_Loop");
                }

                ImGui::SameLine();
                if (ImGui::Button("Aiming")) {
                    selectedanimation[name] = anim->getAction("ak47_Aim_Loop");
                }
                ImGui::SameLine();
                ImGui::Text(" %s", selectedanimation.count(name) > 0 ? selectedanimation[name]->name.c_str() : "");
                if (name == selectedBone) {
                    ImGui::SameLine();
                    ImGui::Text(" %s", " is selected ");
                }

                ImGui::PopID();
            }
        }
    }

    if (ImGui::CollapsingHeader("Mesh transformations")) {
        for (auto& [id, mesh] : mFlattenMeshes) {
            ImGui::PushID(id);  // or &mesh
            ImGui::Text("%s", mesh.mName.c_str());
            ImGui::Separator();
            auto vis = mesh.getVisible();
            ImGui::Text("This mesh has %s", mesh.isTransparent ? "alpha" : "no alpha");
            if (ImGui::Checkbox("is Visible", &vis)) {
                mesh.setVisible(vis);
            }

            static bool wind_effect = false;
            bool update_wind = false;
            if (ImGui::Checkbox("wind effect", &wind_effect)) {
                mesh.mWindParams.strength = wind_effect ? 0.3 : 0.0;
                update_wind = true;
            }
            if (ImGui::DragFloat("wind strength", &mesh.mWindParams.strength, 0, 1.0)) {
                update_wind = true;
            }
            if (ImGui::DragFloat("wind height factor", &mesh.mWindParams.heightFactor)) {
                update_wind = true;
            }
            if (update_wind) {
                mesh.mWindBuffer.queueWrite(0, &mesh.mWindParams, sizeof(WindParams));
            }

            auto diff_tex = DrawTexturePicker("Diffuse Texture", mesh.mTexture, mApp->mTextureRegistery);
            auto norm_tex = DrawTexturePicker("Normal Texture", mesh.mNormalMapTexture, mApp->mTextureRegistery);
            auto spec_tex = DrawTexturePicker("Specular Texture", mesh.mSpecularTexture, mApp->mTextureRegistery);

            if (diff_tex != nullptr) {
                mesh.mTexture = diff_tex;
                mesh.isTransparent = diff_tex->isTransparent();
                setTransparent(diff_tex->isTransparent());
                createSomeBinding(&app->mDefaultBoneFinalTransformData, app->mBindGroupLayouts.data(),
                                  app->mDefaultDiffuse, app->mDefaultMetallicRoughness, app->mDefaultNormalMap,
                                  mApp->getDefaultTextureBindingData());
            }
            if (norm_tex != nullptr) {
                mesh.mNormalMapTexture = norm_tex;
                mesh.isTransparent = norm_tex->isTransparent();
                setTransparent(norm_tex->isTransparent());
                createSomeBinding(&app->mDefaultBoneFinalTransformData, app->mBindGroupLayouts.data(),
                                  app->mDefaultDiffuse, app->mDefaultMetallicRoughness, app->mDefaultNormalMap, ,
                                  mApp->getDefaultTextureBindingData());
            }
            if (spec_tex != nullptr) {
                mesh.mSpecularTexture = spec_tex;
                mesh.isTransparent = spec_tex->isTransparent();
                setTransparent(spec_tex->isTransparent());
                createSomeBinding(&app->mDefaultBoneFinalTransformData, app->mBindGroupLayouts.data(),
                                  app->mDefaultDiffuse, app->mDefaultMetallicRoughness,
                                  mApp->getDefaultTextureBindingData());
            }

            ImGui::PopID();
        }
        // for (auto& [name, node] : mNodeNameMap) {
        //     ImGui::PushID((void*)node);
        //
        //     ImGui::Text("%s->%s", name.c_str(), node->mParent != nullptr ? node->mParent->mName.c_str() :
        //     "world"); auto [pos, sc, rot] = decomposeTransformation(node->mLocalTransform); bool pos_changed =
        //     ImGui::DragFloat3("post", glm::value_ptr(pos)); bool rot_changed = ImGui::DragFloat3("rot",
        //     glm::value_ptr(rot)); bool scale_changed = ImGui::DragFloat3("scale", glm::value_ptr(sc));
        //     // if (pos_changed || rot_changed || scale_changed) {
        //     //     auto new_global =
        //     //         glm::translate(glm::mat4(1.0f), pos) * glm::mat4_cast(rot) * glm::scale(glm::mat4(1.0f),
        //     sc);
        //     //     glm::mat4 parent_global =
        //     //         (node->mParent != nullptr) ? node->mParent->getGlobalTransform() : glm::mat4(1.0f);
        //     //     glm::mat4 newLocal = glm::inverse(parent_global) * new_global;
        //     //     node->mLocalTransform = newLocal;
        //     //
        //     //     populateGlobalMeshesTransformationBuffer(mApp, mRootNode, mGlobalMeshTransformationData,
        //     //     mFlattenMeshes,
        //     //                                              {});
        //     //
        //     //     auto& databuffer = mGlobalMeshTransformationData;
        //     //     wgpuQueueWriteBuffer(mApp->getRendererResource().queue,
        //     mGlobalMeshTransformationBuffer.getBuffer(),
        //     //     0,
        //     //                          databuffer.data(), sizeof(glm::mat4) * databuffer.size());
        //     // }
        //     ImGui::PopID();  // Pop the unique ID for this item
        // }
    }

    if (ImGui::CollapsingHeader("Instances")) {
        size_t instances_count = instance != nullptr ? instance->mPositions.size() : 0;
        int instances_id = instance != nullptr ? instance->mOffsetID : -1;
        ImGui::LabelText("Instance Id", "id #%d", instances_id);
        if (instance != nullptr) {
            for (size_t i = 0; i < instances_count; ++i) {
                ImGui::PushID((void*)&instance->mPositions[i]);
                ImGui::LabelText("Label", "instance #%ld", i);
                if (ImGui::DragFloat3("pos", glm::value_ptr(instance->mPositions[i]), 0.01)) {
                    instance->createInstanceWrapper(i).moveTo(instance->mPositions[i]);
                }
                if (ImGui::DragFloat3("scale", glm::value_ptr(instance->mScale[i]), 0.01)) {
                    instance->createInstanceWrapper(i).moveTo(instance->mPositions[i]);
                }
                if (ImGui::DragFloat3("rot", glm::value_ptr(instance->mRotation[i]), 1.0)) {
                    instance->createInstanceWrapper(i).rotate(instance->mRotation[i]);
                }

                ImGui::PopID();  // Pop the unique ID for this item
            }

            if (ImGui::Button("New instance")) {
                size_t new_idx = instance->duplicateLastInstance(this);
                mApp->mInstanceManager->getInstancingBuffer().queueWrite(
                    ((InstanceManager::MAX_INSTANCE_COUNT * instance->mOffsetID) + new_idx) * sizeof(InstanceData),
                    &instance->mInstanceBuffer[new_idx], sizeof(InstanceData));
            }
            if (ImGui::Button("Export instances info")) {
                instance->dumpJson();
            }
        } else {
            ImGui::TextColored(ImVec4(1.0, 0.0, 0.0, 1.0), "No Instance!");
            ImGui::SameLine();
            if (ImGui::Button("Enable Instancing")) {
                auto* ins = new Instance{{mTransform.getPosition()},
                                         {mTransform.getEulerRotation()},
                                         {mTransform.getScale()},
                                         {false},
                                         glm::vec4{min, 1.0f},
                                         glm::vec4{max, 1.0f},
                                         {}};
                ins->parent = this;
                // ins->mApp = mApp;
                ins->mManager = mApp->mInstanceManager;
                ins->mPositions = {};
                ins->mScale = {};

                ins->mOffsetID = mApp->mInstanceManager->getNewId();
                mTransform.mObjectInfo.instanceOffsetId = ins->mOffsetID;
                mTransform.mDirty = true;
                setInstanced(ins);

                ins->mManager->getInstancingBuffer().queueWrite(
                    (InstanceManager::MAX_INSTANCE_COUNT * ins->mOffsetID) * sizeof(InstanceData),
                    ins->mInstanceBuffer.data(), sizeof(InstanceData) * (ins->mInstanceBuffer.size()));

                mIndirectDrawArgsBuffer.setLabel(("indirect draw args buffer for " + getName()).c_str())
                    .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_Indirect | WGPUBufferUsage_CopySrc |
                              WGPUBufferUsage_CopyDst)
                    .setSize(sizeof(DrawIndexedIndirectArgs))
                    .setMappedAtCraetion()
                    .create(&mApp->getRendererResource());
            }
        }
    }

    if (ImGui::CollapsingHeader("Materials")) {
        static bool open_texture_popup = false;
        static Model* selected_model = nullptr;
        static Mesh* selected_mesh = nullptr;
        static std::shared_ptr<Texture> slot = nullptr;
        static int texture_type = 0;

        if (open_texture_popup) {
            ImGui::Text("Selecting for %s ", getName().c_str());
            ImGui::OpenPopup("Select material");
            if (ImGui::BeginPopupModal("Select material", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::Text("Selecting for %s ", getName().c_str());
                if (ImGui::BeginTable("##mat_table", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::Text("Selecting for %s ", getName().c_str());
                    for (const auto& [name, mat] : mApp->mMaterialRegistery->list()) {
                        ImGui::PushID(mat.get());
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        if (ImGui::Selectable(name.c_str(), false)) {
                            selected_mesh->setMatreial(mat);
                            selected_model->createSomeBinding(mApp, mApp->getDefaultTextureBindingData());

                            open_texture_popup = false;
                            selected_mesh = nullptr;
                            texture_type = 0;
                            selected_model = nullptr;
                        }
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Image((ImTextureID)(intptr_t)mat->mDiffuseMap->getTextureView(), ImVec2(20.0, 20.0));
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                if (ImGui::Button("close")) {
                    open_texture_popup = false;
                    selected_mesh = nullptr;
                    texture_type = 0;
                    selected_model = nullptr;
                }
                ImGui::EndPopup();
            }
        }
        if (ImGui::BeginTable("##tex_table", 2, ImGuiTableFlags_SizingStretchProp)) {
            for (auto& [id, mesh] : mFlattenMeshes) {
                ImGui::PushID((void*)&mesh);
                ImGui::Separator();
                ImGui::TableNextRow();
                ImGui::Text("%s", mesh.mMaterialName.c_str());
                ImGui::TableSetColumnIndex(0);
                bool has_normal = mesh.mMaterial.hasFlag(MaterialProps::HasNormalMap);

                auto has_normal_tex = mesh.mNormalMapTexture && mesh.mNormalMapTexture->isValid();
                auto has_diffuse_tex = mesh.mTexture && mesh.mTexture->isValid();
                auto has_spec_tex = mesh.mSpecularTexture && mesh.mSpecularTexture->isValid();

                ImGui::Text("%s", mesh.mName.c_str());

                if (has_normal_tex) {
                    ImGui::Image((ImTextureID)(intptr_t)mesh.mNormalMapTexture->getTextureView(), ImVec2(20.0, 20.0));
                } else {
                    if (ImGui::Button("+##normal", ImVec2(20, 20))) {
                        open_texture_popup = true;
                        selected_mesh = &mesh;
                        texture_type = 1;
                        selected_model = this;
                    }
                }
                if (has_spec_tex) {
                    ImGui::Image((ImTextureID)(intptr_t)mesh.mSpecularTexture->getTextureView(), ImVec2(20.0, 20.0));
                } else {
                    if (ImGui::Button("+##spec", ImVec2(20, 20))) {
                        open_texture_popup = true;
                        selected_mesh = &mesh;
                        texture_type = 2;
                        selected_model = this;
                    }
                }
                if (has_diffuse_tex) {
                    ImGui::Image((ImTextureID)(intptr_t)mesh.mTexture->getTextureView(), ImVec2(20.0, 20.0));
                } else {
                    if (ImGui::Button("+##diffuse", ImVec2(20, 20))) {
                        open_texture_popup = true;
                        selected_mesh = &mesh;
                        texture_type = 3;
                        selected_model = this;
                    }
                }
                ImGui::TableSetColumnIndex(1);

                if (ImGui::Checkbox("Has Normal Map", &has_normal)) {
                    mesh.mMaterial.setFlag(MaterialProps::HasNormalMap, has_normal);
                    mTransform.mDirty = true;
                }
                bool has_specular = mesh.mMaterial.hasFlag(MaterialProps::HasRoughnessMap);
                if (ImGui::Checkbox("Has Specular Map", &has_specular)) {
                    mesh.mMaterial.setFlag(MaterialProps::HasRoughnessMap, has_specular);
                    mTransform.mDirty = true;
                }
                bool has_diffuse = mesh.mMaterial.hasFlag(MaterialProps::HasDiffuseMap);
                if (ImGui::Checkbox("Has Diffuse Map", &has_diffuse)) {
                    mesh.mMaterial.setFlag(MaterialProps::HasDiffuseMap, has_diffuse);
                    mTransform.mDirty = true;
                }
                if (ImGui::SliderFloat("Diffuse Value", &mesh.mMaterial.roughness, 0.0f, 1.0f)) {
                    mTransform.mDirty = true;
                }

                bool isflat = mesh.mMaterial.isFlat == 1;
                if (ImGui::Checkbox("isFlat", &isflat)) {
                    mesh.mMaterial.isFlat = isflat;
                    mTransform.mDirty = true;
                }
                if (ImGui::DragFloat3("Uv Values", glm::value_ptr(mesh.mMaterial.uvMultiplier), drag_speed, 100.0f)) {
                    mTransform.mDirty = true;
                }
                ImGui::PopID();  // Pop the unique ID for this item
            }
            ImGui::EndTable();
        }
    }
    if (ImGui::CollapsingHeader("Textures")) {  // DefaultOpen makes it open initially
                                                // if (!mFlattenMeshes.empty()) {
        for (auto& [id, mesh] : mFlattenMeshes) {
            if (ImGui::TreeNode(std::format("Textures {}##texture_{}", id, id).c_str())) {
                if (mesh.mTexture != nullptr && mesh.mTexture->isValid()) {
                    ImGui::Text("Diffuse/Albedo");
                    ImGui::Image((ImTextureID)(intptr_t)mesh.mTexture->getTextureView(),
                                 ImVec2(1920 / 4.0, 1022 / 4.0));
                }
                if (mesh.mSpecularTexture != nullptr && mesh.mSpecularTexture->isValid()) {
                    ImGui::Text("Specular");
                    ImGui::Image((ImTextureID)(intptr_t)mesh.mSpecularTexture->getTextureView(),
                                 ImVec2(1920 / 4.0, 1022 / 4.0));
                }
                if (mesh.mNormalMapTexture != nullptr && mesh.mNormalMapTexture->isValid()) {
                    ImGui::Text("Normal Map");
                    ImGui::Image((ImTextureID)(intptr_t)mesh.mNormalMapTexture->getTextureView(),
                                 ImVec2(1920 / 4.0, 1022 / 4.0));
                }
                ImGui::TreePop();
            }
        }
        // }
    }
    static bool open_physics_popup = true;

    if (ImGui::CollapsingHeader("Physics")) {
        if (open_physics_popup) {
            ImGui::OpenPopup("Create Physics");
            if (ImGui::BeginPopupModal("Create Physics", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                const char* items[] = {"Box", "Capsule", "Concave Tri list", "Compound"};
                static int current_item = 0;
                const char* physic_types[] = {"Static", "Kimematic", "Dynamic"};
                static int current_physic_type = 0;
                static MotionType motion_type = MotionType::Static;
                if (ImGui::Combo("Type", &current_item, items, IM_ARRAYSIZE(items))) {
                    // This runs when selection changes
                }

                if (current_item == 0) {
                    static glm::vec3 box_center = {};
                    static glm::vec3 box_half_ex = {};
                    ImGui::DragFloat3("center", glm::value_ptr(box_center));
                    ImGui::SameLine();
                    if (ImGui::Button("Center to Model")) {
                        auto [min, max] = getPhysicsAABB();
                        box_center = (min + max) * 0.5f;
                        // box_center = mTransform.getPosition();
                    }
                    ImGui::DragFloat3("half extent", glm::value_ptr(box_half_ex));
                    ImGui::SameLine();
                    if (ImGui::Button("Same as Model")) {
                        auto [min, max] = getPhysicsAABB();
                        // auto cenetr = (min + max) * 0.5f;
                        // auto physic_offset = cenetr - mTransform.getPosition();  // glm::vec3{0.0f};
                        box_half_ex = (max - min) * 0.5f;
                    }
                    if (ImGui::Combo("Motion Type", &current_physic_type, physic_types, IM_ARRAYSIZE(physic_types))) {
                        motion_type = static_cast<MotionType>(current_physic_type);
                    }
                    if (ImGui::Button("Create")) {
                        if (current_item == 0) {
                            mPhysicComponent = new PhysicsComponent{
                                physics::createAndAddBody(box_half_ex, box_center, mTransform.getOrientation(),
                                                          motion_type, 0.5, 0.0f, 0.0f, 1.f, false, this)};

                            // auto* bdy = physics::createPhysicFromShape(mesh.mIndexData, mesh.mVertexData,
                            // mTransform.mTransformMatrix);
                        }
                    }
                } else if (current_item == 1) {
                    static glm::vec3 capsule_center = {};
                    static float capsule_height = {};
                    static float capsule_radius = {};
                    ImGui::DragFloat3("center", glm::value_ptr(capsule_center));
                    ImGui::DragFloat("height", &capsule_height);
                    ImGui::DragFloat("radius", &capsule_radius);
                } else if (current_item == 2) {
                    ImGui::Text("Best for Static object like walls");
                }

                if (ImGui::Button("Cancel")) {
                    open_physics_popup = false;
                }
                ImGui::SameLine();

                ImGui::EndPopup();
            }
        }
        if (mPhysicComponent == nullptr) {
            if (ImGui::Button("Add physics")) {
                open_physics_popup = true;
            }

            if (ImGui::Button("Generate Dynamic AABB box")) {
                auto [min, max] = getPhysicsAABB();

                auto center = (min + max) * 0.5f;
                auto physic_offset = center - mTransform.getPosition();  // glm::vec3{0.0f};
                std::cout << "The Physic offset is " << glm::to_string(physic_offset) << std::endl;
                auto half_extent = (max - min) * 0.5f;
                mPhysicComponent = physics::CreatePhysicsBox(physic_offset, half_extent, mTransform.getPosition(),
                                                             MotionType::Dynamic, this);
            }

            if (ImGui::Button("Generate Static AABB box")) {
                auto [min, max] = getPhysicsAABB();

                auto center = (min + max) * 0.5f;
                auto physic_offset = center - mTransform.getPosition();  // glm::vec3{0.0f};
                std::cout << "The Physic offset is " << glm::to_string(physic_offset) << std::endl;
                auto half_extent = (max - min) * 0.5f;
                mPhysicComponent = physics::CreatePhysicsBox(physic_offset, half_extent, mTransform.getPosition(),
                                                             MotionType::Static, this);
            }

            if (ImGui::Button("Generate Dynamic AABB Cylinder")) {
                auto [min, max] = getPhysicsAABB();

                auto center = (min + max) * 0.5f;
                auto physic_offset = center - mTransform.getPosition();
                std::cout << "The Physic offset is " << glm::to_string(physic_offset) << std::endl;
                auto half_extent = (max - min) * 0.5f;
                mPhysicComponent = physics::CreatePhysicsBox(physic_offset, half_extent, mTransform.getPosition(),
                                                             MotionType::Dynamic, this);
            }
        } else {
            ImGui::Text("Has physics type: %d", mPhysicComponent->colliderType);
            ImGui::Text("Has physics already!");
        }

        if (mPhysicComponent != nullptr) {
            if (ImGui::Button("Remove physics")) {
                physics::getBodyInterface().RemoveBody(mPhysicComponent->bodyId);
                delete mPhysicComponent;
                mPhysicComponent = nullptr;
            }
        }
    }
    if (ImGui::CollapsingHeader("Properties")) {
        if (mBehaviour != nullptr) {
            mBehaviour->UI(this, 0);
        } else {
            ImGui::Text("No behaviour for %s", getName().c_str());
        }
    }
}
*/
#endif  // DEVELOPMENT_BUILD

BaseModel& BaseModel::scale(const glm::vec3& s) {
    mTransform.mScale = s;
    mTransform.mDirty = true;
    mTransform.mScaleMatrix = glm::scale(glm::mat4{1.0}, s);
    getGlobalTransform();
    return *this;
}

BaseModel& BaseModel::rotate(const glm::vec3& around, float degree) {
    (void)degree;
    mTransform.mDirty = true;
    mTransform.mEulerRotation += around;
    glm::vec3 euler_radians = glm::radians(mTransform.mEulerRotation);
    mTransform.mRotationMatrix = glm::toMat4(glm::quat(euler_radians));
    mTransform.mOrientation = glm::normalize(glm::quat(euler_radians));
    getGlobalTransform();
    return *this;
}
BaseModel& BaseModel::rotate(const glm::quat& rot) {
    mTransform.mOrientation = glm::normalize(rot);
    mTransform.mRotationMatrix = glm::toMat4(mTransform.mOrientation);
    mTransform.mEulerRotation = glm::degrees(glm::eulerAngles(mTransform.mOrientation));
    getGlobalTransform();
    return *this;
}

void BaseModel::getCustomBindGroup(WGPURenderPassEncoder encoder, Mesh& mesh) {
    (void)encoder;
    (void)mesh;
}
// Pipeline* BaseModel::getPipeline(Application* app) {
//     (void)app;
//     return nullptr;
// }

void Model::getCustomBindGroup(WGPURenderPassEncoder encoder, Mesh& mesh

) {
    wgpuRenderPassEncoderSetBindGroup(encoder, 0, mRendererGeneralInfoBindGroup->getBindGroup(), 0, nullptr);

    wgpuRenderPassEncoderSetBindGroup(encoder, 1, getObjectInfoBindGroup(), 0, nullptr);
    wgpuRenderPassEncoderSetBindGroup(
        encoder, 2,
        mesh.mTextureBindGroup == nullptr ? mRendererDefaultTextureBindGroup->getBindGroup() : mesh.mTextureBindGroup,
        0, nullptr);

    wgpuRenderPassEncoderSetBindGroup(encoder, 6, mesh.mMaterialBindGroup, 0, nullptr);
}

// Pipeline* Model::getPipeline(Application* app) { return app->getPipeline(); }

glm::vec3& Transform::getPosition() { return mPosition; }
glm::vec3& Transform::getScale() { return mScale; }
glm::vec3& Transform::getEulerRotation() { return mEulerRotation; }
glm::quat& Transform::getOrientation() { return mOrientation; }

glm::mat4& Transform::getLocalTransform() {
    mTransformMatrix = mTranslationMatrix * mRotationMatrix * mScaleMatrix;
    mObjectInfo.transformation = mTransformMatrix;
    return mTransformMatrix;
}

glm::mat4 Transform::getGlobalTransform(BaseModel* parent) {
    if (parent == nullptr) {
        return getLocalTransform();
    } else {
        return parent->getGlobalTransform() * getLocalTransform();
    }
}

float AABB::calculateVolume() {
    float dx = std::abs(min.x - max.x);
    float dy = std::abs(min.y - max.y);
    float dz = std::abs(min.z - max.z);

    return dx * dy * dz;
}

glm::vec3 AABB::getAABBSize() {
    float dx = std::abs(min.x - max.x);
    float dy = std::abs(min.y - max.y);
    float dz = std::abs(min.z - max.z);

    return glm::vec3{dx, dy, dz};
}

std::pair<glm::vec3, glm::vec3> BaseModel::getWorldSpaceAABB() {
    glm::vec3 corners[8];
    corners[0] = glm::vec3(min.x, min.y, min.z);
    corners[1] = glm::vec3(max.x, min.y, min.z);
    corners[2] = glm::vec3(min.x, max.y, min.z);
    corners[3] = glm::vec3(min.x, min.y, max.z);
    corners[4] = glm::vec3(max.x, max.y, min.z);
    corners[5] = glm::vec3(max.x, min.y, max.z);
    corners[6] = glm::vec3(min.x, max.y, max.z);
    corners[7] = glm::vec3(max.x, max.y, max.z);

    // 2. Initialize worldMin and worldMax
    glm::vec3 world_min(std::numeric_limits<float>::max());
    glm::vec3 world_max(std::numeric_limits<float>::lowest());  // Equivalent to -FLT_MAX

    // 3. Transform each corner and update worldMin/worldMax
    for (int i = 0; i < 8; ++i) {
        glm::vec4 transformedCorner = getGlobalTransform() * glm::vec4(corners[i], 1.0f);

        world_min.x = glm::min(world_min.x, transformedCorner.x);
        world_min.y = glm::min(world_min.y, transformedCorner.y);
        world_min.z = glm::min(world_min.z, transformedCorner.z);

        world_max.x = glm::max(world_max.x, transformedCorner.x);
        world_max.y = glm::max(world_max.y, transformedCorner.y);
        world_max.z = glm::max(world_max.z, transformedCorner.z);
    }

    return {world_min, world_max};
}

std::pair<glm::vec3, glm::vec3> BaseModel::getPhysicsAABB() {
    // 1. Get full world transform
    glm::mat4 world = getGlobalTransform();  // includes pos + rot + scale

    // 2. Extract translation and scale, zero out rotation
    glm::vec3 scale =
        glm::vec3(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));

    glm::vec3 translation = glm::vec3(world[3]);

    glm::mat4 scaleTranslateOnly = glm::mat4(1.0f);
    scaleTranslateOnly = glm::translate(scaleTranslateOnly, translation);
    scaleTranslateOnly = glm::scale(scaleTranslateOnly, scale);

    // 3. Transform the 8 local corners with only scale+translation
    glm::vec3 localCorners[8] = {
        glm::vec3(min.x, min.y, min.z), glm::vec3(max.x, min.y, min.z), glm::vec3(min.x, max.y, min.z),
        glm::vec3(min.x, min.y, max.z), glm::vec3(max.x, max.y, min.z), glm::vec3(max.x, min.y, max.z),
        glm::vec3(min.x, max.y, max.z), glm::vec3(max.x, max.y, max.z),
    };

    glm::vec3 physMin(+FLT_MAX);
    glm::vec3 physMax(-FLT_MAX);

    for (int i = 0; i < 8; ++i) {
        glm::vec4 t = scaleTranslateOnly * glm::vec4(localCorners[i], 1.0f);
        glm::vec3 p(t.x, t.y, t.z);
        physMin = glm::min(physMin, p);
        physMax = glm::max(physMax, p);
    }

    return {physMin, physMax};
}

glm::vec3 BaseModel::getWorldSpaceAABBCenter() {
    auto [min, max] = getWorldSpaceAABB();
    return (min + max) / 2.0f;
}

std::pair<glm::vec3, glm::vec3> BaseModel::getWorldMin() {
    auto min = getGlobalTransform() * glm::vec4(this->min, 1.0);
    auto max = getGlobalTransform() * glm::vec4(this->max, 1.0);
    return {min, max};
}

const std::string& BaseModel::getName() { return mName; }

Texture* BaseModel::getDiffuseTexture() { return mFlattenMeshes[0].mTexture.get(); }

glm::mat4 BaseModel::getGlobalTransform() {
    auto* root = mParent;
    while (root != nullptr) {
        root = mParent->mParent;
    }

    return mTransform.getGlobalTransform(root);
}

void BaseModel::updateHirarchy() {
    mTransform.mDirty = true;
    for (auto* child : mChildrens) {
        child->updateHirarchy();
        child->mTransform.mObjectInfo.transformation = getGlobalTransform() * child->mTransform.mTransformMatrix;
    }
}

WGPUBindGroup Model::getObjectInfoBindGroup() { return mObjectInfoBindGroup; }
