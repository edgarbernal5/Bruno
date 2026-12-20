#pragma once

namespace Bruno
{
	template<typename T, typename... Args>
	decltype(auto) Entity::AddComponent(Args&&... args)
	{
		BR_ASSERT(static_cast<bool>(*this), "Invalid entity!");
		BR_ASSERT(!HasComponent<T>(), "Entity already has component!");
		return m_scene->GetRegistry().emplace<T>(m_entityHandle, std::forward<Args>(args)...);
	}
	
	template<typename T, typename... Args>
	decltype(auto) Entity::AddOrReplaceComponent(Args&&... args)
	{
		BR_ASSERT(static_cast<bool>(*this), "Invalid entity!");
		return m_scene->GetRegistry().emplace_or_replace<T>(m_entityHandle, std::forward<Args>(args)...);
	}

	template<typename T>
	T& Entity::GetComponent()
	{
		BR_ASSERT(HasComponent<T>(), "Entity doesn't have component!");
		return m_scene->GetRegistry().get<T>(m_entityHandle);
	}

	template<typename T>
	const T& Entity::GetComponent() const
	{
		BR_ASSERT(HasComponent<T>(), "Entity doesn't have component!");
		return m_scene->GetRegistry().get<T>(m_entityHandle);
	}

	template <typename T>
	T* Entity::TryGetComponent() noexcept
	{
		if (!static_cast<bool>(*this))
		{
			return nullptr;
		}
		return m_scene->GetRegistry().try_get<T>(m_entityHandle);
	}

	template <typename T>
	const T* Entity::TryGetComponent() const noexcept
	{
		if (!static_cast<bool>(*this))
		{
			return nullptr;
		}
		return m_scene->GetRegistry().try_get<T>(m_entityHandle);
	}

	template<typename... T>
	bool Entity::HasComponent()
	{
		if (!static_cast<bool>(*this))
		{
			return false;
		}
		return m_scene->GetRegistry().all_of<T...>(m_entityHandle);
	}

	template<typename... T>
	bool Entity::HasComponent() const
	{
		if (!static_cast<bool>(*this))
		{
			return false;
		}
		return m_scene->GetRegistry().all_of<T...>(m_entityHandle);
	}
	
	template<typename T, typename... Func>
	void Entity::Patch(Func &&...func) const
	{
		BR_ASSERT(HasComponent<T>(), "Entity doesn't have component to patch!");
		m_scene->GetRegistry().patch<T>(m_entityHandle, std::forward<Func>(func)...);
	}
	
	template<typename T>
	size_t Entity::RemoveComponent() const
	{
		BR_ASSERT(static_cast<bool>(*this), "Invalid entity!");
		return m_scene->GetRegistry().remove<T>(m_entityHandle);
	}
}