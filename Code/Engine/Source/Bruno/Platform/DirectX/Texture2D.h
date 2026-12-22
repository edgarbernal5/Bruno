#pragma once

#include "D3DHelpers.h"
#include "DescriptorAllocator.h"
#include <wrl/client.h>
#include <string>

#include "TextureResource.h"
#include "UploadHeap.h"

namespace Bruno 
{
    struct TexturePayloadData;
    enum class TextureFormat : uint32_t;
    class UploadContext;
    struct TexturePayloadView;
    
    class Texture2D : public TextureResource
    {
        BR_RTTI_DECLARATION(Texture2D, TextureResource);
    
    public:
        Texture2D() = default;
        Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadData& payload);
        ~Texture2D() override = default;
        
        static std::shared_ptr<Texture2D> CreateFromSubresources(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadView& payload);
        
        // Carga desde disco inyectando el SRV directamente en el Mega Heap global
        //Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const std::wstring& filename);
        //Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadData& payload);
    private:
        Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadView& payload);
        
        void InitializeFromPayloadView(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadView& payload);
        
        DescriptorAllocator* m_srvAllocator { nullptr };
    };
}
