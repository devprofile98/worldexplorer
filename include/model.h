#ifndef WEBGPUTEST_MODEL_H
#define WEBGPUTEST_MODEL_H

#include <assimp/scene.h>

#include <limits>
#include <string>
#include <unordered_map>

// #include "animation.h"
#include "glm/fwd.hpp"
#include "gpu_buffer.h"
#include "texture.h"
#define DEVELOPMENT_BUILD 1

#include <array>
#include <assimp/Importer.hpp>
#include <filesystem>
#include <format>
#include <iostream>
#include <numeric>
#include <vector>

#include "glm/ext.hpp"
#include "glm/glm.hpp"
// #include "instance.h"
#include "mesh.h"
// #include "texture.h"
#include "webgpu/webgpu.h"
#include "webgpu/wgpu.h"

// forward declaration
// class Application;
class BindingGroup;
class Texture;
class BaseModel;
class Instance;
class Pipeline;
// class Registery;
struct Animation;
struct ImportNode;
class PawnBehaviour;
struct BoneSocket;
struct PhysicsComponent;
struct Action;
class InputHandler;

struct alignas(4) DrawIndexedIndirectArgs {
        uint32_t indexCount;
        uint32_t instanceCount;
        uint32_t firstIndex;
        uint32_t baseVertex;
        uint32_t firstInstance;
};

/*
 * hold the object specific configuration for rendering in shader
 */
struct alignas(16) ObjectInfo {
        glm::mat4 transformation;
        uint32_t instanceOffsetId;
        uint32_t isSelected;
        uint32_t isAnimated;
};

class Node {
    public:
        std::string mName;
        glm::mat4 mLocalTransform;
        Node* mParent;
        std::vector<Node*> mChildrens;
        std::vector<unsigned int> mMeshIndices;

        glm::mat4 getGlobalTransform() const;

        static inline Node* buildNodeTree(aiNode* ainode, Node* parent,
                                          std::unordered_map<std::string, Node*>& nodemap);
};

enum ModelTypes {
    FS = 0,
    CODE,
};

// Hold the properties and needed object to represents the object transformation
class Transform {
        friend class BaseModel;

    public:
        glm::vec3& getPosition();
        glm::vec3& getScale();
        glm::vec3& getEulerRotation();
        glm::quat& getOrientation();
        glm::mat4& getLocalTransform();

        ObjectInfo mObjectInfo;

        glm::vec3 mPosition;
        glm::vec3 mEulerRotation;
        glm::vec3 mScale;

        glm::mat4 mScaleMatrix;
        glm::mat4 mTranslationMatrix;
        glm::mat4 mRotationMatrix;

        glm::mat4 mTransformMatrix;
        glm::quat mOrientation{};
        bool mDirty = true;

    private:
        glm::mat4 getGlobalTransform(BaseModel* parent);
};

class Drawable {
    public:
        Drawable();
        void configure(RendererResource*);
        virtual void draw(WGPURenderPassEncoder encoder);
        virtual void drawHirarchy(WGPURenderPassEncoder encoder);

        Buffer& getUniformBuffer();

    private:
        Buffer mUniformBuffer;
};

class DebugUI {
    public:
        virtual void userInterface() {}
};

// Represents an Axis aligned bounding box
struct AABB {
        using FloatMax = std::numeric_limits<float>;
        glm::vec3 min = glm::vec3{FloatMax::max(), FloatMax::max(), FloatMax::max()};
        glm::vec3 max = glm::vec3{FloatMax::lowest(), FloatMax::lowest(), FloatMax::lowest()};

        float calculateVolume();
        glm::vec3 getAABBSize();
};

struct Transformable {
        virtual Transformable& moveTo(const glm::vec3& to);
        virtual Transformable& rotate(const glm::vec3& to);
};

enum CoordinateSystem {
    Y_UP = 0,
    Z_UP = 1,
};

class BaseModel : public Drawable, public AABB, public DebugUI {
    public:
        BaseModel()
            : mTransform({}, {glm::vec3{0.0}}, glm::vec3{0.0}, glm::vec3{1.0}, glm::mat4{1.0}, glm::mat4{1.0},
                         glm::mat4{1.0}, glm::mat4{1.0}, glm::vec3{0.0, 0.0, 1.0}) {};

        std::string mName;
        std::string mPath = "";
        const std::string& getName();

        Buffer getIndexBuffer();
        virtual size_t getVertexCount() const;
        void setTransparent(bool value = true);
        bool isTransparent();
        Texture* getDiffuseTexture();
        void setInstanced(Instance* instance);
        void setVisible(bool visibility = true);
        bool getVisible() const;

        // standard API ot be used
        void setPosition(const glm::vec3& m);
        glm::vec3 getPosition();

        void selected(bool selected = false);
        bool isSelected() const;
        std::pair<glm::vec3, glm::vec3> getWorldMin();
        std::pair<glm::vec3, glm::vec3> getWorldSpaceAABB();
        std::pair<glm::vec3, glm::vec3> getPhysicsAABB();
        glm::vec3 getWorldSpaceAABBCenter();
        virtual void getCustomBindGroup(WGPURenderPassEncoder encoder, Mesh& mesh);
        // virtual Pipeline* getPipeline();

