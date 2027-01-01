#include "binding_group.h"

#include <webgpu/webgpu.h>

#include <iostream>

#include "rendererResource.h"
#include "wgpu_utils.h"

static void setDefaultValue(WGPUBindGroupLayoutEntry& bindingLayout) {
    bindingLayout = {};
    bindingLayout.buffer.nextInChain = nullptr;
    bindingLayout.buffer.type = WGPUBufferBindingType_BindingNotUsed;
    bindingLayout.buffer.hasDynamicOffset = false;
    bindingLayout.buffer.minBindingSize = 100;

    bindingLayout.sampler.nextInChain = nullptr;
    bindingLayout.sampler.type = WGPUSamplerBindingType_BindingNotUsed;

    bindingLayout.storageTexture.nextInChain = nullptr;
    bindingLayout.storageTexture.access = WGPUStorageTextureAccess_BindingNotUsed;
    bindingLayout.storageTexture.format = WGPUTextureFormat_Undefined;
    bindingLayout.storageTexture.viewDimension = WGPUTextureViewDimension_Undefined;

    bindingLayout.texture.nextInChain = nullptr;
    bindingLayout.texture.multisampled = false;
    bindingLayout.texture.sampleType = WGPUTextureSampleType_BindingNotUsed;
    bindingLayout.texture.viewDimension = WGPUTextureViewDimension_Undefined;
}

WGPUTextureSampleType sampleTypeFrom(TextureSampleType type) {
    WGPUTextureSampleType ret = WGPUTextureSampleType_BindingNotUsed;
    switch (type) {
        case TextureSampleType::FLAOT:
            /* code */
            ret = WGPUTextureSampleType_Float;
            break;

        case TextureSampleType::DEPTH:
            /* code */
            ret = WGPUTextureSampleType_Depth;
            break;

        case TextureSampleType::UINT:
            ret = WGPUTextureSampleType_Uint;
            break;

        default:
            break;
    }

    return ret;
}

WGPUTextureViewDimension viewDimensionFrom(TextureViewDimension dim) {
    WGPUTextureViewDimension ret = WGPUTextureViewDimension_Undefined;
    switch (dim) {
        case TextureViewDimension::VIEW_2D:
            ret = WGPUTextureViewDimension_2D;
            break;
        case TextureViewDimension::CUBE:
            ret = WGPUTextureViewDimension_Cube;
            break;
        case TextureViewDimension::ARRAY_2D:
            ret = WGPUTextureViewDimension_2DArray;
            break;
        default:
            break;
    }

    return ret;
}

WGPUBufferBindingType bufferTypeFrom(BufferBindingType type) {
    WGPUBufferBindingType ret = WGPUBufferBindingType_Undefined;
    switch (type) {
        case BufferBindingType::UNIFORM:
            ret = WGPUBufferBindingType_Uniform;
            break;
        case BufferBindingType::STORAGE:
            ret = WGPUBufferBindingType_Storage;
            break;
        case BufferBindingType::STORAGE_READONLY:
            ret = WGPUBufferBindingType_ReadOnlyStorage;
            break;
        default:
            ret = WGPUBufferBindingType_Undefined;
            break;
    }

    return ret;
}

WGPUSamplerBindingType sampleTypeFrom(SampleType type) {
    WGPUSamplerBindingType ret = WGPUSamplerBindingType_Undefined;
    switch (type) {
        case SampleType::Filtering:
            ret = WGPUSamplerBindingType_Filtering;
            break;
        case SampleType::Compare:
            ret = WGPUSamplerBindingType_Comparison;
            break;
        default:
            break;
    }

    return ret;
}

WGPUShaderStage visibilityFrom(BindGroupEntryVisibility visibleTo) {
    WGPUShaderStage visible_to = WGPUShaderStage_None;
    if (visibleTo == BindGroupEntryVisibility::FRAGMENT) {
        visible_to = WGPUShaderStage_Fragment;
    } else if (visibleTo == BindGroupEntryVisibility::VERTEX) {
        visible_to = WGPUShaderStage_Vertex;
    } else if (visibleTo == BindGroupEntryVisibility::VERTEX_FRAGMENT) {
        visible_to = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    } else if (visibleTo == BindGroupEntryVisibility::COMPUTE) {
        visible_to = WGPUShaderStage_Compute;
    }

    return visible_to;
}

WGPUStorageTextureAccess accessFrom(StorageTextureAccessMode access) {
    WGPUStorageTextureAccess ret = WGPUStorageTextureAccess_Undefined;
    switch (access) {
        case StorageTextureAccessMode::UNDEFINED:
            ret = WGPUStorageTextureAccess_Undefined;
            break;
        case StorageTextureAccessMode::NOT_USED:
            ret = WGPUStorageTextureAccess_BindingNotUsed;
            break;
        case StorageTextureAccessMode::READ_ONLY:
            ret = WGPUStorageTextureAccess_ReadOnly;
            break;
        case StorageTextureAccessMode::WRITE_ONLY:
            ret = WGPUStorageTextureAccess_WriteOnly;
            break;
        case StorageTextureAccessMode::READ_WRITE:
            ret = WGPUStorageTextureAccess_ReadWrite;
            break;
        default:
            break;
    }

    return ret;
}

BindingGroup::BindingGroup(/* args */) { mEntries.reserve(20); }

BindingGroup::~BindingGroup() {}

void BindingGroup::add(WGPUBindGroupLayoutEntry entry) { mEntries.emplace_back(entry); }

BindingGroup& BindingGroup::addTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                       TextureSampleType sampleType, TextureViewDimension viewDim) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.texture.sampleType = sampleTypeFrom(sampleType);
    entry_layout.texture.viewDimension = viewDimensionFrom(viewDim);

    this->add(entry_layout);
    return *this;
}

