#pragma once

#include "Asset.h"
#include "Bruno/Core/RTTI.h"
#include "Bruno/Core/Assert.h"
#include <functional>
#include <future>
#include <shared_mutex>
#include <span>

namespace Bruno
{
	class Scene;
	
	using ScenePayload = std::vector<uint8_t>;
	using ScenePayloadPtr = std::shared_ptr<const ScenePayload>;

	class AbstractAssetManager : public RTTI
	{
		BR_RTTI_DECLARATION(AbstractAssetManager, RTTI);

	public:
		~AbstractAssetManager() override = default;

		/*virtual void AddMemoryOnlyAssetRaw(std::shared_ptr<Asset> asset) = 0;
		
		template<typename TAsset>
		AssetHandle AddMemoryOnlyAsset(std::shared_ptr<TAsset> asset)
		{
			static_assert(std::is_base_of_v<Asset, TAsset>, "AddMemoryOnlyAsset only works for types derived from Asset");
			if (!asset)
			{
				return 0;
			}

			if (asset->GetHandle() == 0)
			{
				asset->SetHandle(AssetHandle{});
			}

			AddMemoryOnlyAssetRaw(std::static_pointer_cast<Asset>(asset));
			return asset->Handle;
		}

		template<typename TAsset, typename... TArgs>
		AssetHandle AddMemoryOnlyAsset(TArgs&&... args)
		{
			static_assert(std::is_base_of_v<Asset, TAsset>, "AddMemoryOnlyAsset only works for types derived from Asset");
			
			auto asset = std::make_shared<TAsset>(std::forward<TArgs>(args)...);
			return AddMemoryOnlyAsset<TAsset>(std::move(asset));
		}*/
		
		virtual std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) = 0;
		
		template<typename T>
		std::shared_ptr<T> GetAsset(const AssetHandle& assetHandle)
		{
			static_assert(std::is_base_of_v<Asset, T>, "GetAsset only works for types derived from Asset");
			
			if (assetHandle == 0)
			{
				return nullptr;
			}

			// Bifurcación en tiempo de compilación: Scene nunca pasa por m_loadedAssets
			if constexpr (std::is_same_v<T, Scene>)
			{
				return LoadScene(assetHandle, nullptr);
			}
			else
			{
				std::shared_ptr<Asset> raw = GetAssetRaw(assetHandle);
				if (!raw)
				{
					return nullptr;
				}

				// Protección en Debug contra handles de otro tipo antes del static_pointer_cast
				BR_ASSERT(std::dynamic_pointer_cast<T>(raw) != nullptr,
					"GetAsset<T>: el handle no coincide con el tipo solicitado.");
				return std::static_pointer_cast<T>(raw);
			}
		}
		
		// --- Ruta específica para Escenas (siempre devuelve una instancia nueva) ---
		std::shared_ptr<Scene> LoadScene(AssetHandle sceneHandle, std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
		
		// Gestión explícita de snapshots SCN1 inmutables (Editor Save/Load, PIE, Hot-Reload, Runtime cleanup)
		void CacheScenePayload(AssetHandle handle, ScenePayloadPtr payload);
		void UnloadScenePayload(AssetHandle handle);
		void ClearScenePayloadCache();
		[[nodiscard]] bool HasCachedScenePayload(AssetHandle handle) const;
		
		virtual void GarbageCollect(size_t maxToFree = 16) = 0;
		
		[[nodiscard]] bool IsMemoryAsset(const AssetHandle& handle);
		virtual void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) = 0;
		virtual void UnloadAsset(const AssetHandle& assetHandle) = 0;

	protected:
		// Único hook virtual puro específico de escenas
		virtual ScenePayloadPtr LoadScenePayloadFromStorage(AssetHandle handle) = 0;
		
		// Hooks opcionales de batching GPU y post-deserialización (Runtime los sobreescribe)
		virtual void BeginLoadBatch() {}
		virtual void EndLoadBatch() {}
		virtual void OnSceneInstantiated(Scene& scene);
		
		// Permite validar tipo sin acoplar la base a AssetRegistry o PakEntry
		virtual AssetType GetAssetType(AssetHandle handle) const
		{
			(void)handle;
			return AssetType::None;
		}
		
		// Única puerta de deserialización compartida por Editor y Runtime.
		// Debe llamarse SIEMPRE fuera de m_cacheMutex y m_assetMutex.
		std::shared_ptr<Scene> InstantiateSceneFromBytes(
			AssetHandle sceneHandle,
			std::span<const uint8_t> sceneBytes,
			std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
		
		ScenePayloadPtr GetOrLoadScenePayload(AssetHandle handle);
		
		// Requiere que el caller sostenga m_assetMutex (shared o unique)
		[[nodiscard]] bool IsMemoryAssetUnlocked(const AssetHandle& handle) const;
		
		// Orden de locks estricto:
		//   1) m_cacheMutex es lock hoja (nunca adquiere m_assetMutex ni hace I/O).
		//   2) m_assetMutex nunca se retiene durante I/O, TryImport, callbacks o deserialización.
		mutable std::shared_mutex m_assetMutex;
		mutable std::mutex m_cacheMutex;
		
		std::unordered_map<AssetHandle, std::shared_ptr<Asset>> m_loadedAssets;
		std::unordered_map<AssetHandle, std::shared_ptr<Asset>> m_memoryAssets;
		
		// EL MAPA TEMPORAL: Rastreará los assets que están en proceso de importación
		std::unordered_map<AssetHandle, std::shared_future<std::shared_ptr<Asset>>> m_pendingAssets;
		std::unordered_map<AssetHandle, ScenePayloadPtr> m_scenePayloadCache;
	};
}
