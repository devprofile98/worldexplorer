
#ifndef WORLD_EXPLORER_ANIMATION_H
#define WORLD_EXPLORER_ANIMATION_H

#include <glm/fwd.hpp>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "assimp/Importer.hpp"
#include "assimp/scene.h"
#include "glm/gtc/type_ptr.hpp"
#include "model.h"

glm::mat4 AiToGlm(const aiMatrix4x4& aiMat);

struct ImportNode {
        std::string mName;
        aiMatrix4x4 mTransformation;
        std::vector<std::unique_ptr<ImportNode>> mChildren;      // owns its children
        size_t numChildren() const { return mChildren.size(); }  // no need to store separately
};

template <typename T>
struct Keyframe {
        float time;
        T value;  // could be vec3, quat
};

struct AnimationChannel {
        std::vector<Keyframe<glm::vec3>> translations;
        std::vector<Keyframe<glm::quat>> quats;
        std::vector<Keyframe<glm::vec3>> scales;
};

struct Bone {
        int id;
        std::string name;
        glm::mat4 offsetMatrix;
        int parentIndex = -1;
        std::vector<int> childrens;
        AnimationChannel channel;
        bool hasSkining = false;
};

struct Action {
        std::unordered_map<std::string, Bone*> Bonemap;
        std::unordered_map<std::string, Action*> MixedActions;
        double mAnimationSecond = 0.0;
        double mAnimationDuration = 0.0;
        bool loop = false;
        bool hasSkining = false;
        std::string name;
};

struct Animation {
        std::unordered_map<std::string, glm::mat4> calculatedTransform;
        std::unordered_map<std::string, glm::mat4> localTransformation;
        std::vector<glm::mat4> mFinalTransformations;
        std::unordered_map<std::string, Action*> actions;
        size_t activeActionIdx;
        Action* activeAction = nullptr;

        glm::mat4 getLocalTransformAtTime(const char* nodeName, const aiMatrix4x4& nodeTransform, double time);

        void computeGlobalTransforms(ImportNode* node, const glm::mat4& parentGlobal, double time,
                                     std::unordered_map<std::string, glm::mat4>& outGlobalMap,
                                     std::unordered_map<std::string, glm::mat4>& outLocalMap);

        bool initAnimation(const aiScene* scene, std::string name);
        void update(ImportNode* root);
        Action* getActiveAction();
        Action* getAction(const std::string& actionName);
        void playAction(const std::string& name, bool loop = false);
        bool isEnded() const;

        Action* createMaskedAction(const std::vector<std::string>& maskedBones, const char* firstAction,
                                   const char* secondAction);
};

enum class AnchorType {
    Model = 0,
    Mesh,
    Bone,
};

struct BoneSocket {
        BoneSocket(Model* base, std::string anchorName, glm::vec3 positionOffset, glm::vec3 scaleOffset,
                   glm::quat rotationOffset, AnchorType type) noexcept;

        void calculateTransform();
        glm::mat4 update();

        Model* model;
        std::string anchorName;
        glm::vec3 positionOffset;
        glm::vec3 scaleOffset;
        glm::quat rotationOffset;
        AnchorType type;

        // calculated global infos to use with other systems
        glm::vec3 globalPosition;
        glm::vec3 globalScale;
        glm::quat globalRotation;
        // private:
        bool mDirty = false;
        glm::mat4 transform = glm::mat4{1.0};
};

#endif  //! WORLD_EXPLORER_ANIMATION_H