BindingGroup& BindingGroup::addTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                       TextureSampleType sampleType, TextureViewDimension viewDim,
                                       WGPUTextureView view) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.texture.sampleType = sampleTypeFrom(sampleType);
    entry_layout.texture.viewDimension = viewDimensionFrom(viewDim);
    this->add(entry_layout);

    mBindingData.push_back({.nextInChain = nullptr, .binding = bindingNumber, .textureView = view});
    return *this;
}

BindingGroup& BindingGroup::addStorageTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                              StorageTextureAccessMode access, TextureViewDimension viewDim) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.storageTexture.access = accessFrom(access);
    entry_layout.storageTexture.format = WGPUTextureFormat_RGBA8Unorm;
    entry_layout.storageTexture.viewDimension = viewDimensionFrom(viewDim);
    this->add(entry_layout);
    return *this;
}

BindingGroup& BindingGroup::addStorageTexture(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                              StorageTextureAccessMode access, TextureViewDimension viewDim,
                                              WGPUTextureView view) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.storageTexture.access = accessFrom(access);
    entry_layout.storageTexture.format = WGPUTextureFormat_RGBA8Unorm;
    entry_layout.storageTexture.viewDimension = viewDimensionFrom(viewDim);
    this->add(entry_layout);
    mBindingData.push_back({.nextInChain = nullptr, .binding = bindingNumber, .textureView = view});
    return *this;
}

BindingGroup& BindingGroup::addBuffer(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                      BufferBindingType type, uint64_t minBindingSize) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.buffer.type = bufferTypeFrom(type);
    entry_layout.buffer.minBindingSize = minBindingSize;
    this->add(entry_layout);

    return *this;
}

BindingGroup& BindingGroup::addBuffer(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo,
                                      BufferBindingType type, Buffer& buffer) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.buffer.type = bufferTypeFrom(type);
    entry_layout.buffer.minBindingSize = buffer.getBufferSize();
    this->add(entry_layout);
    mBindingData.push_back({.nextInChain = nullptr,
                            .binding = bindingNumber,
                            .buffer = buffer.getBuffer(),
                            .offset = 0,
                            .size = buffer.getBufferSize()});
    return *this;
}

BindingGroup& BindingGroup::addSampler(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo, SampleType type) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.sampler.type = sampleTypeFrom(type);
    this->add(entry_layout);
    return *this;
}

BindingGroup& BindingGroup::addSampler(uint32_t bindingNumber, BindGroupEntryVisibility visibleTo, SampleType type,
                                       WGPUSampler sampler) {
    WGPUBindGroupLayoutEntry entry_layout = {};
    setDefaultValue(entry_layout);
    entry_layout.binding = bindingNumber;
    entry_layout.visibility = visibilityFrom(visibleTo);
    entry_layout.sampler.type = sampleTypeFrom(type);
    this->add(entry_layout);

    mBindingData.push_back({.nextInChain = nullptr, .binding = bindingNumber, .sampler = sampler});
    return *this;
}

WGPUBindGroupLayout BindingGroup::createLayout(const RendererResource& resource, const char* label) {
    mBindGroupLayoutDesc = {};
    mBindGroupLayoutDesc.nextInChain = nullptr;
    mBindGroupLayoutDesc.label = {label, WGPU_STRLEN};
    mBindGroupLayoutDesc.entryCount = this->getEntryCount();
    mBindGroupLayoutDesc.entries = this->getEntryData();

    // std::cout << "Enteries are " << mBindGroupLayoutDesc.entryCount << " " << mBindGroupLayoutDesc.entries << "\n";
    mBindGroupLayout = wgpuDeviceCreateBindGroupLayout(resource.device, &mBindGroupLayoutDesc);

    return mBindGroupLayout;
}

size_t BindingGroup::getEntryCount() const { return mEntries.size(); };

WGPUBindGroupLayoutEntry* BindingGroup::getEntryData() { return mEntries.data(); };

WGPUBindGroup& BindingGroup::getBindGroup() { return mBindGroup; }

void BindingGroup::create(const RendererResource& resource, std::vector<WGPUBindGroupEntry>& bindingData) {
    // std::cout << "Passed here " << mBindGroupLayoutDesc.entryCount << " " << bindingData.size() << "\n ";
    mBindGroupDesc = {};
    mBindGroupDesc.nextInChain = nullptr;
    mBindGroupDesc.layout = mBindGroupLayout;
    mBindGroupDesc.entryCount = mBindGroupLayoutDesc.entryCount;
    mBindGroupDesc.entries = bindingData.data();
    // std::cout << " bind group infromation " << mBindGroupDesc.entries << " " << mBindGroupLayout << std::endl;
    mBindGroup = wgpuDeviceCreateBindGroup(resource.device, &mBindGroupDesc);
};

WGPUBindGroup BindingGroup::createNew(const RendererResource& resource, std::vector<WGPUBindGroupEntry>& bindingData) {
    mBindGroupDesc = {};
    mBindGroupDesc.nextInChain = nullptr;
    mBindGroupDesc.layout = mBindGroupLayout;
    mBindGroupDesc.entryCount = mBindGroupLayoutDesc.entryCount;
    mBindGroupDesc.entries = bindingData.data();

    return wgpuDeviceCreateBindGroup(resource.device, &mBindGroupDesc);
}

WGPUBindGroupDescriptor& BindingGroup::getDescriptor() { return mBindGroupDesc; }

std::vector<WGPUBindGroupEntry>& BindingGroup::getBindingData() { return mBindingData; }