        void addChildren(BaseModel* child);
        glm::mat4 getGlobalTransform();
        void updateHirarchy();
        CoordinateSystem getCoordinateSystem() const;
        void setCoordinateSystem(const CoordinateSystem& cs);
        virtual ModelTypes getType() const;
        virtual void setType(ModelTypes type);

        BaseModel& moveBy(const glm::vec3& m);
        BaseModel& moveTo(const glm::vec3& m);
        BaseModel& scale(const glm::vec3& s);
        BaseModel& rotate(const glm::vec3& around, float degree);
        BaseModel& rotate(const glm::quat& rot);

        /* Scene graph related property */
        BaseModel* mParent = nullptr;
        Transform mTransform;
        Node* mRootNode = nullptr;
        std::unordered_map<std::string, Node*> mNodeNameMap;

        BoneSocket* mSocket = nullptr;

        Buffer mIndexBuffer = {};
        std::unordered_map<int, Mesh> mFlattenMeshes;
        int mMeshNumber = 0;
        size_t instances = 1;
        Instance* instance = nullptr;
        std::vector<BaseModel*> mChildrens{};
        PhysicsComponent* mPhysicComponent = nullptr;
        PawnBehaviour* mBehaviour = nullptr;
        InputHandler* mInputHandler = nullptr;

    private:
        bool mIsTransparent = false;
        bool mIsVisible = true;
        CoordinateSystem mCoordinateSystem = Z_UP;
        ModelTypes mType = ModelTypes::FS;
};

class Model : public BaseModel {
    public:
        Model(CoordinateSystem cs = Y_UP);

        virtual Model& load(std::string name, RendererResource* rc, Pipeline* defaultPipeline,
                            Registery<std::string, Texture>* textureReg, BindingGroup* defaultTextureBindGroup,
                            BindingGroup* GeneralInfoBindgroup, const std::filesystem::path& path,
                            WGPUBindGroupLayout layout);

        void processMesh(Registery<std::string, Texture>* textureReg, aiMesh* mesh, const aiScene* scene,
                         unsigned int meshId, const glm::mat4& globalTransform);
        void processNode(Registery<std::string, Texture>* textureReg, aiNode* node, const aiScene* scene,
                         const glm::mat4& parentTransform);

        virtual Model& uploadToGPU();
        void getCustomBindGroup(WGPURenderPassEncoder encoder, Mesh& mesh) override;
        // Pipeline* getPipeline() override;
        void draw(WGPURenderPassEncoder encoder) override;
        void drawHirarchy(WGPURenderPassEncoder encoder) override;
        void drawGraph(WGPURenderPassEncoder encoder, Node* node);
        void internalDraw(WGPURenderPassEncoder encoder, Node* node);
        void createSomeBinding(Buffer* defaultBoneBuffer, WGPUBindGroupLayout* rendererBGLayouts,
                               Texture* defaultDiffuse, Texture* defaultMetallic, Texture* defaultNormal,
                               std::vector<WGPUBindGroupEntry> bindingData);

        Model& setFoliage();
        Model& useTexture(bool use = true);

        void updateSocketTransformation(std::unordered_map<Model*, bool>& calculatedTransforms);
        virtual void update(float dt, float physicSimulating = true);

        // Getters
        WGPUBindGroup getObjectInfoBindGroup();
        void updateAnimation(float dt);

        Animation* getAnimation();
        Action* getDefaultAction();
        void setDefaultAction(Action* defaultAction);
        // std::unordered_map<Model*, bool> mCalculatedSocketTransforms;

        Buffer mIndirectDrawArgsBuffer;
        Buffer mSkiningTransformationBuffer;
        Buffer mGlobalMeshTransformationBuffer;

        // const aiScene* mScene;
        ImportNode* mScene;
        bool mHasAnimation = false;

        std::vector<glm::vec3> mBonePosition;
        std::vector<glm::mat4> mGlobalMeshTransformationData;
        WGPUBindGroupEntry mSkiningDataEntry;
        RendererResource* mRc = nullptr;
        BindingGroup* mRendererDefaultTextureBindGroup;
        BindingGroup* mRendererGeneralInfoBindGroup;
        Pipeline* mDefaultPipeline = nullptr;

#ifdef DEVELOPMENT_BUILD
        // Common User-Interface to interact with Object in the Development state
        // This function only gets called in development of the project
        // void userInterface() override;
#endif  // DEVELOPMENT_BUILD

    private:
        Animation* anim;
        Action* mDefaultAction = nullptr;
        Buffer offset_buffer = {};
        WGPUBindGroup mBindGroup = nullptr;
        WGPUBindGroup mObjectInfoBindGroup = nullptr;

        bool mIsLoaded = false;
};

#endif  //! WEBGPUTEST_MODEL_H
