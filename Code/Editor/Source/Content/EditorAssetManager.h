#pragma once

#include <string>
#include "Bruno/Content/AssetMetadata.h"
#include "Bruno/Content/AssetManager.h"
#include "ImporterManager.h"

#include <future>
#include <shared_mutex>

#include "Bruno/Content/AssetRegistry.h"
#include "Bruno/Content/CookedCache.h"

#include "Bruno/Content/AssetHandle.h"
#include "Bruno/Core/EnginePaths.h"
#include "Bruno/Platform/DirectX/ShaderCompiler.h"

namespace Bruno
{
	class Scene;

	class EditorAssetManager : public AbstractAssetManager
	{
		BR_RTTI_DECLARATION(EditorAssetManager, AbstractAssetManager);

	public:
		explicit EditorAssetManager(const std::wstring& projectPath, bool allowEngineWrites = false);
		explicit EditorAssetManager(const EnginePaths& paths, bool allowEngineWrites = false);
		
		[[nodiscard]] std::wstring GetAbsolutePath(const std::wstring& path) const;
		
		// Consultas VFS / Engine Mount
		[[nodiscard]] const EnginePaths& GetPaths() const noexcept { return m_paths; }
		[[nodiscard]] const AssetVFS& GetVFS() const noexcept { return m_vfs; }
		[[nodiscard]] bool IsEngineAsset(AssetHandle handle) const;
		[[nodiscard]] bool IsAssetReadOnly(AssetHandle handle) const;
		[[nodiscard]] std::vector<AssetHandle> GetCoreEngineShaderHandles() const;
		
		std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;

		bool TryGetAnyMetadata(AssetHandle handle, AssetMetadata& outMeta) const;
		const AssetMetadata& GetMetadata(const AssetHandle& handle) const;
		const AssetMetadata& GetMetadata(const std::wstring& filename);
		AssetHandle ImportAsset(const std::wstring& filename);
		
		bool ExportSceneToPak(
			const Scene& activeScene,
			AssetHandle sceneHandle,
			std::span<const AssetHandle> pipelineShaderHandles,
			const std::filesystem::path& outputPakPath);
		
		void RegisterSubAssetInstance(const AssetHandle& parentHandle, std::string_view subAssetKey, const std::shared_ptr<Asset>& asset);
		
		void UpdateSourceHash(const AssetHandle& assetHandle, uint64_t sourceHash);
		
		std::shared_ptr<Scene> LoadSceneFromDisk(
			const std::wstring& scenePathInAssets,
			std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);

		bool SaveSceneToDisk(
			Scene& scene,
			std::span<const AssetHandle> pipelineShaderHandles,
			const std::wstring& targetPathInAssets = L"");

		// Fuerza relectura de .bcook / disco y reemplaza el snapshot cacheado en RAM
		bool ReloadScenePayload(AssetHandle handle);
		
		void GarbageCollect(size_t maxToFree) override;
		
		void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
		void UnloadAsset(const AssetHandle& assetHandle) override;
		
		[[nodiscard]] std::filesystem::path NormalizeToAssetsRelativePath(const std::filesystem::path& path) const;

		[[nodiscard]] CookedCache& GetCookedCache() noexcept { return m_cookedCache; }
		[[nodiscard]] const CookedCache& GetCookedCache() const noexcept { return m_cookedCache; }
		[[nodiscard]] AssetRegistry& GetRegistry() noexcept { return m_registry; }
		
		[[nodiscard]] ShaderIncludeContext GetShaderIncludeContext() const
		{
			return ShaderIncludeContext{
				m_vfs.GetEngineContentDir(),
				m_vfs.GetEngineOverrideDir(),
				{ m_paths.ProjectAssetsDir / L"Shaders" }
			};
		}
	protected:
		ScenePayloadPtr LoadScenePayloadFromStorage(const AssetHandle& handle) override;
		AssetType GetAssetType(const AssetHandle& handle) const override;
		
	private:
		void InitializeInternal();
		void ProcessEngineMount();
		void UpdateAnySourceInfo(
			AssetHandle handle,
			uint64_t fileSize,
			int64_t writeTicks,
			uint64_t sourceHash);
		
		uint64_t ResolveCurrentSourceHash(AssetMetadata& meta);
		bool EnsureCookedPayload(
			AssetHandle handle,
			AssetMetadata& meta,
			CookedEntryHeader& outHeader,
			std::vector<uint8_t>& outPayload);
		
		void GetAssetsDirectory(const std::wstring& directoryPath);
		void ProcessDirectory(const std::wstring& directoryPath);
		
		// ¡Orden importante! m_paths debe declararse ANTES de m_registry y m_cookedCache
		EnginePaths m_paths;
		AssetVFS m_vfs;
		bool m_allowEngineWrites = false;

		std::wstring m_projectPath; // Apunta a m_paths.ProjectAssetsDir por compatibilidad

		AssetRegistry m_registry;
		CookedCache m_cookedCache;
		ImporterManager m_importerManager;

		std::unordered_map<AssetHandle, AssetMetadata> m_engineAssets;
		std::unordered_map<std::wstring, AssetHandle> m_enginePathToHandle;
		
		static AssetMetadata g_nullMetadata;
	};
}

