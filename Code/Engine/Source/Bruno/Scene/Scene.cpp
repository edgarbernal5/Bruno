#include "brpch.h"
#include "Scene.h"

#include "Components.h"

#include "Bruno/Renderer/Model.h"
#include "Bruno/Renderer/Materials/Material.h"
#include <Bruno/Core/GameTimer.h>

#include "Bruno/Scene/Entity.h"
#include "Systems/HierarchySystem.h"
#include "Systems/TransformSystem.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(Scene);
	
	Scene::Scene(std::wstring name)
	{
		m_handle = {};
		m_sceneEntity = m_registry.create();
		
		m_entityIdMap.reserve(256);

		// Sincronización automática: si cualquier sistema destruye una entidad en m_registry,
		// m_entityIdMap elimina su UUID sin dejar handles colgantes.
		m_registry.on_destroy<IdComponent>().connect<&Scene::OnIdComponentDestroyed>(this);
	}

	Scene::~Scene()
	{
		m_registry.on_destroy<IdComponent>().disconnect<&Scene::OnIdComponentDestroyed>(this);
		m_registry.clear();
		m_entityIdMap.clear();
	}

	Entity Scene::CreateEntity(const std::wstring& name)
	{
		return CreateEntityWithUUID(UUID{}, Entity{}, name);
	}

	Entity Scene::CreateEntity(Entity parent, const std::wstring& name)
	{
		return CreateEntityWithUUID(UUID{}, parent, name);
		/*entt::entity rawHandle = m_registry.create();
		auto entity = Entity{ rawHandle, this };
		
		auto& idComponent = entity.AddComponent<IdComponent>();
		idComponent.Id = {};

		entity.AddComponent<TransformComponent>();
		entity.AddComponent<NameComponent>().Name = name;

		if (parent)
		{
			HierarchySystem::SetParent(m_registry, rawHandle, parent.GetEntityHandle());
		}

		m_entityIdMap[idComponent.Id] = rawHandle;

		//SortEntities();
		return entity;*/
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, const std::wstring& name)
	{
		return CreateEntityWithUUID(uuid, Entity{}, name);
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, Entity parent, const std::wstring& name)
	{
		BR_ASSERT(m_entityIdMap.find(uuid) == m_entityIdMap.end(), "Duplicate entity UUID in Scene!");

		const entt::entity rawHandle = m_registry.create();
		Entity entity{ rawHandle, this };

		auto& idComponent = entity.AddComponent<IdComponent>();
		idComponent.Id = uuid;

		entity.AddComponent<TransformComponent>();
		entity.AddComponent<NameComponent>().Name = name;

		if (parent)
		{
			HierarchySystem::SetParent(m_registry, rawHandle, parent.GetEntityHandle());
		}

		m_entityIdMap.emplace(uuid, rawHandle);
		return entity;
	}

	void Scene::DestroyEntity(Entity entity, bool destroyChildren)
	{
		if (!entity || entity.GetScene() != this)
		{
			return;
		}

		const entt::entity handle = entity.GetEntityHandle();

		// 1. Recolectar hijos antes de mutar enlaces intrusivos
		std::vector<entt::entity> children;
		if (const auto* hierarchy = m_registry.try_get<HierarchyComponent>(handle))
		{
			entt::entity currentChild = hierarchy->FirstChild;
			while (currentChild != entt::null && m_registry.valid(currentChild))
			{
				const auto* childHierarchy = m_registry.try_get<HierarchyComponent>(currentChild);
				const entt::entity nextSibling = childHierarchy ? childHierarchy->NextSibling : entt::null;
				children.push_back(currentChild);
				currentChild = nextSibling;
			}
		}

		// 2. Desvincular del padre actual en O(1)
		HierarchySystem::SetParent(m_registry, handle, entt::null);

		// 3. Destruir o re-emparentar a la raíz los hijos
		for (entt::entity childHandle : children)
		{
			if (destroyChildren)
			{
				DestroyEntity(Entity{ childHandle, this }, true);
			}
			else
			{
				HierarchySystem::SetParent(m_registry, childHandle, entt::null);
			}
		}

		// 4. Destruir entidad (on_destroy<IdComponent> limpia m_entityIdMap automáticamente)
		m_registry.destroy(handle);
	}

	Entity Scene::InstantiateModel(std::shared_ptr<Model> model)
	{
		if (!model)
		{
			return Entity{};
		}
		
		Entity rootEntity = CreateEntity(L"Model_" + model->GetName());
		
		std::unordered_map<std::wstring, Entity> nodeEntityMap;
		CreateModelEntityHierarchy(rootEntity, model, model->GetRootNode(), nodeEntityMap);

		auto& lights = model->GetLights();
		if (lights.empty())
		{
			Entity lightParent = rootEntity;
			Entity lightEntity = CreateEntity(lightParent, L"Light_0");
        
			auto& transform = lightEntity.GetComponent<TransformComponent>();
			transform.Position = Math::Vector3 { 0.0f, 0.0f, 0.0f };
			transform.Rotation = Math::Quaternion::Identity;
			
			auto& comp = lightEntity.AddComponent<DirectionalLightComponent>();
			comp.Color = Math::Vector3 { 1.0f, 1.0f, 1.0f };
			comp.Intensity = 1.0f;
			comp.LocalDirection = Math::Vector3(0.0f, -1.0f, 0.0f);
			comp.LocalDirection.Normalize();
			
			//Test
			/*Entity lightPointEntity = CreateEntity(lightParent, L"Light_1");
			auto& compPointLight = lightPointEntity.AddComponent<PointLightComponent>();
			compPointLight.Color = Math::Vector3 { 1.0f, 1.0f, 1.0f };
			compPointLight.Intensity = 1.0f;
			compPointLight.Radius = 4.0f;*/
			
			//Test
			Entity lightSpotEntity = CreateEntity(lightParent, L"Light_2");
			auto& compSpotLight = lightSpotEntity.AddComponent<SpotLightComponent>();
			compSpotLight.Color = Math::Vector3 { 1.0f, 1.0f, 1.0f };
			compSpotLight.Intensity = 1.0f;
			
			return rootEntity;
		}
		
		for (const auto& light : lights)
		{
			// Si la luz viene amarrada a un nodo (FBX/GLTF), la colgamos de ese nodo.
			// Si no, la colgamos de la raíz del modelo.
			Entity lightParent = rootEntity;
			if (const auto it = nodeEntityMap.find(light.NodeName); it != nodeEntityMap.end())
			{
				lightParent = it->second;
			}

			Entity lightEntity = CreateEntity(lightParent, L"Light_" + light.NodeName);
        
			auto& transform = lightEntity.GetComponent<TransformComponent>();
			transform.Position = light.LocalPosition;
			transform.Rotation = light.LocalRotation;
			transform.IsDirty = true;
			
			switch (light.LightType)
			{
			case ModelLightType::DirectionalLight:
			{
				auto& comp = lightEntity.AddComponent<DirectionalLightComponent>();
				comp.Color = light.Color;
				comp.Intensity = light.Intensity;
				comp.LocalDirection = light.Direction;
				break;
			}
			case ModelLightType::PointLight:
				{
					auto& comp = lightEntity.AddComponent<PointLightComponent>();
					comp.Color = light.Color;
					comp.Intensity = light.Intensity;
					comp.Radius = light.Radius;
					break;
				}
			case ModelLightType::SpotLight:
				{
					auto& comp = lightEntity.AddComponent<SpotLightComponent>();
					comp.Color = light.Color;
					comp.Intensity = light.Intensity;
					comp.Range = light.Radius;
					comp.InnerCutoffAngle = light.InnerAngle;
					comp.OuterCutoffAngle = light.OuterAngle;
					break;
				}
			default:
				break;
			}
		}
		
		UpdateTransforms();
		return rootEntity;
	}

	Entity Scene::GetEntityWithUUID(UUID id) const
	{
		const auto it = m_entityIdMap.find(id);
		BR_ASSERT(it != m_entityIdMap.end(), "Invalid entity Id");
		return Entity{ it->second, const_cast<Scene*>(this) };
	}

	Entity Scene::TryGetEntityWithUUID(UUID id) const noexcept
	{
		if (const auto it = m_entityIdMap.find(id); it != m_entityIdMap.end())
		{
			return Entity{ it->second, const_cast<Scene*>(this) };
		}
		return Entity{};
	}

	void Scene::OnUpdate(const GameTimer& timer, Camera& camera)
	{
		//UpdateTransforms();
	}

	void Scene::UpdateTransforms()
	{
		TransformSystem::Update(this);
	}

	Math::Matrix Scene::GetLocalSpaceMatrix(Entity entity)
	{
		return entity.GetComponent<TransformComponent>().LocalTransform;
	}

	Math::Matrix Scene::GetWorldSpaceMatrix(Entity entity)
	{
		return entity.GetComponent<TransformComponent>().WorldTransform;
	}

	void Scene::OnIdComponentDestroyed(entt::registry& registry, entt::entity entity)
	{
		const auto& idComp = registry.get<IdComponent>(entity);
		m_entityIdMap.erase(idComp.Id);
	}

	void Scene::CreateModelEntityHierarchy(Entity parent, std::shared_ptr<Model> model, const ModelNode& node, std::unordered_map<std::wstring, Entity>& nodeEntityMap)
	{
		const auto& nodes = model->GetNodes();

		if (node.IsRoot() && node.Meshes.size() == 0)
		{
			for (uint32_t child : node.Children)
			{
				CreateModelEntityHierarchy(parent, model, nodes[child], nodeEntityMap);
			}

			return;
		}
		
		Entity nodeEntity = CreateEntity(parent, node.Name);
		nodeEntity.GetComponent<TransformComponent>().ApplyTransform(node.LocalTransform);

		nodeEntityMap[node.Name] = nodeEntity;
		
		auto& meshes = model->GetMeshes();
		auto& materials = model->GetMaterials();

		for (size_t i = 0; i < node.Meshes.size(); i++)
		{
			uint32_t submeshIndex = node.Meshes[i]; 
        
			// Si hay más de una malla, creamos sub-entidades. Si es solo una, reusamos el nodo actual.
			Entity targetEntity = (node.Meshes.size() == 1) ? nodeEntity : CreateEntity(nodeEntity, node.Name + L"_Submesh" + std::to_wstring(i));
        
			auto& modelComponent = targetEntity.AddComponent<ModelComponent>(model->GetHandle(), submeshIndex);
			auto& boundingBoxComponent = targetEntity.AddComponent<BoundingBoxComponent>();

			auto& mesh = meshes[submeshIndex];
			auto bbox = mesh->GetBoundingBox();
			boundingBoxComponent.Center = bbox.Center;
			boundingBoxComponent.Extents = bbox.Extents;
        
			for (size_t j = 0; j < materials.size(); ++j)
			{
				modelComponent.Materials->SetMaterial(static_cast<uint32_t>(j), materials[j]->GetHandle());
			}
		}
		
		for (uint32_t child : node.Children)
		{
			CreateModelEntityHierarchy(nodeEntity, model, nodes[child], nodeEntityMap);
		}
	}
}
