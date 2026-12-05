#include "brpch.h"
#include "AssetManager.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(AbstractAssetManager)

	bool AbstractAssetManager::IsMemoryAsset(const AssetHandle& handle)
	{
		return (m_memoryAssets.find(handle) != m_memoryAssets.end());
	}
}