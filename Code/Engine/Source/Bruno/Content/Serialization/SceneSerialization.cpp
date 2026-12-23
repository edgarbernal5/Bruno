#include "brpch.h"
#include "SceneSerialization.h"

#include "Bruno/Scene/Scene.h"
#include "Bruno/Scene/Entity.h"
#include "Bruno/Scene/Components.h"
#include "Bruno/Scene/Systems/HierarchySystem.h"
#include "Bruno/Renderer/Model.h"
#include "Bruno/Renderer/Materials/Material.h"
#include "Bruno/Platform/DirectX/Shader.h"
#include <unordered_map>

#include "Bruno/Content/AssetManager.h"
#include "Bruno/Core/BinaryStream.h"

namespace Bruno
{
    bool SerializeSceneInMemory(
        const Scene& scene,
        std::span<const AssetHandle> pipelineShaderHandles,
        std::vector<uint8_t>& outPayload,
        SceneAssetDependencies& outDependencies)
    {
        outPayload.clear();
        outDependencies = {};

        BinaryWriter writer(outPayload);
        writer.WriteHeader(kScenePayloadMagic, kScenePayloadVersion);
        writer.WriteWString(scene.GetName());

        // 1. Shaders globales / de pipeline asociados a la escena
        writer.Write<uint32_t>(static_cast<uint32_t>(pipelineShaderHandles.size()));
        for (AssetHandle shdHandle : pipelineShaderHandles)
        {
            writer.Write<uint64_t>(static_cast<uint64_t>(shdHandle));
            if (shdHandle != 0)
            {
                outDependencies.Shaders.insert(shdHandle);
            }
        }

        // 2. Recolectar entidades persistentes (con IdComponent)
        const auto& registry = scene.GetRegistry();
        auto idView = registry.view<IdComponent>();

        std::vector<entt::entity> entitiesToSave;
        entitiesToSave.reserve(idView.size());
        for (entt::entity e : idView)
        {
            entitiesToSave.push_back(e);
        }

        writer.Write<uint32_t>(static_cast<uint32_t>(entitiesToSave.size()));

        for (entt::entity e : entitiesToSave)
        {
            const uint64_t entityUUID = static_cast<uint64_t>(idView.get<IdComponent>(e).Id);

            // Traducción on-the-fly de Parent (entt::entity) -> ParentUUID
            uint64_t parentUUID = 0;
            if (const auto* hier = registry.try_get<HierarchyComponent>(e))
            {
                if (hier->Parent != entt::null && registry.valid(hier->Parent))
                {
                    if (const auto* parentId = registry.try_get<IdComponent>(hier->Parent))
                    {
                        parentUUID = static_cast<uint64_t>(parentId->Id);
                    }
                }
            }

            std::wstring tagName = L"Entity";
            if (const auto* tag = registry.try_get<TagComponent>(e))
            {
                tagName = tag->Tag;
            }

            // Construir máscara de componentes presentes
            SceneComponentMask mask = SceneComponentMask::None;
            if (registry.all_of<TransformComponent>(e))        mask = mask | SceneComponentMask::Transform;
            if (registry.all_of<ModelComponent>(e))            mask = mask | SceneComponentMask::Model;
            if (registry.all_of<BoundingBoxComponent>(e))      mask = mask | SceneComponentMask::BoundingBox;
            if (registry.all_of<DirectionalLightComponent>(e)) mask = mask | SceneComponentMask::DirectionalLight;
            if (registry.all_of<PointLightComponent>(e))       mask = mask | SceneComponentMask::PointLight;
            if (registry.all_of<SpotLightComponent>(e))        mask = mask | SceneComponentMask::SpotLight;

            writer.Write<uint64_t>(entityUUID);
            writer.Write<uint64_t>(parentUUID);
            writer.WriteWString(tagName);
            writer.Write<uint32_t>(static_cast<uint32_t>(mask));

            if (HasFlag(mask, SceneComponentMask::Transform))
            {
                const auto& tr = registry.get<TransformComponent>(e);
                writer.Write(tr.Position);
                writer.Write(tr.Rotation);
                writer.Write(tr.Scale);
            }

            if (HasFlag(mask, SceneComponentMask::Model))
            {
                const auto& mc = registry.get<ModelComponent>(e);
                writer.Write<uint64_t>(static_cast<uint64_t>(mc.ModelHandle));
                writer.Write<uint32_t>(mc.MeshIndex);

                if (mc.ModelHandle != 0)
                {
                    outDependencies.Models.insert(mc.ModelHandle);
                }

                const auto& matMap = mc.Materials ? mc.Materials->GetMaterials() : std::map<uint32_t, AssetHandle>{};
                writer.Write<uint32_t>(static_cast<uint32_t>(matMap.size()));
                for (const auto& [slotIdx, matHandle] : matMap)
                {
                    writer.Write<uint32_t>(slotIdx);
                    writer.Write<uint64_t>(static_cast<uint64_t>(matHandle));
                    if (matHandle != 0)
                    {
                        outDependencies.Materials.insert(matHandle);
                    }
                }
            }

            if (HasFlag(mask, SceneComponentMask::BoundingBox))
            {
                const auto& bb = registry.get<BoundingBoxComponent>(e);
                writer.Write(bb.Center);
                writer.Write(bb.Extents);
            }

            if (HasFlag(mask, SceneComponentMask::DirectionalLight))
            {
                const auto& dl = registry.get<DirectionalLightComponent>(e);
                writer.Write(dl.Color);
                writer.Write(dl.Intensity);
            }

            if (HasFlag(mask, SceneComponentMask::PointLight))
            {
                const auto& pl = registry.get<PointLightComponent>(e);
                writer.Write(pl.Color);
                writer.Write(pl.Intensity);
                writer.Write(pl.Radius);
            }

            if (HasFlag(mask, SceneComponentMask::SpotLight))
            {
                const auto& sl = registry.get<SpotLightComponent>(e);
                writer.Write(sl.Color);
                writer.Write(sl.Intensity);
                writer.Write(sl.Range);
                writer.Write(sl.InnerCutoffAngle);
                writer.Write(sl.OuterCutoffAngle);
            }
        }

        return true;
    }

