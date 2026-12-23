#include "brpch.h"
#include "ModelSerialization.h"

#include "Bruno/Renderer/Model.h"
#include <limits>
#include <type_traits>

#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Renderer/Materials/Material.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kModelKnownFlagsMask =
            static_cast<uint32_t>(ModelPayloadFlags::Use16BitIndices);

        // Tamaños mínimos exactos en disco para validación fail-fast antes de reservar memoria
        constexpr uint64_t kMinSubmeshWireBytes = 56u; // 6*4 + 8 + 24
        constexpr uint64_t kMinNodeWireBytes    = 76u; // 4 + 4 + 64 + 4

        bool ValidateAABB(const float minPt[3], const float maxPt[3]) noexcept
        {
            for (int i = 0; i < 3; ++i)
            {
                if (!std::isfinite(minPt[i]) || !std::isfinite(maxPt[i]) || minPt[i] > maxPt[i])
                {
                    return false;
                }
            }
            return true;
        }

        bool WriteMatrix(BinaryWriter& writer, const Math::Matrix& matrix)
        {
            static_assert(sizeof(Math::Matrix) == sizeof(float) * 16u,
                "Math::Matrix debe medir exactamente 16 floats contiguos.");
            static_assert(std::is_trivially_copyable_v<Math::Matrix>,
                "Math::Matrix debe ser trivially copyable.");

            float elements[16]{};
            std::memcpy(elements, &matrix, sizeof(elements));
            for (float v : elements)
            {
                if (!std::isfinite(v))
                {
                    return false;
                }
            }
            return writer.WriteBytes(elements, sizeof(elements));
        }

        bool ReadMatrix(BinaryReader& reader, Math::Matrix& outMatrix) noexcept
        {
            static_assert(sizeof(Math::Matrix) == sizeof(float) * 16u,
                "Math::Matrix debe medir exactamente 16 floats contiguos.");
            static_assert(std::is_trivially_copyable_v<Math::Matrix>,
                "Math::Matrix debe ser trivially copyable.");

            std::span<const uint8_t> raw;
            if (!reader.ReadSpan(sizeof(float) * 16u, raw))
            {
                return false;
            }

            float elements[16]{};
            std::memcpy(elements, raw.data(), sizeof(elements));
            for (float v : elements)
            {
                if (!std::isfinite(v))
                {
                    return false;
                }
            }

            std::memcpy(&outMatrix, elements, sizeof(elements));
            return true;
        }

        template <typename NodeT>
        bool ValidateNodeHierarchy(std::span<const NodeT> nodes)
        {
            const size_t nodeCount = nodes.size();
            for (size_t i = 0; i < nodeCount; ++i)
            {
                const int32_t parent = nodes[i].ParentIndex;
                if (parent < -1 ||
                    (parent >= 0 && (static_cast<size_t>(parent) >= nodeCount ||
                                     static_cast<size_t>(parent) == i)))
                {
                    return false;
                }
            }

            // Detección iterativa de ciclos O(N): 0 = no visitado, 1 = en ruta, 2 = verificado
            std::vector<uint8_t> state(nodeCount, 0u);
            for (size_t i = 0; i < nodeCount; ++i)
            {
                if (state[i] == 2u)
                {
                    continue;
                }

                size_t cur = i;
                while (cur < nodeCount)
                {
                    if (state[cur] == 2u)
                    {
                        break;
                    }
                    if (state[cur] == 1u)
                    {
                        return false;
                    }
                    state[cur] = 1u;

                    const int32_t parent = nodes[cur].ParentIndex;
                    if (parent < 0)
                    {
                        break;
                    }
                    cur = static_cast<size_t>(parent);
                }

                cur = i;
                while (cur < nodeCount && state[cur] == 1u)
                {
                    state[cur] = 2u;
                    const int32_t parent = nodes[cur].ParentIndex;
                    if (parent < 0)
                    {
                        break;
                    }
                    cur = static_cast<size_t>(parent);
                }
            }

            return true;
        }

        bool ValidateBufferDimensions(
            uint32_t vertexStride,
            uint32_t vertexCount,
            uint32_t indexCount,
            uint32_t indexElementSizeBytes,
            uint64_t& outExpectedVertexBytes,
            uint64_t& outExpectedIndexBytes) noexcept
        {
            if (vertexStride == 0u || vertexCount == 0u)
            {
                return false;
            }
            if (indexElementSizeBytes != sizeof(uint16_t) &&
                indexElementSizeBytes != sizeof(uint32_t))
            {
                return false;
            }
            if (static_cast<uint64_t>(vertexCount) > (std::numeric_limits<uint64_t>::max)() / vertexStride ||
                static_cast<uint64_t>(indexCount) > (std::numeric_limits<uint64_t>::max)() / indexElementSizeBytes)
            {
                return false;
            }

            outExpectedVertexBytes = static_cast<uint64_t>(vertexCount) * vertexStride;
            outExpectedIndexBytes  = static_cast<uint64_t>(indexCount) * indexElementSizeBytes;

            if (outExpectedVertexBytes > (std::numeric_limits<size_t>::max)() ||
                outExpectedIndexBytes > (std::numeric_limits<size_t>::max)())
            {
                return false;
            }
            return true;
        }

        bool WideToUtf8(std::wstring_view wstr, std::string& outUtf8)
        {
            outUtf8.clear();
            if (wstr.empty())
            {
                return true;
            }

#if defined(_WIN32)
            if (wstr.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return false;
            }

            const int srcLen = static_cast<int>(wstr.size());
            const int requiredBytes = WideCharToMultiByte(
                CP_UTF8, WC_ERR_INVALID_CHARS, wstr.data(), srcLen, nullptr, 0, nullptr, nullptr);
            if (requiredBytes <= 0)
            {
                return false;
            }

            outUtf8.resize(static_cast<size_t>(requiredBytes));
            const int written = WideCharToMultiByte(
                CP_UTF8, WC_ERR_INVALID_CHARS, wstr.data(), srcLen,
                outUtf8.data(), requiredBytes, nullptr, nullptr);
            if (written != requiredBytes)
            {
                outUtf8.clear();
                return false;
            }
            return true;
#else
            outUtf8.reserve(wstr.size());
            for (wchar_t wc : wstr)
            {
                const uint32_t cp = static_cast<uint32_t>(wc);
                if (cp <= 0x7Fu)
                {
                    outUtf8.push_back(static_cast<char>(cp));
                }
                else if (cp <= 0x7FFu)
                {
                    outUtf8.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                    outUtf8.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else if (cp <= 0xFFFFu)
                {
                    if (cp >= 0xD800u && cp <= 0xDFFFu) return false;
                    outUtf8.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                    outUtf8.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    outUtf8.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else if (cp <= 0x10FFFFu)
                {
                    outUtf8.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                    outUtf8.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                    outUtf8.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    outUtf8.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else
                {
                    return false;
                }
            }
            return true;
#endif
        }
    }

    bool SerializeModelPayloadView(
        const ModelPayloadView& view,
        std::vector<uint8_t>& outPayload)
    {
        outPayload.clear();

        if (view.Name.size() > kMaxModelNameLength ||
            view.Submeshes.empty() ||
            view.Submeshes.size() > kMaxModelSubmeshes ||
            view.Nodes.size() > kMaxModelNodes)
        {
            return false;
        }

        uint64_t expectedVertexBytes = 0u;
        uint64_t expectedIndexBytes  = 0u;
        if (!ValidateBufferDimensions(
                view.VertexStride,
                view.VertexCount,
                view.IndexCount,
                view.IndexElementSizeBytes,
                expectedVertexBytes,
                expectedIndexBytes))
        {
            return false;
        }

        if (view.VertexBytes.size() != static_cast<size_t>(expectedVertexBytes) || !view.VertexBytes.data())
        {
            return false;
        }
        if (expectedIndexBytes > 0u &&
            (view.IndexBytes.size() != static_cast<size_t>(expectedIndexBytes) || !view.IndexBytes.data()))
        {
            return false;
        }
        if (expectedIndexBytes == 0u && !view.IndexBytes.empty())
        {
            return false;
        }

        if (!ValidateAABB(view.BoundsMin, view.BoundsMax))
        {
            return false;
        }

        for (const auto& sm : view.Submeshes)
        {
            if (static_cast<uint64_t>(sm.BaseVertex) + sm.VertexCount > view.VertexCount ||
                static_cast<uint64_t>(sm.BaseIndex) + sm.IndexCount > view.IndexCount ||
                !ValidateAABB(sm.BoundsMin, sm.BoundsMax))
            {
                return false;
            }
        }

        size_t totalNodeMeshRefs = 0u;
        size_t estimatedNodeBytes = 0u;
        const size_t submeshCount = view.Submeshes.size();
        for (const auto& node : view.Nodes)
        {
            if (node.Name.size() > kMaxModelNameLength ||
                node.MeshIndices.size() > kMaxModelTotalNodeMeshRefs - totalNodeMeshRefs)
            {
                return false;
            }
            for (uint32_t meshIdx : node.MeshIndices)
            {
                if (meshIdx >= submeshCount)
                {
                    return false;
                }
            }
            totalNodeMeshRefs += node.MeshIndices.size();
            estimatedNodeBytes += static_cast<size_t>(kMinNodeWireBytes) + node.Name.size() +
                                  node.MeshIndices.size() * sizeof(uint32_t);
        }

        if (!ValidateNodeHierarchy(view.Nodes))
        {
            return false;
        }

        const uint32_t flags = view.Use16BitIndices()
            ? static_cast<uint32_t>(ModelPayloadFlags::Use16BitIndices)
            : 0u;

        // Reserva única para evitar realocaciones durante la serialización
        const size_t estimatedTotal =
            68u + view.Name.size() +
            submeshCount * static_cast<size_t>(kMinSubmeshWireBytes) +
            estimatedNodeBytes +
            (sizeof(uint64_t) * 2u) +
            (kModelPayloadBufferAlignment * 2u) +
            view.VertexBytes.size() +
            view.IndexBytes.size();

        BinaryWriter writer(outPayload);
        writer.Reserve(estimatedTotal);

        writer.WriteHeader(kModelPayloadMagic, kModelPayloadVersion);
        writer.Write<uint32_t>(flags);
        writer.Write<uint32_t>(0u); // Reserved

        writer.Write<uint32_t>(view.VertexStride);
        writer.Write<uint32_t>(view.VertexCount);
        writer.Write<uint32_t>(view.IndexCount);
        writer.Write<uint32_t>(view.IndexElementSizeBytes);
        writer.Write<uint32_t>(static_cast<uint32_t>(submeshCount));
        writer.Write<uint32_t>(static_cast<uint32_t>(view.Nodes.size()));

        writer.WriteBytes(view.BoundsMin, sizeof(view.BoundsMin));
        writer.WriteBytes(view.BoundsMax, sizeof(view.BoundsMax));

        if (!writer.WriteString(view.Name))
        {
            outPayload.clear();
            return false;
        }

        for (const auto& sm : view.Submeshes)
        {
            writer.Write<uint32_t>(sm.BaseVertex);
            writer.Write<uint32_t>(sm.BaseIndex);
            writer.Write<uint32_t>(sm.VertexCount);
            writer.Write<uint32_t>(sm.IndexCount);
            writer.Write<uint32_t>(sm.MaterialIndex);
            writer.Write<uint32_t>(0u); // Reserved
            writer.Write<uint64_t>(static_cast<uint64_t>(sm.MaterialHandle));
            writer.WriteBytes(sm.BoundsMin, sizeof(sm.BoundsMin));
            writer.WriteBytes(sm.BoundsMax, sizeof(sm.BoundsMax));
        }

        for (const auto& node : view.Nodes)
        {
            if (!writer.WriteString(node.Name))
            {
                outPayload.clear();
                return false;
            }
            writer.Write<int32_t>(node.ParentIndex);
            if (!WriteMatrix(writer, node.LocalTransform))
            {
                outPayload.clear();
                return false;
            }
            writer.Write<uint32_t>(static_cast<uint32_t>(node.MeshIndices.size()));
            for (uint32_t meshIdx : node.MeshIndices)
            {
                writer.Write<uint32_t>(meshIdx);
            }
        }

        // Bloque de vértices alineado a 16 bytes desde el inicio del payload
        writer.Write<uint64_t>(expectedVertexBytes);
        if (!writer.Align(kModelPayloadBufferAlignment) || !writer.WriteSpan(view.VertexBytes))
        {
            outPayload.clear();
            return false;
        }

        // Bloque de índices alineado a 16 bytes desde el inicio del payload
        writer.Write<uint64_t>(expectedIndexBytes);
        if (!writer.Align(kModelPayloadBufferAlignment) || !writer.WriteSpan(view.IndexBytes))
        {
            outPayload.clear();
            return false;
        }

        return true;
    }

    bool SerializeModelPayloadData(
        const ModelPayloadData& data,
        std::vector<uint8_t>& outPayload)
    {
        std::vector<ModelNodePayloadView> nodeViews;
        nodeViews.reserve(data.Nodes.size());
        for (const auto& node : data.Nodes)
        {
            ModelNodePayloadView nv{};
            nv.Name           = node.Name;
            nv.ParentIndex    = node.ParentIndex;
            nv.LocalTransform = node.LocalTransform;
            nv.MeshIndices    = node.MeshIndices;
            nodeViews.push_back(nv);
        }

        ModelPayloadView view{};
        view.Name                  = data.Name;
        view.VertexStride          = data.VertexStride;
        view.VertexCount           = data.VertexCount;
        view.IndexCount            = data.IndexCount;
        view.IndexElementSizeBytes = data.IndexElementSizeBytes;
        std::memcpy(view.BoundsMin, data.BoundsMin, sizeof(view.BoundsMin));
        std::memcpy(view.BoundsMax, data.BoundsMax, sizeof(view.BoundsMax));
        view.Submeshes             = data.Submeshes;
        view.Nodes                 = nodeViews;
        view.VertexBytes           = data.VertexBytes;
        view.IndexBytes            = data.IndexBytes;

        return SerializeModelPayloadView(view, outPayload);
    }

    bool SerializeModelToPayload(
        const Model& model,
        std::vector<uint8_t>& outPayload)
    {
        outPayload.clear();

        const auto& meshes    = model.GetMeshes();
        const auto& materials = model.GetMaterials();
        const auto& nodes     = model.GetNodes();
        const auto& vertices  = model.GetVertices();
        const auto& indices   = model.GetIndices();

        // Si el Model liberó su copia CPU tras subir a VRAM, se debe cocinar desde ModelImporter::TryImport
        if (meshes.empty() || vertices.empty())
        {
            return false;
        }

        std::vector<SubmeshPayloadDesc> submeshes;
        submeshes.reserve(meshes.size());

        for (const auto& mesh : meshes)
        {
            if (!mesh)
            {
                return false;
            }

            SubmeshPayloadDesc desc{};
            desc.BaseVertex    = mesh->GetBaseVertex();
            desc.BaseIndex     = mesh->GetBaseIndex();
            desc.VertexCount   = mesh->GetVertexCount();
            desc.IndexCount    = mesh->GetIndexCount();
            desc.MaterialIndex = mesh->GetMaterialIndex();

            if (desc.MaterialIndex < materials.size() && materials[desc.MaterialIndex])
            {
                desc.MaterialHandle = materials[desc.MaterialIndex]->GetHandle();
            }

            const auto& bbox = mesh->GetBoundingBox();
            desc.BoundsMin[0] = bbox.Center.x - bbox.Extents.x;
            desc.BoundsMin[1] = bbox.Center.y - bbox.Extents.y;
            desc.BoundsMin[2] = bbox.Center.z - bbox.Extents.z;
            desc.BoundsMax[0] = bbox.Center.x + bbox.Extents.x;
            desc.BoundsMax[1] = bbox.Center.y + bbox.Extents.y;
            desc.BoundsMax[2] = bbox.Center.z + bbox.Extents.z;

            submeshes.push_back(desc);
        }

        // Derivar ParentIndex desde la lista Children de ModelNode
        std::vector<int32_t> parentIndices(nodes.size(), -1);
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            for (uint32_t childIdx : nodes[i].Children)
            {
                if (childIdx >= nodes.size() || childIdx == i || parentIndices[childIdx] != -1)
                {
                    return false;
                }
                parentIndices[childIdx] = static_cast<int32_t>(i);
            }
        }

        std::vector<std::string> nodeNames(nodes.size());
        std::vector<ModelNodePayloadView> nodeViews;
        nodeViews.reserve(nodes.size());

        for (size_t i = 0; i < nodes.size(); ++i)
        {
            if (!WideToUtf8(nodes[i].Name, nodeNames[i]))
            {
                return false;
            }

            ModelNodePayloadView nv{};
            nv.Name           = nodeNames[i];
            nv.ParentIndex    = parentIndices[i];
            nv.LocalTransform = nodes[i].LocalTransform;
            nv.MeshIndices    = nodes[i].Meshes;
            nodeViews.push_back(nv);
        }

        const auto& modelBounds = model.GetBoundingBox();
        ModelPayloadView view{};
        view.VertexStride          = static_cast<uint32_t>(sizeof(ModelVertex));
        view.VertexCount           = static_cast<uint32_t>(vertices.size());
        view.IndexCount            = static_cast<uint32_t>(indices.size());
        // Usa el tamaño por elemento (2 o 4), nunca Model::GetIndexSizeBytes() (tamaño total del IB)
        view.IndexElementSizeBytes = model.GetIndexElementSizeBytes();
        view.BoundsMin[0] = modelBounds.Center.x - modelBounds.Extents.x;
        view.BoundsMin[1] = modelBounds.Center.y - modelBounds.Extents.y;
        view.BoundsMin[2] = modelBounds.Center.z - modelBounds.Extents.z;
        view.BoundsMax[0] = modelBounds.Center.x + modelBounds.Extents.x;
        view.BoundsMax[1] = modelBounds.Center.y + modelBounds.Extents.y;
        view.BoundsMax[2] = modelBounds.Center.z + modelBounds.Extents.z;
        view.Submeshes    = submeshes;
        view.Nodes        = nodeViews;
        view.VertexBytes  = std::span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(vertices.data()),
            vertices.size() * sizeof(ModelVertex));
        view.IndexBytes   = std::span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(indices.data()),
            indices.size() * sizeof(uint32_t));

        return SerializeModelPayloadView(view, outPayload);
    }

    bool ParseModelPayloadView(
        std::span<const uint8_t> payload,
        ParsedModelPayload& outParsed)
    {
        if (payload.empty())
        {
            return false;
        }

        BinaryReader reader(payload);
        if (!reader.ValidateHeader(kModelPayloadMagic, kModelPayloadVersion))
        {
            return false;
        }

        uint32_t rawFlags = 0u;
        uint32_t reserved = 0u;
        if (!reader.Read(rawFlags) || !reader.Read(reserved))
        {
            return false;
        }
        if (reserved != 0u || (rawFlags & ~kModelKnownFlagsMask) != 0u)
        {
            return false;
        }

        ParsedModelPayload parsed{};
        parsed.Flags = static_cast<ModelPayloadFlags>(rawFlags);

        uint32_t submeshCount = 0u;
        uint32_t nodeCount    = 0u;

        if (!reader.Read(parsed.VertexStride) ||
            !reader.Read(parsed.VertexCount) ||
            !reader.Read(parsed.IndexCount) ||
            !reader.Read(parsed.IndexElementSizeBytes) ||
            !reader.Read(submeshCount) ||
            !reader.Read(nodeCount))
        {
            return false;
        }

        std::span<const uint8_t> minSpan;
        std::span<const uint8_t> maxSpan;
        if (!reader.ReadSpan(sizeof(parsed.BoundsMin), minSpan) ||
            !reader.ReadSpan(sizeof(parsed.BoundsMax), maxSpan))
        {
            return false;
        }
        std::memcpy(parsed.BoundsMin, minSpan.data(), sizeof(parsed.BoundsMin));
        std::memcpy(parsed.BoundsMax, maxSpan.data(), sizeof(parsed.BoundsMax));

        if (!ValidateAABB(parsed.BoundsMin, parsed.BoundsMax))
        {
            return false;
        }

        uint64_t expectedVertexBytes = 0u;
        uint64_t expectedIndexBytes  = 0u;
        if (!ValidateBufferDimensions(
                parsed.VertexStride,
                parsed.VertexCount,
                parsed.IndexCount,
                parsed.IndexElementSizeBytes,
                expectedVertexBytes,
                expectedIndexBytes))
        {
            return false;
        }

        const bool flag16Bit = HasFlag(parsed.Flags, ModelPayloadFlags::Use16BitIndices);
        if (flag16Bit != parsed.Use16BitIndices())
        {
            return false;
        }

        if (submeshCount == 0u || submeshCount > kMaxModelSubmeshes || nodeCount > kMaxModelNodes)
        {
            return false;
        }

        // Defensa fail-fast: descarta cabeceras corruptas antes de hacer resize()
        const uint64_t remaining = static_cast<uint64_t>(reader.GetRemaining());
        const uint64_t minTablesBytes =
            static_cast<uint64_t>(submeshCount) * kMinSubmeshWireBytes +
            static_cast<uint64_t>(nodeCount) * kMinNodeWireBytes;

        if (expectedVertexBytes > remaining ||
            expectedIndexBytes > remaining - expectedVertexBytes ||
            minTablesBytes > remaining - expectedVertexBytes - expectedIndexBytes)
        {
            return false;
        }

        if (!reader.ReadStringView(parsed.Name, kMaxModelNameLength))
        {
            return false;
        }

        parsed.Submeshes.resize(submeshCount);
        for (uint32_t i = 0; i < submeshCount; ++i)
        {
            auto& sm = parsed.Submeshes[i];
            uint32_t smReserved = 0u;
            uint64_t rawMatHandle = 0u;
            std::span<const uint8_t> smMin;
            std::span<const uint8_t> smMax;

            if (!reader.Read(sm.BaseVertex) ||
                !reader.Read(sm.BaseIndex) ||
                !reader.Read(sm.VertexCount) ||
                !reader.Read(sm.IndexCount) ||
                !reader.Read(sm.MaterialIndex) ||
                !reader.Read(smReserved) ||
                !reader.Read(rawMatHandle) ||
                !reader.ReadSpan(sizeof(sm.BoundsMin), smMin) ||
                !reader.ReadSpan(sizeof(sm.BoundsMax), smMax))
            {
                return false;
            }

            if (smReserved != 0u)
            {
                return false;
            }

            std::memcpy(sm.BoundsMin, smMin.data(), sizeof(sm.BoundsMin));
            std::memcpy(sm.BoundsMax, smMax.data(), sizeof(sm.BoundsMax));
            sm.MaterialHandle = static_cast<AssetHandle>(rawMatHandle);

            if (static_cast<uint64_t>(sm.BaseVertex) + sm.VertexCount > parsed.VertexCount ||
                static_cast<uint64_t>(sm.BaseIndex) + sm.IndexCount > parsed.IndexCount ||
                !ValidateAABB(sm.BoundsMin, sm.BoundsMax))
            {
                return false;
            }
        }

        parsed.Nodes.resize(nodeCount);
        size_t totalNodeMeshRefs = 0u;
        for (uint32_t i = 0; i < nodeCount; ++i)
        {
            auto& node = parsed.Nodes[i];
            uint32_t meshRefCount = 0u;

            if (!reader.ReadString(node.Name, kMaxModelNameLength) ||
                !reader.Read(node.ParentIndex) ||
                !ReadMatrix(reader, node.LocalTransform) ||
                !reader.Read(meshRefCount))
            {
                return false;
            }

            if (meshRefCount > kMaxModelTotalNodeMeshRefs - totalNodeMeshRefs ||
                static_cast<uint64_t>(meshRefCount) * sizeof(uint32_t) > reader.GetRemaining())
            {
                return false;
            }

            node.MeshIndices.resize(meshRefCount);
            for (uint32_t m = 0; m < meshRefCount; ++m)
            {
                if (!reader.Read(node.MeshIndices[m]) || node.MeshIndices[m] >= submeshCount)
                {
                    return false;
                }
            }
            totalNodeMeshRefs += meshRefCount;
        }

        if (!ValidateNodeHierarchy<ModelNodePayloadData>(parsed.Nodes))
        {
            return false;
        }

        uint64_t vertexBytesSize = 0u;
        if (!reader.Read(vertexBytesSize) || vertexBytesSize != expectedVertexBytes ||
            !reader.Align(kModelPayloadBufferAlignment) ||
            !reader.ReadSpan(static_cast<size_t>(vertexBytesSize), parsed.VertexBytes))
        {
            return false;
        }

        uint64_t indexBytesSize = 0u;
        if (!reader.Read(indexBytesSize) || indexBytesSize != expectedIndexBytes ||
            !reader.Align(kModelPayloadBufferAlignment) ||
            !reader.ReadSpan(static_cast<size_t>(indexBytesSize), parsed.IndexBytes))
        {
            return false;
        }

        if (!reader.IsAtEnd())
        {
            return false;
        }

        // Commit-on-success: no deja 'outParsed' corrupto si falla a mitad de camino
        outParsed = std::move(parsed);
        return true;
    }

    bool ParseModelPayload(
        std::span<const uint8_t> payload,
        ModelPayloadData& outData)
    {
        ParsedModelPayload parsed{};
        if (!ParseModelPayloadView(payload, parsed))
        {
            return false;
        }

        ModelPayloadData result{};
        result.Name.assign(parsed.Name);
        result.Flags                 = parsed.Flags;
        result.VertexStride          = parsed.VertexStride;
        result.VertexCount           = parsed.VertexCount;
        result.IndexCount            = parsed.IndexCount;
        result.IndexElementSizeBytes = parsed.IndexElementSizeBytes;
        std::memcpy(result.BoundsMin, parsed.BoundsMin, sizeof(result.BoundsMin));
        std::memcpy(result.BoundsMax, parsed.BoundsMax, sizeof(result.BoundsMax));
        result.Submeshes             = std::move(parsed.Submeshes);
        result.Nodes                 = std::move(parsed.Nodes);
        result.VertexBytes.assign(parsed.VertexBytes.begin(), parsed.VertexBytes.end());
        result.IndexBytes.assign(parsed.IndexBytes.begin(), parsed.IndexBytes.end());

        outData = std::move(result);
        return true;
    }
}