#include "brpch.h"
#include "AssetManager.h"

#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Scene/Scene.h"
#include "Serialization/SceneSerialization.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(AbstractAssetManager)

	std::shared_ptr<Scene> AbstractAssetManager::LoadScene(AssetHandle sceneHandle,
		std::vector<AssetHandle>* outPipelineShaderHandles)
	{
		if (sceneHandle == 0)
		{
			return nullptr;
		}

		// Permite escenas registradas como AssetType::Scene y snapshots memory-only (None) ya cacheados
		const AssetType resolvedType = GetAssetType(sceneHandle);
		if (resolvedType != AssetType::None && resolvedType != AssetType::Scene)
		{
			BR_CORE_WARN(
				"AbstractAssetManager::LoadScene: El handle {} no es de tipo Scene (tipo {}).",
				static_cast<uint64_t>(sceneHandle),
				static_cast<uint32_t>(resolvedType));
			return nullptr;
		}

		ScenePayloadPtr payload = GetOrLoadScenePayload(sceneHandle);
		if (!payload || payload->empty())
		{
			return nullptr;
		}

		return InstantiateSceneFromBytes(sceneHandle, *payload, outPipelineShaderHandles);
	}

	void AbstractAssetManager::CacheScenePayload(AssetHandle handle, ScenePayloadPtr payload)
	{
		if (handle == 0 || !payload || payload->empty())
		{
			return;
		}

		// insert_or_assign: guardado/recarga explícita siempre reemplaza el snapshot anterior
		std::lock_guard<std::mutex> lock(m_cacheMutex);
		m_scenePayloadCache.insert_or_assign(handle, std::move(payload));
	}

	void AbstractAssetManager::UnloadScenePayload(AssetHandle handle)
	{
		if (handle == 0)
		{
			return;
		}

		std::lock_guard<std::mutex> lock(m_cacheMutex);
		m_scenePayloadCache.erase(handle);
	}

	void AbstractAssetManager::ClearScenePayloadCache()
	{
		std::lock_guard<std::mutex> lock(m_cacheMutex);
		m_scenePayloadCache.clear();
	}

	bool AbstractAssetManager::HasCachedScenePayload(AssetHandle handle) const
	{
		if (handle == 0)
		{
			return false;
		}

		std::lock_guard<std::mutex> lock(m_cacheMutex);
		return m_scenePayloadCache.find(handle) != m_scenePayloadCache.end();
	}

	bool AbstractAssetManager::IsMemoryAsset(const AssetHandle& handle)
	{
		std::shared_lock<std::shared_mutex> lock(m_assetMutex);
		return IsMemoryAssetUnlocked(handle);
	}

	void AbstractAssetManager::OnSceneInstantiated(Scene& scene)
	{
		scene.UpdateTransforms();
	}

	ScenePayloadPtr AbstractAssetManager::GetOrLoadScenePayload(AssetHandle handle)
	{
		if (handle == 0)
		{
			return nullptr;
		}

		// 1. Lectura rápida bajo lock (copia del shared_ptr inmutable)
		{
			std::lock_guard<std::mutex> lock(m_cacheMutex);
			if (auto it = m_scenePayloadCache.find(handle); it != m_scenePayloadCache.end())
			{
				return it->second;
			}
		}

		// 2. I/O fuera del mutex para evitar contención y deadlocks
		ScenePayloadPtr payload = LoadScenePayloadFromStorage(handle);
		if (!payload || payload->empty())
		{
			return nullptr;
		}

		// 3. try_emplace: no sobreescribe si otro hilo guardó o recargó un snapshot más reciente
		std::lock_guard<std::mutex> lock(m_cacheMutex);
		auto [it, inserted] = m_scenePayloadCache.try_emplace(handle, std::move(payload));
		return it->second;
	}

	bool AbstractAssetManager::IsMemoryAssetUnlocked(const AssetHandle& handle) const
	{
		return m_memoryAssets.find(handle) != m_memoryAssets.end();
	}

	std::shared_ptr<Scene> AbstractAssetManager::InstantiateSceneFromBytes(AssetHandle sceneHandle,
	                                                                       std::span<const uint8_t> sceneBytes, std::vector<AssetHandle>* outPipelineShaderHandles)
	{
		if (sceneBytes.empty())
		{
			return nullptr;
		}

		// Validación fail-fast antes de alocar Scene o abrir UploadContext
		BinaryReader reader(sceneBytes);
		if (!reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
		{
			BR_CORE_ERROR(
				"InstantiateSceneFromBytes: Cabecera SCN1 inválida o versión incompatible (handle {}).",
				static_cast<uint64_t>(sceneHandle));
			return nullptr;
		}

		auto scene = std::make_shared<Scene>();
		scene->SetHandle(sceneHandle);

		struct LoadBatchScope
		{
			AbstractAssetManager& Manager;
			explicit LoadBatchScope(AbstractAssetManager& mgr) : Manager(mgr) { Manager.BeginLoadBatch(); }
			~LoadBatchScope() { Manager.EndLoadBatch(); }

			LoadBatchScope(const LoadBatchScope&) = delete;
			LoadBatchScope& operator=(const LoadBatchScope&) = delete;
		};

		bool deserialized = false;
		{
			LoadBatchScope batch(*this);
			deserialized = DeserializeSceneFromPayload(
				sceneBytes,
				*scene,
				*this,
				outPipelineShaderHandles);
		}

		if (!deserialized)
		{
			return nullptr;
		}

		OnSceneInstantiated(*scene);
		return scene;
	}
}
