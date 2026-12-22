#pragma once

#include "Asset.h"
#include "Bruno/Core/RTTI.h"
#include <functional>
#include <future>
#include <shared_mutex>

namespace Bruno
{
	class Scene;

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
		virtual std::shared_ptr<Scene> LoadScene(AssetHandle sceneHandle, std::vector<AssetHandle>* outPipelineShaderHandles = nullptr) = 0;
		
		virtual void GarbageCollect(size_t maxToFree = 16) = 0;
		
		bool IsMemoryAsset(const AssetHandle& handle);
		virtual void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) = 0;
		virtual void UnloadAsset(const AssetHandle& assetHandle) = 0;

	protected:
		// Única puerta de deserialización compartida por Editor y Runtime.
		// Debe llamarse SIEMPRE fuera de cualquier mutex de caché (porque vuelve a invocar GetAsset).
		std::shared_ptr<Scene> InstantiateSceneFromPayload(
			AssetHandle sceneHandle,
			std::span<const uint8_t> payload,
			std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
		
		// Mutex de lectura/escritura para Thread-Safety en el JobSystem
		std::shared_mutex m_assetMutex;
		
		std::unordered_map<AssetHandle, std::shared_ptr<Asset>> m_loadedAssets;
		std::unordered_map<AssetHandle, std::shared_ptr<Asset>> m_memoryAssets;
		
		// EL MAPA TEMPORAL: Rastreará los assets que están en proceso de importación
		std::unordered_map<AssetHandle, std::shared_future<std::shared_ptr<Asset>>> m_pendingAssets;
	};
}
