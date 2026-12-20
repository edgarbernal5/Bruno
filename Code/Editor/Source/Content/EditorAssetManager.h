#pragma once

#include <string>
#include "Bruno/Content/AssetMetadata.h"
#include "Bruno/Content/AssetManager.h"
#include "Bruno/Content/AssetExtensions.h"
#include "ImporterManager.h"

#include <future>
#include <shared_mutex>

#include "Bruno/Content/AssetRegistry.h"
#include "Bruno/Content/Serialization/AssetPayloadSerializerRegistry.h"

namespace Bruno
{
	class Scene;
	/*
	 vamos por aca: https://gemini.google.com/app/8d07379424f7636c
	 
	Vamos a revisar lo que hemos hecho hasta ahora, actúa como un experto AAA en arquitectura e implementación de AssetManagers para Editor y Runtime. Necesitamos que todo sea eficiente en tiempo, manejo de recursos, código limpio y extensible, fácil de entender
	 */
	struct AssetSerializeOptions;

	class EditorAssetManager : public AbstractAssetManager
	{
		BR_RTTI_DECLARATION(EditorAssetManager, AbstractAssetManager);

	public:
		EditorAssetManager(const std::wstring& projectPath);

		void AddMemoryOnlyAssetRaw(std::shared_ptr<Asset> asset) override;
		std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
		
		std::wstring GetAbsolutePath(const std::wstring& path) const;

		AssetMetadata& GetMetadata(const AssetHandle& handle);
		const AssetMetadata& GetMetadata(const std::wstring& filename);
		AssetHandle ImportAsset(const std::wstring& filename);

		bool BakePak(const std::wstring& outputPakPath);
		
		std::shared_ptr<Scene> LoadSceneFromDisk(const std::wstring& scenePathInAssets, std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
		bool SaveSceneToDisk(Scene& scene, std::span<const AssetHandle> pipelineShaderHandles, const std::wstring& targetPathInAssets);
		
		void GarbageCollect(size_t maxToFree) override;
		
		void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
		void UnloadAsset(const AssetHandle& assetHandle) override;
		
	private:
		void GetAssetsDirectory(const std::wstring& directoryPath);
		void ProcessDirectory(const std::wstring& directoryPath);
		AssetType GetAssetTypeByExtension(const std::string& fileExtension);
		bool SerializeAssetToPayload(const Asset& asset, std::vector<uint8_t>& outPayload, AssetSerializeOptions& outOptions) const;
		
		std::shared_mutex m_assetMutex;
		std::wstring m_projectPath;
		
		AssetRegistry m_registry;
		ImporterManager m_importerManager;
		AssetPayloadSerializerRegistry m_payloadSerializers;

		static AssetMetadata g_nullMetadata;
	};
}

