#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Bruno/Content/Asset.h"
#include "Bruno/Math/Math.h"

#include "Bruno/Content/AssetHandle.h"

namespace Bruno
{
    class Material;

    constexpr uint32_t kMaterialPayloadMagic   = 0x4D415431u; // "MAT1"
    constexpr uint32_t kMaterialPayloadVersion = 1u;
    inline constexpr uint32_t kMaxMaterialNameLength  = 4096u;
    
    enum class MaterialPayloadFlags : uint32_t
    {
        None                    = 0,
        HasAlbedoMap            = 1u << 0,
        HasNormalMap            = 1u << 1,
        HasMetallicRoughnessMap = 1u << 2,
    };

    inline constexpr MaterialPayloadFlags operator|(MaterialPayloadFlags a, MaterialPayloadFlags b) noexcept
    {
        return static_cast<MaterialPayloadFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline constexpr bool HasFlag(MaterialPayloadFlags mask, MaterialPayloadFlags flag) noexcept
    {
        return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(flag)) != 0u;
    }

    // Vista no-propietaria (zero-copy al serializar o parsear desde .pak/.bcook)
    struct MaterialPayloadView
    {
        std::string_view Name;
        MaterialPayloadFlags Flags = MaterialPayloadFlags::None;

        AssetHandle AlbedoMap = AssetHandle::None;
        AssetHandle NormalMap = AssetHandle::None;
        AssetHandle MetallicRoughnessMap = AssetHandle::None;

        Math::Vector4 AlbedoTint = { 1.0f, 1.0f, 1.0f, 1.0f };
        float MetallicFactor = 0.0f;
        float RoughnessFactor = 0.5f;
    };

    // DTO propietario cuando se necesita retener el material tras liberar el buffer fuente
    struct MaterialPayloadData
    {
        std::string Name;
        MaterialPayloadFlags Flags = MaterialPayloadFlags::None;

        AssetHandle AlbedoMap = AssetHandle::None;
        AssetHandle NormalMap = AssetHandle::None;
        AssetHandle MetallicRoughnessMap = AssetHandle::None;

        Math::Vector4 AlbedoTint = { 1.0f, 1.0f, 1.0f, 1.0f };
        float MetallicFactor = 0.0f;
        float RoughnessFactor = 0.5f;
    };

    [[nodiscard]] bool SerializeMaterialPayloadView(
        const MaterialPayloadView& view,
        std::vector<uint8_t>& outPayload);

    [[nodiscard]] bool SerializeMaterialPayloadData(
        const MaterialPayloadData& data,
        std::vector<uint8_t>& outPayload);

    [[nodiscard]] bool SerializeMaterialToPayload(
        const Material& material,
        std::vector<uint8_t>& outPayload);

    // Zero-copy: outView.Name apunta directamente dentro de 'payload'
    [[nodiscard]] bool ParseMaterialPayloadView(
        std::span<const uint8_t> payload,
        MaterialPayloadView& outView);

    [[nodiscard]] bool ParseMaterialPayload(
        std::span<const uint8_t> payload,
        MaterialPayloadData& outData);
}
