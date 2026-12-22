#include "brepch.h"
#include "TextureImporter.h"

#include <DirectXTex.h>

#include "Bruno/Content/AssetHasher.h"
#include "Bruno/Content/CookedCache.h"
#include "Bruno/Content/Serialization/TextureSerialization.h"
#include "Bruno/Platform/DirectX/CommandQueueManager.h"
#include "Bruno/Platform/DirectX/GraphicsDevice.h"
#include "Bruno/Platform/DirectX/GraphicsDevice.h"
#include "Bruno/Platform/DirectX/CommandQueue.h"
#include "Bruno/Platform/DirectX/D3DFunctions.h"
#include "Bruno/Platform/DirectX/Texture2D.h"
#include "Bruno/Platform/DirectX/UploadContext.h"

namespace Bruno
{
	namespace
	{
		constexpr std::array<std::wstring_view, 6> kTextureExtensions = {
			L".png", L".jpg", L".jpeg", L".bmp", L".tga", L".dds"
		};

		std::wstring ToLowerAscii(std::wstring_view text)
		{
			std::wstring result;
			result.reserve(text.size());
			for (wchar_t ch : text)
			{
				result.push_back((ch >= L'A' && ch <= L'Z')
					? static_cast<wchar_t>(ch - L'A' + L'a')
					: ch);
			}
			return result;
		}
	}

	std::span<const std::wstring_view> TextureImporter::GetSupportedExtensions() const
	{
		return kTextureExtensions;
	}
	
