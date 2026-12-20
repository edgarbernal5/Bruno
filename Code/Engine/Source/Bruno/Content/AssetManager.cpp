#include "brpch.h"
#include "AssetManager.h"

#include "Bruno/Scene/Scene.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(AbstractAssetManager)

	bool AbstractAssetManager::IsMemoryAsset(const AssetHandle& handle)
	{
		return (m_memoryAssets.find(handle) != m_memoryAssets.end());
	}
	
	std::shared_ptr<Scene> AbstractAssetManager::InstantiateSceneFromPayload(AssetHandle sceneHandle, std::span<const uint8_t> payload, std::vector<AssetHandle>* outPipelineShaderHandles)
	{
		if (payload.empty())
		{
			return nullptr;
		}

		auto scene = std::make_shared<Scene>();
		scene->SetHandle(sceneHandle);

		if (!DeserializeSceneFromPayload(payload, *scene, *this, outPipelineShaderHandles))
		{
			return nullptr;
		}

		scene->UpdateTransforms();
		return scene;
	}
}