    bool DeserializeSceneFromPayload(
        std::span<const uint8_t> payload,
        Scene& outScene,
        AbstractAssetManager& assetManager,
        std::vector<AssetHandle>* outLoadedShaderHandles)
    {
        BinaryReader reader(payload);
        if (!reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
        {
            return false;
        }

        std::wstring sceneName;
        if (!reader.ReadWString(sceneName)) return false;
        outScene.SetName(sceneName);

        // 1. Pre-cargar Shaders de la escena
        uint32_t shaderCount = 0;
        if (!reader.Read(shaderCount)) return false;
        if (outLoadedShaderHandles) outLoadedShaderHandles->reserve(shaderCount);

        for (uint32_t i = 0; i < shaderCount; ++i)
        {
            uint64_t rawShaderHandle = 0;
            if (!reader.Read(rawShaderHandle)) return false;

            const auto shdHandle = static_cast<AssetHandle>(rawShaderHandle);
            if (shdHandle != 0)
            {
                assetManager.GetAsset<Shader>(shdHandle);
                if (outLoadedShaderHandles) outLoadedShaderHandles->push_back(shdHandle);
            }
        }

        // 2. Pasada 1: Instanciar entidades, componentes y disparar carga de Models/Materials
        uint32_t entityCount = 0;
        if (!reader.Read(entityCount)) return false;

        struct PendingParentLink
        {
            Entity ChildEntity;
            uint64_t ParentUUID;
        };

        std::unordered_map<uint64_t, Entity> uuidToEntity;
        uuidToEntity.reserve(entityCount);

        std::vector<PendingParentLink> pendingHierarchy;
        pendingHierarchy.reserve(entityCount);

        for (uint32_t i = 0; i < entityCount; ++i)
        {
            uint64_t entityUUID = 0;
            uint64_t parentUUID = 0;
            std::wstring tagName;
            uint32_t rawMask = 0;

            if (!reader.Read(entityUUID) ||
                !reader.Read(parentUUID) ||
                !reader.ReadWString(tagName) ||
                !reader.Read(rawMask))
            {
                return false;
            }

            Entity entity = outScene.CreateEntityWithUUID(static_cast<UUID>(entityUUID), tagName);
            uuidToEntity[entityUUID] = entity;

            if (parentUUID != 0)
            {
                pendingHierarchy.push_back({ entity, parentUUID });
            }

            const auto mask = static_cast<SceneComponentMask>(rawMask);

            if (HasFlag(mask, SceneComponentMask::Transform))
            {
                auto& tr = entity.GetComponent<TransformComponent>();
                if (!reader.Read(tr.Position) || !reader.Read(tr.Rotation) || !reader.Read(tr.Scale))
                {
                    return false;
                }
            }

            if (HasFlag(mask, SceneComponentMask::Model))
            {
                uint64_t rawModelHandle = 0;
                uint32_t meshIndex = 0;
                uint32_t matSlotCount = 0;

                if (!reader.Read(rawModelHandle) ||
                    !reader.Read(meshIndex) ||
                    !reader.Read(matSlotCount))
                {
                    return false;
                }

                const auto modelHandle = static_cast<AssetHandle>(rawModelHandle);
                auto& mc = entity.AddComponent<ModelComponent>(modelHandle, meshIndex);
                mc.RuntimeMaterialIndex = 0xFFFFFFFF;

                if (modelHandle != 0)
                {
                    assetManager.GetAsset<Model>(modelHandle);
                }

                for (uint32_t s = 0; s < matSlotCount; ++s)
                {
                    uint32_t slotIdx = 0;
                    uint64_t rawMatHandle = 0;
                    if (!reader.Read(slotIdx) || !reader.Read(rawMatHandle))
                    {
                        return false;
                    }

                    const auto matHandle = static_cast<AssetHandle>(rawMatHandle);
                    mc.Materials->SetMaterial(slotIdx, matHandle);
                    if (matHandle != 0)
                    {
                        assetManager.GetAsset<Material>(matHandle);
                    }
                }
            }

            if (HasFlag(mask, SceneComponentMask::BoundingBox))
            {
                auto& bb = entity.AddComponent<BoundingBoxComponent>();
                if (!reader.Read(bb.Center) || !reader.Read(bb.Extents)) return false;
            }

            if (HasFlag(mask, SceneComponentMask::DirectionalLight))
            {
                auto& dl = entity.AddComponent<DirectionalLightComponent>();
                if (!reader.Read(dl.Color) || !reader.Read(dl.Intensity)) return false;
            }

            if (HasFlag(mask, SceneComponentMask::PointLight))
            {
                auto& pl = entity.AddComponent<PointLightComponent>();
                if (!reader.Read(pl.Color) || !reader.Read(pl.Intensity) || !reader.Read(pl.Radius)) return false;
            }

            if (HasFlag(mask, SceneComponentMask::SpotLight))
            {
                auto& sl = entity.AddComponent<SpotLightComponent>();
                if (!reader.Read(sl.Color) || !reader.Read(sl.Intensity) || !reader.Read(sl.Range) ||
                    !reader.Read(sl.InnerCutoffAngle) || !reader.Read(sl.OuterCutoffAngle))
                {
                    return false;
                }
            }
        }

        // 3. Pasada 2: Reconstruir jerarquía padre-hijo con entt::entity reales
        for (const auto& link : pendingHierarchy)
        {
            if (auto it = uuidToEntity.find(link.ParentUUID); it != uuidToEntity.end())
            {
                HierarchySystem::SetParent(outScene.GetRegistry(), link.ChildEntity.GetEntityHandle(), it->second.GetEntityHandle());
            }
        }

        return true;
    }
}
