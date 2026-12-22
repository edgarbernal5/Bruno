// MaterialSerialization.cpp
#include "brpch.h"
#include "MaterialSerialization.h"

#include "Bruno/Renderer/Materials/Material.h"

#include <cmath>

#include "Bruno/Core/BinaryStream.h"

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kMaterialTextureFlagsMask =
            static_cast<uint32_t>(MaterialPayloadFlags::HasAlbedoMap) |
            static_cast<uint32_t>(MaterialPayloadFlags::HasNormalMap) |
            static_cast<uint32_t>(MaterialPayloadFlags::HasMetallicRoughnessMap);

        constexpr uint32_t kMaterialKnownFlagsMask = kMaterialTextureFlagsMask;

        uint32_t ComputeTextureFlags(uint64_t albedo, uint64_t normal, uint64_t metallicRoughness) noexcept
        {
            uint32_t flags = 0u;
            if (albedo != 0u)            flags |= static_cast<uint32_t>(MaterialPayloadFlags::HasAlbedoMap);
            if (normal != 0u)            flags |= static_cast<uint32_t>(MaterialPayloadFlags::HasNormalMap);
            if (metallicRoughness != 0u) flags |= static_cast<uint32_t>(MaterialPayloadFlags::HasMetallicRoughnessMap);
            return flags;
        }

        bool ValidateMaterialScalars(
            const Math::Vector4& albedoTint,
            float metallicFactor,
            float roughnessFactor) noexcept
        {
            return std::isfinite(albedoTint.x) &&
                   std::isfinite(albedoTint.y) &&
                   std::isfinite(albedoTint.z) &&
                   std::isfinite(albedoTint.w) &&
                   std::isfinite(metallicFactor) &&
                   std::isfinite(roughnessFactor);
        }
    }

    bool SerializeMaterialPayloadView(
        const MaterialPayloadView& view,
        std::vector<uint8_t>& outPayload)
    {
        outPayload.clear();

        if (view.Name.size() > kMaxMaterialNameLength)
        {
            return false;
        }

        const uint32_t rawInputFlags = static_cast<uint32_t>(view.Flags);
        if ((rawInputFlags & ~kMaterialKnownFlagsMask) != 0u)
        {
            return false;
        }

        if (!ValidateMaterialScalars(view.AlbedoTint, view.MetallicFactor, view.RoughnessFactor))
        {
            return false;
        }

        const uint64_t albedoHandle = static_cast<uint64_t>(view.AlbedoMap);
        const uint64_t normalHandle = static_cast<uint64_t>(view.NormalMap);
        const uint64_t mrHandle     = static_cast<uint64_t>(view.MetallicRoughnessMap);

        // Deriva los bits Has*Map desde los handles reales para evitar desincronización
        const uint32_t flags =
            (rawInputFlags & ~kMaterialTextureFlagsMask) |
            ComputeTextureFlags(albedoHandle, normalHandle, mrHandle);

        constexpr size_t kFixedWireBytes = 16u + 4u + (sizeof(uint64_t) * 3u) + (sizeof(float) * 6u);

        BinaryWriter writer(outPayload);
        writer.Reserve(kFixedWireBytes + view.Name.size());

        writer.WriteHeader(kMaterialPayloadMagic, kMaterialPayloadVersion);
        writer.Write<uint32_t>(flags);
        writer.Write<uint32_t>(0u); // Reserved

        if (!writer.WriteString(view.Name))
        {
            outPayload.clear();
            return false;
        }

        writer.Write<uint64_t>(albedoHandle);
        writer.Write<uint64_t>(normalHandle);
        writer.Write<uint64_t>(mrHandle);

        writer.Write<float>(view.AlbedoTint.x);
        writer.Write<float>(view.AlbedoTint.y);
        writer.Write<float>(view.AlbedoTint.z);
        writer.Write<float>(view.AlbedoTint.w);
        writer.Write<float>(view.MetallicFactor);
        writer.Write<float>(view.RoughnessFactor);

        return true;
    }

    bool SerializeMaterialPayloadData(
        const MaterialPayloadData& data,
        std::vector<uint8_t>& outPayload)
    {
        MaterialPayloadView view{};
        view.Name                 = data.Name;
        view.Flags                = data.Flags;
        view.AlbedoMap            = data.AlbedoMap;
        view.NormalMap            = data.NormalMap;
        view.MetallicRoughnessMap = data.MetallicRoughnessMap;
        view.AlbedoTint           = data.AlbedoTint;
        view.MetallicFactor       = data.MetallicFactor;
        view.RoughnessFactor      = data.RoughnessFactor;
        return SerializeMaterialPayloadView(view, outPayload);
    }

    bool SerializeMaterialToPayload(
        const Material& material,
        std::vector<uint8_t>& outPayload)
    {
        MaterialPayloadView view{};
        view.Name                 = material.Name;
        view.AlbedoMap            = material.AlbedoMap;
        view.NormalMap            = material.NormalMap;
        view.MetallicRoughnessMap = material.MetallicRoughnessMap;
        view.AlbedoTint           = material.AlbedoTint;
        view.MetallicFactor       = material.MetallicFactor;
        view.RoughnessFactor      = material.RoughnessFactor;
        return SerializeMaterialPayloadView(view, outPayload);
    }

    bool ParseMaterialPayloadView(
        std::span<const uint8_t> payload,
        MaterialPayloadView& outView)
    {
        if (payload.empty())
        {
            return false;
        }

        BinaryReader reader(payload);
        if (!reader.ValidateHeader(kMaterialPayloadMagic, kMaterialPayloadVersion))
        {
            return false;
        }

        uint32_t rawFlags = 0u;
        uint32_t reserved = 0u;
        if (!reader.Read(rawFlags) || !reader.Read(reserved))
        {
            return false;
        }
        if (reserved != 0u || (rawFlags & ~kMaterialKnownFlagsMask) != 0u)
        {
            return false;
        }

        MaterialPayloadView parsed{};
        parsed.Flags = static_cast<MaterialPayloadFlags>(rawFlags);

        if (!reader.ReadStringView(parsed.Name, kMaxMaterialNameLength))
        {
            return false;
        }

        uint64_t albedoHandle = 0u;
        uint64_t normalHandle = 0u;
        uint64_t mrHandle     = 0u;
        if (!reader.Read(albedoHandle) || !reader.Read(normalHandle) || !reader.Read(mrHandle))
        {
            return false;
        }

        if ((rawFlags & kMaterialTextureFlagsMask) != ComputeTextureFlags(albedoHandle, normalHandle, mrHandle))
        {
            return false;
        }

        parsed.AlbedoMap            = static_cast<AssetHandle>(albedoHandle);
        parsed.NormalMap            = static_cast<AssetHandle>(normalHandle);
        parsed.MetallicRoughnessMap = static_cast<AssetHandle>(mrHandle);

        if (!reader.Read(parsed.AlbedoTint.x) ||
            !reader.Read(parsed.AlbedoTint.y) ||
            !reader.Read(parsed.AlbedoTint.z) ||
            !reader.Read(parsed.AlbedoTint.w) ||
            !reader.Read(parsed.MetallicFactor) ||
            !reader.Read(parsed.RoughnessFactor))
        {
            return false;
        }

        if (!ValidateMaterialScalars(parsed.AlbedoTint, parsed.MetallicFactor, parsed.RoughnessFactor))
        {
            return false;
        }

        if (!reader.IsAtEnd())
        {
            return false;
        }

        outView = parsed;
        return true;
    }

    bool ParseMaterialPayload(
        std::span<const uint8_t> payload,
        MaterialPayloadData& outData)
    {
        MaterialPayloadView view{};
        if (!ParseMaterialPayloadView(payload, view))
        {
            return false;
        }

        MaterialPayloadData result{};
        result.Name.assign(view.Name);
        result.Flags                = view.Flags;
        result.AlbedoMap            = view.AlbedoMap;
        result.NormalMap            = view.NormalMap;
        result.MetallicRoughnessMap = view.MetallicRoughnessMap;
        result.AlbedoTint           = view.AlbedoTint;
        result.MetallicFactor       = view.MetallicFactor;
        result.RoughnessFactor      = view.RoughnessFactor;

        outData = std::move(result);
        return true;
    }
}
