#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>
#include "Bruno/Content/Asset.h"
#include "Bruno/Math/Math.h"

namespace Bruno
{
    class Model;

    inline constexpr uint32_t kModelPayloadMagic            = 0x4D444C31u; // "MDL1"
    inline constexpr uint32_t kModelPayloadVersion          = 1u;
    inline constexpr size_t   kModelPayloadBufferAlignment  = 16u;

    inline constexpr uint32_t kMaxModelNameLength           = 4096u;
    inline constexpr uint32_t kMaxModelSubmeshes            = 1'000'000u;
    inline constexpr uint32_t kMaxModelNodes                = 1'000'000u;
    inline constexpr uint32_t kMaxModelTotalNodeMeshRefs    = 2'000'000u;

    enum class ModelPayloadFlags : uint32_t
    {
        None            = 0,
        Use16BitIndices = 1u << 0,
    };

    inline constexpr ModelPayloadFlags operator|(ModelPayloadFlags a, ModelPayloadFlags b) noexcept
    {
        return static_cast<ModelPayloadFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline constexpr bool HasFlag(ModelPayloadFlags mask, ModelPayloadFlags flag) noexcept
    {
        return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(flag)) != 0u;
    }

    struct SubmeshPayloadDesc
    {
        uint32_t BaseVertex = 0u;
        uint32_t BaseIndex = 0u;
        uint32_t VertexCount = 0u;
        uint32_t IndexCount = 0u;
        uint32_t MaterialIndex = 0xFFFFFFFFu;
        AssetHandle MaterialHandle = AssetHandle::None;
        float BoundsMin[3]{ 0.0f, 0.0f, 0.0f };
        float BoundsMax[3]{ 0.0f, 0.0f, 0.0f };
    };

    struct ModelNodePayloadView
    {
        std::string_view Name;
        int32_t ParentIndex = -1;
        Math::Matrix LocalTransform = Math::Matrix::Identity;
        std::span<const uint32_t> MeshIndices;
    };

    struct ModelNodePayloadData
    {
        std::string Name;
        int32_t ParentIndex = -1;
        Math::Matrix LocalTransform = Math::Matrix::Identity;
        std::vector<uint32_t> MeshIndices;
    };

    // Vista no-propietaria de entrada (ideal para ModelImporter::TryImport sin copiar buffers)
    struct ModelPayloadView
    {
        std::string_view Name;
        uint32_t VertexStride = 0u;
        uint32_t VertexCount = 0u;
        uint32_t IndexCount = 0u;
        uint32_t IndexElementSizeBytes = sizeof(uint32_t); // 2 (uint16_t) o 4 (uint32_t)

        float BoundsMin[3]{ 0.0f, 0.0f, 0.0f };
        float BoundsMax[3]{ 0.0f, 0.0f, 0.0f };

        std::span<const SubmeshPayloadDesc> Submeshes;
        std::span<const ModelNodePayloadView> Nodes;
        std::span<const uint8_t> VertexBytes;
        std::span<const uint8_t> IndexBytes;

        [[nodiscard]] bool Use16BitIndices() const noexcept
        {
            return IndexElementSizeBytes == sizeof(uint16_t);
        }
    };

    // Salida zero-copy para RuntimeAssetManager (VertexBytes/IndexBytes/Name apuntan al buffer fuente)
    struct ParsedModelPayload
    {
        std::string_view Name;
        ModelPayloadFlags Flags = ModelPayloadFlags::None;
        uint32_t VertexStride = 0u;
        uint32_t VertexCount = 0u;
        uint32_t IndexCount = 0u;
        uint32_t IndexElementSizeBytes = sizeof(uint32_t);

        float BoundsMin[3]{ 0.0f, 0.0f, 0.0f };
        float BoundsMax[3]{ 0.0f, 0.0f, 0.0f };

        std::vector<SubmeshPayloadDesc> Submeshes;
        std::vector<ModelNodePayloadData> Nodes;
        std::span<const uint8_t> VertexBytes;
        std::span<const uint8_t> IndexBytes;

        [[nodiscard]] bool Use16BitIndices() const noexcept
        {
            return IndexElementSizeBytes == sizeof(uint16_t);
        }
    };

    // DTO completamente propietario (para persistir más allá del ciclo de vida del buffer .pak)
    struct ModelPayloadData
    {
        std::string Name;
        ModelPayloadFlags Flags = ModelPayloadFlags::None;
        uint32_t VertexStride = 0u;
        uint32_t VertexCount = 0u;
        uint32_t IndexCount = 0u;
        uint32_t IndexElementSizeBytes = sizeof(uint32_t);

        float BoundsMin[3]{ 0.0f, 0.0f, 0.0f };
        float BoundsMax[3]{ 0.0f, 0.0f, 0.0f };

        std::vector<SubmeshPayloadDesc> Submeshes;
        std::vector<ModelNodePayloadData> Nodes;
        std::vector<uint8_t> VertexBytes;
        std::vector<uint8_t> IndexBytes;

        [[nodiscard]] bool Use16BitIndices() const noexcept
        {
            return IndexElementSizeBytes == sizeof(uint16_t);
        }
    };

    [[nodiscard]] bool SerializeModelPayloadView(
        const ModelPayloadView& view,
        std::vector<uint8_t>& outPayload);

    [[nodiscard]] bool SerializeModelPayloadData(
        const ModelPayloadData& data,
        std::vector<uint8_t>& outPayload);

    // Conveniencia para el editor cuando Model conserva copia CPU (GetVertices/GetIndices)
    [[nodiscard]] bool SerializeModelToPayload(
        const Model& model,
        std::vector<uint8_t>& outPayload);

    // Zero-copy sobre los bloques pesados de vértices e índices (requiere mantener vivo 'payload' durante el upload)
    [[nodiscard]] bool ParseModelPayloadView(
        std::span<const uint8_t> payload,
        ParsedModelPayload& outParsed);

    [[nodiscard]] bool ParseModelPayload(
        std::span<const uint8_t> payload,
        ModelPayloadData& outData);
}