#include "brpch.h"
#include "MaterialPayloadSerializer.h"

#include "Bruno/Content/RuntimeAssetManager.h"
#include "Bruno/Content/Packaging/PakBase.h"
#include "Bruno/Platform/DirectX/Texture2D.h"
#include "Bruno/Renderer/Materials/Material.h"
#include "Bruno/Renderer/Materials/MaterialManager.h"

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kMatPayloadMagic = 0x4D415431u; // "MAT1"
        constexpr uint32_t kMatPayloadVersion = 1u;

        // Escribimos string con longitud de 32 bits para que el formato sea autodescriptivo
        void AppendString(std::vector<uint8_t>& dst, const std::string& str)
        {
            AppendUint32(dst, static_cast<uint32_t>(str.size()));
            if (!str.empty())
            {
                AppendBytes(dst, str.data(), str.size());
            }
        }
    }

    AssetType MaterialPayloadSerializer::GetTargetAssetType() const
    {
        return AssetType::Material;
    }

    bool MaterialPayloadSerializer::Serialize(
        const Asset& asset,
        std::vector<uint8_t>& outPayload,
        AssetSerializeOptions& outOptions) const
    {
        // Validación segura usando tu RTTI o dynamic_cast
        const auto* mat = dynamic_cast<const Material*>(&asset);
        if (!mat)
        {
            return false;
        }

        outPayload.clear();
        outOptions = {};
        outOptions.PreferCompression = true;

        uint32_t flags = 0;
        if (mat->AlbedoMap != 0)          flags |= (1u << 0);
        if (mat->NormalMap != 0)          flags |= (1u << 1);
        if (mat->MetallicRoughnessMap != 0) flags |= (1u << 2);

        float tint[4] = {
            mat->AlbedoTint.x,
            mat->AlbedoTint.y,
            mat->AlbedoTint.z,
            mat->AlbedoTint.w
        };

        AppendUint32(outPayload, kMatPayloadMagic);
        AppendUint32(outPayload, kMatPayloadVersion);
        AppendUint32(outPayload, flags);
        AppendString(outPayload, mat->Name);
        AppendBytes(outPayload, tint, sizeof(tint));
        AppendBytes(outPayload, &mat->MetallicFactor, sizeof(float));
        AppendBytes(outPayload, &mat->RoughnessFactor, sizeof(float));
        AppendUint64(outPayload, static_cast<uint64_t>(mat->AlbedoMap));
        AppendUint64(outPayload, static_cast<uint64_t>(mat->NormalMap));
        AppendUint64(outPayload, static_cast<uint64_t>(mat->MetallicRoughnessMap));

        return true;
    }
}
