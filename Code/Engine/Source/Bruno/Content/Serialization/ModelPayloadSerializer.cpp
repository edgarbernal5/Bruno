// ModelPayloadSerializer.cpp
#include "brpch.h"
#include "ModelPayloadSerializer.h"

#include "Bruno/Content/Packaging/PakBase.h"
#include "Bruno/Renderer/Model.h"
#include "Bruno/Renderer/Materials/Material.h"

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kMdlPayloadMagic   = 0x4D444C31u; // "MDL1"
        constexpr uint32_t kMdlPayloadVersion = 1u;
    }

    AssetType ModelPayloadSerializer::GetTargetAssetType() const
    {
        return AssetType::Model;
    }

    bool ModelPayloadSerializer::Serialize(
    const Asset& asset,
    std::vector<uint8_t>& outPayload,
    AssetSerializeOptions& outOptions) const
{
    const auto* model = dynamic_cast<const Model*>(&asset);
    if (!model)
    {
        return false;
    }

    const auto& meshes = model->GetMeshes();
    const auto& materials = model->GetMaterials();
    const auto& vertices = model->GetVertices();
    const auto& indices = model->GetIndices();

    if (meshes.empty() || vertices.empty())
    {
        return false;
    }

    // Si serializas VertexPositionNormalTexture o ModelVertex, define el stride explícitamente
    constexpr uint32_t vertexStride = sizeof(ModelVertex);
    constexpr uint32_t indexSizeBytes = sizeof(uint32_t);
    const uint32_t subMeshCount = static_cast<uint32_t>(meshes.size());

    const auto& bounds = model->GetBoundingBox();
    const float boundsMin[3] = {
        bounds.Center.x - bounds.Extents.x,
        bounds.Center.y - bounds.Extents.y,
        bounds.Center.z - bounds.Extents.z
    };
    const float boundsMax[3] = {
        bounds.Center.x + bounds.Extents.x,
        bounds.Center.y + bounds.Extents.y,
        bounds.Center.z + bounds.Extents.z
    };

    struct SubMeshHeaderData
    {
        uint32_t VertexCount = 0;
        uint32_t IndexCount = 0;
        int32_t BaseVertex = 0;
        uint32_t StartIndex = 0;
        uint64_t DefaultMaterialHandle = 0;
    };

    std::vector<SubMeshHeaderData> subMeshHeaders(subMeshCount);
    std::vector<uint8_t> vertexBlob;
    std::vector<uint8_t> indexBlob;

    for (uint32_t i = 0; i < subMeshCount; ++i)
    {
        const auto& mesh = meshes[i];
        if (!mesh) return false;

        const uint32_t vtxCount = mesh->GetVertexCount();
        const uint32_t idxCount = mesh->GetIndexCount();
        const uint32_t srcBaseVertex = mesh->GetBaseVertex();
        const uint32_t srcBaseIndex = mesh->GetBaseIndex();

        if (static_cast<size_t>(srcBaseVertex) + vtxCount > vertices.size() ||
            static_cast<size_t>(srcBaseIndex) + idxCount > indices.size())
        {
            return false;
        }

        subMeshHeaders[i].VertexCount = vtxCount;
        subMeshHeaders[i].IndexCount = idxCount;
        subMeshHeaders[i].BaseVertex = static_cast<int32_t>(vertexBlob.size() / vertexStride);
        subMeshHeaders[i].StartIndex = static_cast<uint32_t>(indexBlob.size() / indexSizeBytes);

        uint64_t matHandle = 0;
        const uint32_t matIdx = mesh->GetMaterialIndex();
        if (matIdx < materials.size() && materials[matIdx])
        {
            matHandle = static_cast<uint64_t>(materials[matIdx]->GetHandle());
        }
        subMeshHeaders[i].DefaultMaterialHandle = matHandle;

        if (vtxCount > 0)
        {
            AppendBytes(
                vertexBlob,
                &vertices[srcBaseVertex],
                static_cast<size_t>(vtxCount) * vertexStride);
        }

        if (idxCount > 0)
        {
            AppendBytes(
                indexBlob,
                &indices[srcBaseIndex],
                static_cast<size_t>(idxCount) * indexSizeBytes);
        }
    }

    outPayload.clear();
    outOptions = {};
    outOptions.PreferCompression = true;

    AppendUint32(outPayload, kMdlPayloadMagic);
    AppendUint32(outPayload, kMdlPayloadVersion);
    AppendUint32(outPayload, vertexStride);
    AppendUint32(outPayload, indexSizeBytes);
    AppendUint32(outPayload, subMeshCount);
    AppendBytes(outPayload, boundsMin, sizeof(boundsMin));
    AppendBytes(outPayload, boundsMax, sizeof(boundsMax));

    for (const auto& sm : subMeshHeaders)
    {
        AppendUint32(outPayload, sm.VertexCount);
        AppendUint32(outPayload, sm.IndexCount);
        AppendBytes(outPayload, &sm.BaseVertex, sizeof(int32_t));
        AppendUint32(outPayload, sm.StartIndex);
        AppendUint64(outPayload, sm.DefaultMaterialHandle);
    }

    AppendUint64(outPayload, static_cast<uint64_t>(vertexBlob.size()));
    AppendBytes(outPayload, vertexBlob.data(), vertexBlob.size());

    AppendUint64(outPayload, static_cast<uint64_t>(indexBlob.size()));
    AppendBytes(outPayload, indexBlob.data(), indexBlob.size());

    return true;
}

}
