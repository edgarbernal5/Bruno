#include "brpch.h"
#include "MaterialDeserializer.h"

#include "Bruno/Content/RuntimeAssetManager.h"
#include "Bruno/Content/Packaging/PakBase.h"
#include "Bruno/Platform/DirectX/Texture2D.h"
#include "Bruno/Renderer/Materials/Material.h"
#include "Bruno/Renderer/Materials/MaterialManager.h"

namespace Bruno
{
    std::shared_ptr<Asset> DeserializeMaterialPayload(const std::vector<uint8_t>& payload, RuntimeAssetManager& assetManager, MaterialManager& materialManager)
    {
        ByteReader reader{ payload.data(), payload.size(), 0 };

        uint32_t magic = 0;
        uint32_t flags = 0;
        float albedoTint[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
        float metallic = 0.0f;
        float roughness = 0.5f;
        uint64_t albedoHandle = 0;
        uint64_t normalHandle = 0;
        uint64_t metallicRoughnessHandle = 0;

        if (!reader.ReadUint32(magic) || magic != kMatPayloadMagic) return nullptr;
        if (!reader.ReadUint32(flags)) return nullptr;
        if (!reader.ReadBytes(albedoTint, sizeof(albedoTint))) return nullptr;
        if (!reader.ReadBytes(&metallic, sizeof(float))) return nullptr;
        if (!reader.ReadBytes(&roughness, sizeof(float))) return nullptr;
        if (!reader.ReadUint64(albedoHandle)) return nullptr;
        if (!reader.ReadUint64(normalHandle)) return nullptr;
        if (!reader.ReadUint64(metallicRoughnessHandle)) return nullptr;

        auto matAsset = std::make_shared<Material>();
        matAsset->AlbedoTint = Math::Vector4(albedoTint[0], albedoTint[1], albedoTint[2], albedoTint[3]);
        matAsset->MetallicFactor = metallic;
        matAsset->RoughnessFactor = roughness;
        matAsset->AlbedoMap = static_cast<AssetHandle>(albedoHandle);
        matAsset->NormalMap = static_cast<AssetHandle>(normalHandle);
        matAsset->MetallicRoughnessMap = static_cast<AssetHandle>(metallicRoughnessHandle);

        MaterialData gpuData{};
        gpuData.AlbedoTint = matAsset->AlbedoTint;
        gpuData.MetallicFactor = matAsset->MetallicFactor;
        gpuData.RoughnessFactor = matAsset->RoughnessFactor;
        gpuData.AlbedoTextureIndex = kInvalidBindlessIndex;
        gpuData.NormalTextureIndex = kInvalidBindlessIndex;

        const uint32_t runtimeMatIndex = materialManager.CreateMaterial(gpuData);
        matAsset->RuntimeMaterialIndex = runtimeMatIndex;

        matAsset->SyncToGPU(materialManager, INVALID_TEXTURE_INDEX, INVALID_TEXTURE_INDEX);
        
        // Resolver texturas de forma asíncrona sin bloquear el hilo actual
        if (matAsset->AlbedoMap != 0)
        {
            assetManager.RequestAssetAsync(
                matAsset->AlbedoMap,
                [matAsset, &materialManager](std::shared_ptr<Asset> loaded)
                {
                    auto tex = std::dynamic_pointer_cast<Texture2D>(loaded);
                    if (!tex) return;

                    matAsset->SetAlbedoTextureIndex(materialManager, tex->GetBindlessIndex());
                });
        }

        if (matAsset->NormalMap != 0)
        {
            assetManager.RequestAssetAsync(
                matAsset->NormalMap,
                [matAsset, &materialManager](std::shared_ptr<Asset> loaded)
                {
                    auto tex= std::dynamic_pointer_cast<Texture2D>(loaded);
                    if (!tex) return;

                    matAsset->SetNormalTextureIndex(materialManager, tex->GetBindlessIndex());
                });
        }

        return matAsset;
    }
}

