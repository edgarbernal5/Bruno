#pragma once

#include "Asset.h"
#include "Bruno/Core/RTTI.h"
#include <functional>
#include <future>
#include <shared_mutex>

namespace Bruno
{
	class AbstractAssetManager : public RTTI
	{
		BR_RTTI_DECLARATION(AbstractAssetManager, RTTI);

	public:
		~AbstractAssetManager() override = default;

		virtual void AddMemoryOnlyAsset(std::shared_ptr<Asset> asset) = 0;
		
		template<typename TAsset>
		AssetHandle AddMemoryOnlyAsset(std::shared_ptr<TAsset> asset)
		{
			static_assert(std::is_base_of_v<Asset, TAsset>, "AddMemoryOnlyAsset only works for types derived from Asset");
			asset->Handle = {};

			AddMemoryOnlyAsset(asset);
			return asset->Handle;
		}

		template<typename TAsset, typename... TArgs>
		AssetHandle AddMemoryOnlyAsset(TArgs&&... args)
		{
			static_assert(std::is_base_of_v<Asset, TAsset>, "AddMemoryOnlyAsset only works for types derived from Asset");
			
			auto asset = std::make_shared<TAsset>(std::forward<TArgs>(args)...);
			asset->Handle = {};

			AddMemoryOnlyAsset(asset);
			return asset->Handle;
		}
		
		virtual std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) = 0;
		
		template<typename T>
		std::shared_ptr<T> GetAsset(const AssetHandle& assetHandle)
		{
			static_assert(std::is_base_of_v<Asset, T>, "GetAsset only works for types derived from Asset");
			
			std::shared_ptr<Asset> raw = GetAssetRaw(assetHandle);
			if (!raw)
			{
				return nullptr;
			}
			if (!raw->Is(T::GetStaticType())) // ajusta al método exacto de tu macro BR_RTTI
			{
				return nullptr;
			}
			return std::static_pointer_cast<T>(raw);
		}
		
		virtual void GarbageCollect(size_t maxToFree = 16) = 0;
		
		bool IsMemoryAsset(const AssetHandle& handle);
		virtual void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) = 0;
		virtual void UnloadAsset(const AssetHandle& assetHandle) = 0;

	protected:
		// Mutex de lectura/escritura para Thread-Safety en el JobSystem
		std::shared_mutex m_assetMutex;
		
		std::unordered_map<AssetHandle, std::shared_ptr<Asset>> m_loadedAssets;
		std::unordered_map<AssetHandle, std::shared_ptr<Asset>> m_memoryAssets;
		
		// EL MAPA TEMPORAL: Rastreará los assets que están en proceso de importación
		std::unordered_map<AssetHandle, std::shared_future<std::shared_ptr<Asset>>> m_pendingAssets;
		
	};
}
