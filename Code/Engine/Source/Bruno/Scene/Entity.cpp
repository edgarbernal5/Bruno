#include "brpch.h"
#include "Scene.h"
#include "Systems/HierarchySystem.h"

namespace Bruno
{
	Entity::operator bool() const
	{
		return (m_entityHandle != entt::null) && (m_scene != nullptr) && m_scene->GetRegistry().valid(m_entityHandle);
	}

	UUID Entity::GetUUID() const
	{
		return GetComponent<IdComponent>().Id; 
	}

	Entity Entity::GetParent() const
	{
		auto* hierarchy = m_scene->TryGetWith<HierarchyComponent>(*this);
		if (hierarchy && hierarchy->Parent != entt::null)
		{
			return Entity{ hierarchy->Parent, m_scene };
		}
		return Entity{ entt::null, m_scene };
	}

	void Entity::SetParent(Entity parent)
	{
		if (!static_cast<bool>(*this))
		{
			return;
		}

		const entt::entity parentHandle = parent ? parent.GetEntityHandle() : entt::null;
		HierarchySystem::SetParent(m_scene->GetRegistry(), m_entityHandle, parentHandle);
	}

	const std::wstring& Entity::GetName() const
	{
		return GetComponent<NameComponent>().Name;
	}
}
