#pragma once

#include "Bruno/Math/Math.h"

namespace Bruno
{
    struct SubmeshPayloadData
    {
        uint32_t BaseVertex = 0;
        uint32_t BaseIndex = 0;
        uint32_t IndexCount = 0;
        uint32_t VertexCount = 0;
        AssetHandle MaterialHandle = 0; // Handle al Asset Material en el AssetManager
    };

    struct ModelNodePayloadData
    {
        std::string Name;
        int32_t ParentIndex = -1;
        Math::Matrix LocalTransform = Math::Matrix::Identity;
        std::vector<uint32_t> MeshIndices;
    };

    struct ModelPayloadData
    {
        std::string Name;
        uint32_t VertexStride = 0;
        uint32_t VertexCount = 0;
        bool Use16BitIndices = false;

        std::vector<uint8_t> VertexBytes;
        std::vector<uint8_t> IndexBytes;
        std::vector<SubmeshPayloadData> Submeshes;
        std::vector<ModelNodePayloadData> Nodes;
    };
}