	bool TextureImporter::TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset)
	{
		outputAsset.reset();

        // Ajustar a metadata.FilePath si ya unificaste metadata.Filename
        const std::filesystem::path absolutePath = context.GetAbsolutePath(metadata.Filename);
        const std::wstring ext = ToLowerAscii(absolutePath.extension().wstring());

        DirectX::TexMetadata texMeta{};
        DirectX::ScratchImage scratchImage;
        HRESULT hr = E_FAIL;

        if (ext == L".dds")
        {
            hr = DirectX::LoadFromDDSFile(
                absolutePath.c_str(),
                DirectX::DDS_FLAGS_NONE,
                &texMeta,
                scratchImage);
        }
        else if (ext == L".tga")
        {
            hr = DirectX::LoadFromTGAFile(
                absolutePath.c_str(),
                &texMeta,
                scratchImage);
        }
        else
        {
            hr = DirectX::LoadFromWICFile(
                absolutePath.c_str(),
                DirectX::WIC_FLAGS_NONE,
                &texMeta,
                scratchImage);
        }

        if (FAILED(hr) || texMeta.width == 0 || texMeta.height == 0)
        {
            //BT_CORE_ERROR("TextureImporter: Error al cargar '{}'.", absolutePath.string());
            return false;
        }

        if (texMeta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D)
        {
            //BT_CORE_ERROR("TextureImporter: Solo se soportan texturas 2D en '{}'.", absolutePath.string());
            return false;
        }

        // Normalizar a R8G8B8A8 si el formato DXGI no está mapeado en TextureFormat
        TextureFormat engineFormat = D3DFunctions::GetFromDX12Format(texMeta.format);
        if (engineFormat == TextureFormat::Unknown)
        {
            const DXGI_FORMAT targetDxgi = DirectX::IsSRGB(texMeta.format)
                ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
                : DXGI_FORMAT_R8G8B8A8_UNORM;

            DirectX::ScratchImage converted;
            hr = DirectX::Convert(
                scratchImage.GetImages(),
                scratchImage.GetImageCount(),
                texMeta,
                targetDxgi,
                DirectX::TEX_FILTER_DEFAULT,
                DirectX::TEX_THRESHOLD_DEFAULT,
                converted);

            if (FAILED(hr))
            {
                //BT_CORE_ERROR("TextureImporter: Formato DXGI {} no soportado ni convertible en '{}'.",
                //    static_cast<uint32_t>(texMeta.format), absolutePath.string());
                return false;
            }

            scratchImage = std::move(converted);
            texMeta = scratchImage.GetMetadata();
            engineFormat = D3DFunctions::GetFromDX12Format(texMeta.format);
        }

        const bool isSRGB = DirectX::IsSRGB(texMeta.format);
        const bool isBlockCompressed = DirectX::IsCompressed(texMeta.format);

        // Construir vistas en orden array-slice mayor, mip menor (coincide con D3D12CalcSubresource)
        std::vector<TextureSubresourceView> subresourceViews;
        subresourceViews.reserve(texMeta.arraySize * texMeta.mipLevels);

        for (size_t slice = 0; slice < texMeta.arraySize; ++slice)
        {
            for (size_t mip = 0; mip < texMeta.mipLevels; ++mip)
            {
                const DirectX::Image* img = scratchImage.GetImage(mip, slice, 0);
                if (!img || !img->pixels)
                {
                    //BT_CORE_ERROR("TextureImporter: Subrecurso invalido (slice={}, mip={}) en '{}'.",
                    //    slice, mip, absolutePath.string());
                    return false;
                }

                TextureSubresourceView sub{};
                sub.MipIndex = static_cast<uint32_t>(mip);
                sub.ArraySlice = static_cast<uint32_t>(slice);
                sub.RowPitch = static_cast<uint32_t>(img->rowPitch);
                sub.SlicePitch = static_cast<uint32_t>(img->slicePitch);
                sub.Pixels = img->pixels;
                sub.DataSize = static_cast<uint64_t>(img->slicePitch);
                subresourceViews.push_back(sub);
            }
        }

        const std::string sourcePathUtf8 = std::filesystem::path(metadata.Filename).generic_string();

        TexturePayloadView payloadView{};
        payloadView.Width = static_cast<uint32_t>(texMeta.width);
        payloadView.Height = static_cast<uint32_t>(texMeta.height);
        payloadView.MipLevels = static_cast<uint32_t>(texMeta.mipLevels);
        payloadView.ArraySize = static_cast<uint32_t>(texMeta.arraySize);
        payloadView.Format = engineFormat;
        payloadView.IsSRGB = isSRGB;
        payloadView.SourcePath = sourcePathUtf8;
        payloadView.Subresources = subresourceViews;

        // 1. Cocinar TEX1 directo desde ScratchImage local hacia CookedCache
        const uint64_t sourceHash = (metadata.SourceHash != 0)
            ? metadata.SourceHash
            : ComputeFileContentHash(absolutePath);

        std::vector<uint8_t> texPayload;
        if (SerializeTexturePayloadView(payloadView, texPayload))
        {
            if (!context.StoreCookedPayload(
                metadata.Handle,
                AssetType::Texture2D,
                AssetCookVersions::Texture2D,
                sourceHash,
                /*preferCompression=*/!isBlockCompressed,
                texPayload))
            {
                //BT_CORE_WARN("TextureImporter: No se pudo guardar CookedCache para '{}'.",
                //    absolutePath.string());
            }
        }
		auto device = Graphics::GetDevice();
		
		auto& uploadContext = device->GetUploadContext();
		
        // 2. Subir a VRAM (DEFAULT_HEAP). Al salir, scratchImage y texPayload se liberan.
        outputAsset = Texture2D::CreateFromSubresources(
            *device,
            uploadContext,
            device->GetSRVDescriptorAllocator(),
            payloadView);

        return outputAsset != nullptr;
		
		/*auto assetFilename = context.GetAbsolutePath(metadata.Filename);
		
		auto device = Graphics::GetDevice();
		
		auto& uploadContext = device->GetUploadContext();
		auto& commandManager = Graphics::GetCommandQueueManager();
		
		uploadContext.Reset();
		
		outputAsset = std::make_shared<Texture2D>(*device, uploadContext, device->GetSRVDescriptorAllocator(), assetFilename);
		outputAsset->SetHandle(metadata.Handle);

		uint64_t uploadFence = commandManager->ExecuteAndReturnFence(uploadContext);

		commandManager->WaitForGpuFence(uploadFence);

		uploadContext.ClearGarbage();

		return true;*/
	}
}
