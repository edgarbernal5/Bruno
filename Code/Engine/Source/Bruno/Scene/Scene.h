#pragma once

#include "Entity.h"

#include <vector>
#include "Bruno/Renderer/Camera.h"

namespace Bruno
{
	class Camera;
	class GameTimer;
	class Model;
	struct ModelNode;

	struct SceneObjectBuffer
	{
		Math::Matrix World;
		Math::Matrix ViewProjection;
	};

	class Scene: public Asset
	{
		BR_RTTI_DECLARATION(Scene, Asset);
		
	public:
		explicit Scene(std::wstring name = L"Untitled");
		~Scene() override;
		
		Scene(const Scene&) = delete;
		Scene& operator=(const Scene&) = delete;
		Scene(Scene&&) = delete;
		Scene& operator=(Scene&&) = delete;
		
		[[nodiscard]] AssetType GetAssetType() const override { return AssetType::Scene; }
		
		[[nodiscard]] const std::wstring& GetName() const noexcept { return m_name; }
		void SetName(std::wstring name) { m_name = std::move(name); }
		
		// --- Ciclo de Vida de Entidades ---
		Entity CreateEntity(const std::wstring& name = L"Unnamed");
		Entity CreateEntity(Entity parent, const std::wstring& name);
		Entity CreateEntityWithUUID(UUID uuid, const std::wstring& name = L"Unnamed");
		Entity CreateEntityWithUUID(UUID uuid, Entity parent, const std::wstring& name);
		void DestroyEntity(Entity entity, bool destroyChildren = true);
		
		Entity InstantiateModel(std::shared_ptr<Model> model);

		// --- Búsqueda O(1) por UUID ---
		[[nodiscard]] Entity GetEntityWithUUID(UUID id) const;
		[[nodiscard]] Entity TryGetEntityWithUUID(UUID id) const noexcept;
		[[nodiscard]] size_t GetEntityCount() const noexcept { return m_entityIdMap.size(); }
		
		template<typename... Components>
		auto Clear() { return m_registry.clear<Components...>(); }
		
		template<typename... Components>
		auto GetAllEntitiesWith() { return m_registry.view<Components...>(); }
		
		template<typename... Components>
		auto TryGetWith(Entity entity) { return m_registry.try_get<Components...>(entity.GetEntityHandle()); }
		
		Math::Matrix GetLocalSpaceMatrix(Entity entity);
		Math::Matrix GetWorldSpaceMatrix(Entity entity);

		void OnUpdate(const GameTimer& timer, Camera& camera);
		void UpdateTransforms();
		
		template<typename Component>
		auto OnComponentUpdated() 
		{
			// EnTT permite crear un sink a partir de una señal (sigh)
			return entt::sink{ m_registry.on_update<Component>() };
		}
		
		template<typename Component>
		auto OnConstruct()
		{
			return entt::sink{ m_registry.on_construct<Component>() };
		}
		
		template<typename Component>
		auto OnDestroy()
		{
			return entt::sink{ m_registry.on_destroy<Component>() };
		}

		entt::registry& GetRegistry() { return m_registry; }
		const entt::registry& GetRegistry() const { return m_registry; }
		
		friend class SceneRenderer;
		friend class ObjectSelector;

	private:
		void OnIdComponentDestroyed(entt::registry& registry, entt::entity entity);
		
		void CreateModelEntityHierarchy(Entity parent, std::shared_ptr<Model> model, const ModelNode& node, std::unordered_map<std::wstring, Entity>& nodeEntityMap);

		std::wstring m_name;
		entt::registry m_registry;
		entt::entity m_sceneEntity{ entt::null };
		std::unordered_map<UUID, entt::entity> m_entityIdMap;
	};
}

#include "Entity.inl"