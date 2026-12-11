
#ifndef WORLD_EXPLORER_CORE_AUDIO_ENGINE
#define WORLD_EXPLORER_CORE_AUDIO_ENGINE

#include <filesystem>
#include <memory>
#include <unordered_map>
#include <vector>

#include "glm/fwd.hpp"
#include "miniaudio.h"

class AudioEngine {
    public:
        struct CachedSound {
                ma_sound* sound = nullptr;
                std::filesystem::path path;
        };
        using CacheType = std::unordered_map<std::string, std::unique_ptr<CachedSound>>;
        bool init();
        void shutdown();
        void updateListener(float px, float py, float pz, float fx, float fy, float fz);
        void playSound3D(const std::string& id, float x, float y, float z);
        void preloadSound(const std::string& id, const std::string& path);
        ma_sound* playStream(const std::string& path, bool loop = false);

        void stopSound(ma_sound* handle);
        ma_sound* playLooping(const std::string& id, float x, float y, float z, bool spatial = true,
                              float playbackSpeed = 1.0);
        ma_sound* playInstance(ma_sound* master, float x, float y, float z, bool spatial, bool loop,
                               float playbackSpeed);
        void setSoundPosition(ma_sound* handle, float x, float y, float z);
        ma_engine* getEngineHandle();

        // private:
        static inline void onSoundEnd(void* userData, ma_sound* sound) {
            auto* self = static_cast<AudioEngine*>(userData);
            self->mFinished.push_back(sound);
        }
        void garbageCollect();

        const CacheType& getSoundsCache() const;

        ma_engine mEngine;
        CacheType mSoundCache;                                                    // never played directly
        std::unordered_map<ma_sound*, std::unique_ptr<ma_sound>> mPlayingSounds;  // active instances
        // std::unordered_map<ma_sound*, std::unique_ptr<ma_sound>> mSounds;
        std::vector<ma_sound*> mFinished;
};

class SoundHandle {
    public:
        SoundHandle();
        SoundHandle(AudioEngine* engine, ma_sound* sound);
        void stop();
        SoundHandle& setPosition(const glm::vec3& position);
        SoundHandle& setPitch(float pitch);
        SoundHandle& loop(bool loop);
        bool isValid() const;

    private:
        AudioEngine* mAudioEngine = nullptr;
        ma_sound* mSound = nullptr;
};

class SoundClip {
    public:
        SoundClip() = default;
        SoundClip(AudioEngine* engine, const std::string& id);
        SoundClip(const SoundClip&) = default;
        SoundClip& operator=(const SoundClip&) = default;
        ~SoundClip();
        SoundHandle playSound3D(const glm::vec3& position, float playbackSpeed = 1.0, bool loop = false);
        SoundHandle playSoundAmbient(float playbackSpeed = 1.0, bool loop = false);
        void stop();

    private:
        ma_sound* mSound = nullptr;
        AudioEngine* mSoundEngine = nullptr;
};

#endif  //! WORLD_EXPLORER_CORE_AUDIO_ENGINE
