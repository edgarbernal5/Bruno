#include "brpch.h"
#include "Texture2D.h"

#include "GraphicsDevice.h"
#include "UploadContext.h"

#include <DirectXTex.h> // Necesario para cargar texturas

#include "D3DFunctions.h"
#include "Bruno/Content/Serialization/TextureSerialization.h"

namespace Bruno 
{
    BR_RTTI_DEFINITIONS(Texture2D)

    Texture2D::Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator,
        const TexturePayloadData& payload)
    {
        std::vector<TextureSubresourceView> views;
        views.reserve(payload.Subresources.size());

        for (const auto& sub : payload.Subresources)
        {
            if (sub.DataOffset + sub.DataSize > payload.PixelData.size())
            {
                throw std::runtime_error("TexturePayloadData: subrecurso fuera de rango.");
            }
            views.push_back({
                sub.MipIndex,
                sub.ArraySlice,
                sub.RowPitch,
                sub.SlicePitch,
                payload.PixelData.data() + static_cast<size_t>(sub.DataOffset),
                sub.DataSize
            });
        }

        TexturePayloadView view{};
        view.Width = payload.Width;
        view.Height = payload.Height;
        view.MipLevels = payload.MipLevels;
        view.ArraySize = payload.ArraySize;
        view.Format = payload.Format;
        view.IsSRGB = payload.IsSRGB;
        view.SourcePath = payload.SourcePath;
        view.Subresources = views;

        InitializeFromPayloadView(device, uploadContext, srvAllocator, view);
    }

    std::shared_ptr<Texture2D> Texture2D::CreateFromSubresources(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadView& payload)
    {
        return std::shared_ptr<Texture2D>(new Texture2D(device, uploadContext, srvAllocator, payload));
    }

    Texture2D::Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadView& payload)
    {
        InitializeFromPayloadView(device, uploadContext, srvAllocator, payload);
    }

    void Texture2D::InitializeFromPayloadView(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadView& payload)
    {
        if (payload.Width == 0 || payload.Height == 0 || payload.Subresources.empty())
        {
            throw std::runtime_error("TexturePayloadView invalido o vacio.");
        }

        m_srvAllocator = &srvAllocator;
        m_width = payload.Width;
        m_height = payload.Height;
        m_mipMapLevels = (payload.MipLevels > 0) ? payload.MipLevels : 1u;
        m_format = payload.Format;
        m_currentState = ResourceState::Common; // Corrige el desajuste previo con RenderTarget

        const uint32_t arraySize = (payload.ArraySize > 0) ? payload.ArraySize : 1u;
        const DXGI_FORMAT dxgiFormat = D3DFunctions::GetDX12Format(payload.Format); // Reutiliza tu helper existente

        D3D12_RESOURCE_DESC texDesc{};
        texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        texDesc.Width = payload.Width;
        texDesc.Height = payload.Height;
        texDesc.DepthOrArraySize = static_cast<UINT16>(arraySize);
        texDesc.MipLevels = static_cast<UINT16>(m_mipMapLevels);
        texDesc.Format = dxgiFormat;
        texDesc.SampleDesc.Count = 1;
        texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        auto nativeDevice = device.GetNativeDevice();
        const auto heapProps = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);

        ThrowIfFailed(nativeDevice->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &texDesc,
            D3D12_RESOURCE_STATE_COMMON,
            nullptr,
            IID_PPV_ARGS(&m_resource)));

        if (!payload.SourcePath.empty())
        {
            const std::wstring wName(payload.SourcePath.begin(), payload.SourcePath.end());
            SetName(wName);
            m_resource->SetName(wName.c_str());
        }

        std::vector<D3D12_SUBRESOURCE_DATA> d3dSubresources;
        d3dSubresources.reserve(payload.Subresources.size());
        for (const auto& sub : payload.Subresources)
        {
            D3D12_SUBRESOURCE_DATA d3dSub{};
            d3dSub.pData = sub.Pixels;
            d3dSub.RowPitch = static_cast<LONG_PTR>(sub.RowPitch);
            d3dSub.SlicePitch = static_cast<LONG_PTR>(sub.SlicePitch);
            d3dSubresources.push_back(d3dSub);
        }

        if (d3dSubresources.size() == 1)
        {
            uploadContext.UploadTexture(m_resource.Get(), d3dSubresources[0]);
        }
        else
        {
            uploadContext.UploadTexture(
                m_resource.Get(),
                d3dSubresources.data(),
                static_cast<uint32_t>(d3dSubresources.size()));
        }

        m_srvAllocation = srvAllocator.Allocate(1);

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = dxgiFormat;
        if (arraySize > 1)
        {
            srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            srvDesc.Texture2DArray.MostDetailedMip = 0;
            srvDesc.Texture2DArray.MipLevels = m_mipMapLevels;
            srvDesc.Texture2DArray.FirstArraySlice = 0;
            srvDesc.Texture2DArray.ArraySize = arraySize;
        }
        else
        {
            srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Texture2D.MostDetailedMip = 0;
            srvDesc.Texture2D.MipLevels = m_mipMapLevels;
        }

        nativeDevice->CreateShaderResourceView(m_resource.Get(), &srvDesc, m_srvAllocation.CPU);
    }
    
    
    /*Texture2D::Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const std::wstring& filename)
    {
        std::filesystem::path filePath(filename);
        if (!std::filesystem::exists(filePath))
        {
            return;
        }
        
        // Cargar la imagen desde disco
        DirectX::ScratchImage image;
        HRESULT hr = 0;
        
        if (filePath.extension() == ".dds")
        {
            hr = DirectX::LoadFromDDSFile(filename.c_str(), DirectX::DDS_FLAGS_FORCE_RGB, nullptr, image);
        }
        else
        {
            hr = DirectX::LoadFromWICFile(filename.c_str(), DirectX::WIC_FLAGS_NONE, nullptr, image);
        }
        BR_ASSERT(SUCCEEDED(hr), "No se pudo cargar la textura!");

        const auto& metadata = image.GetMetadata();

        m_width = metadata.width;
        m_height = metadata.height;
        m_format = D3DFunctions::GetFromDX12Format(metadata.format);
        m_mipMapLevels = 1;
        
        // Crear el recurso en Default Heap (VRAM pura)
        D3D12_RESOURCE_DESC texDesc = {};
        texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        texDesc.Width = metadata.width;
        texDesc.Height = static_cast<UINT>(metadata.height);
        texDesc.DepthOrArraySize = 1;
        texDesc.MipLevels = 1;
        texDesc.Format = metadata.format;
        texDesc.SampleDesc.Count = 1;
        texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        auto nativeDevice = device.GetNativeDevice();
        
        // ¡La magia de DX12! Nace en estado COMMON
        auto heapProps = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
        ThrowIfFailed(nativeDevice->CreateCommittedResource(
            &heapProps, 
            D3D12_HEAP_FLAG_NONE, 
            &texDesc, 
            D3D12_RESOURCE_STATE_COMMON, 
            nullptr, 
            IID_PPV_ARGS(&m_resource)
        ));
        SetCurrentState(ResourceState::Common);
        
        // Subir los datos asíncronamente usando nuestro motor DMA
        D3D12_SUBRESOURCE_DATA subresourceData{};
        subresourceData.pData = image.GetPixels();
        subresourceData.RowPitch = image.GetImages()->rowPitch;
        subresourceData.SlicePitch = image.GetImages()->slicePitch;

        uploadContext.UploadTexture(m_resource.Get(), subresourceData);

        // Crear el SRV (Shader Resource View)
        m_srvAllocation = srvAllocator.Allocate(1);
    
        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = metadata.format;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        nativeDevice->CreateShaderResourceView(m_resource.Get(), &srvDesc, m_srvAllocation.CPU);
    }

    Texture2D::Texture2D(GraphicsDevice& device, UploadContext& uploadContext, DescriptorAllocator& srvAllocator, const TexturePayloadData& payload)
    {
    }*/
}
