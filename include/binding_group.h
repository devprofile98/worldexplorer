#ifndef WEBGPUTEST_BINDING_GROUP_H
#define WEBGPUTEST_BINDING_GROUP_H

#include <webgpu/webgpu.h>

#include <vector>

#include "gpu_buffer.h"
#include "rendererResource.h"

// class Application;

enum class BindGroupEntryVisibility { UNDEFINED = 0, VERTEX, FRAGMENT, VERTEX_FRAGMENT, COMPUTE };
enum class TextureSampleType { FLAOT = 0, DEPTH, UINT };
enum class TextureViewDimension { UNDEFINED = 0, VIEW_2D = 0x2, ARRAY_2D = 0x3, CUBE = 0x4 };
enum class BufferBindingType { UNIFORM = 0, STORAGE, STORAGE_READONLY };
enum class SampleType { Filtering = 0, Compare };
enum class StorageTextureAccessMode { NOT_USED = 0, UNDEFINED = 1, WRITE_ONLY = 2, READ_ONLY = 3, READ_WRITE = 4 };

class BindingGroup {
    public:
        BindingGroup(/* args */);
        ~BindingGroup();

        void add(WGPUBindGroupLayoutEntry entry);
        BindingGroup& addTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                 TextureSampleType sampleType, TextureViewDimension viewDim);
        BindingGroup& addTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                 TextureSampleType sampleType, TextureViewDimension viewDim, WGPUTextureView view);
        BindingGroup& addBuffer(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo, BufferBindingType type,
                                uint64_t minBindingSize);
        BindingGroup& addBuffer(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo, BufferBindingType type,
                                Buffer& buffer);
        BindingGroup& addSampler(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo, SampleType type);
        BindingGroup& addSampler(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo, SampleType type,
                                 WGPUSampler sampler);

        BindingGroup& addStorageTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                        StorageTextureAccessMode access, TextureViewDimension viewDim);
        BindingGroup& addStorageTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                        StorageTextureAccessMode access, TextureViewDimension viewDim,
                                        WGPUTextureView view);

        // --- Getter functions
        size_t getEntryCount() const;
        WGPUBindGroupLayoutEntry* getEntryData();
        WGPUBindGroup& getBindGroup();
        WGPUBindGroupDescriptor& getDescriptor();
        std::vector<WGPUBindGroupEntry>& getBindingData();

        std::vector<WGPUBindGroupLayoutEntry> mEntries{};
        WGPUBindGroupLayout createLayout(const RendererResource& resource, const char* label);
        void create(const RendererResource& resource, std::vector<WGPUBindGroupEntry>& bindingData);
        WGPUBindGroup createNew(const RendererResource& resource, std::vector<WGPUBindGroupEntry>& bindingData);

    private:
        WGPUBindGroup mBindGroup;
        WGPUBindGroupLayout mBindGroupLayout;
        WGPUBindGroupLayoutDescriptor mBindGroupLayoutDesc;
        WGPUBindGroupDescriptor mBindGroupDesc;
        std::vector<WGPUBindGroupEntry> mBindingData;
};

#endif  // WEBGPUTEST_BINDING_GROUP_H
