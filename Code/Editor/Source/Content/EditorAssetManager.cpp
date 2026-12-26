#include "brepch.h"
#include "EditorAssetManager.h"

#include <filesystem>

#include "Bruno/Content/AssetHasher.h"
#include "Bruno/Content/CookedCache.h"
#include "Bruno/Content/Packaging/PakWriter.h"
#include "Bruno/Content/Serialization/MaterialSerialization.h"
#include "Bruno/Content/Serialization/ModelSerialization.h"
#include "Bruno/Content/Serialization/SceneSerialization.h"
#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Core/JobSystem.h"
#include "Bruno/Scene/Scene.h"
#include "Importers/SceneImporter.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(EditorAssetManager);
	
	namespace
	{
		bool ShouldSkipDirectory(const std::filesystem::path& dirPath)
		{
			const std::wstring name = dirPath.filename().wstring();
			return name == L".git" || name == L"Library" || name == L"CookedCache" || name == L"Intermediate";
		}

		bool ShouldSkipFile(const std::filesystem::path& filePath)
		{
			const std::wstring name = filePath.filename().wstring();
			std::wstring ext = filePath.extension().wstring();
			std::transform(ext.begin(), ext.end(), ext.begin(),
				[](wchar_t ch) { return (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch; });

			return name == L"AssetRegistry.breg" ||
				ext == L".tmp" ||
				ext == L".corrupt" ||
				ext == L".bcook" ||
				ext == L".pak";
		}

		std::filesystem::path StripTrailingSeparator(std::filesystem::path path)
		{
			path = path.lexically_normal();
			if (!path.has_filename() && path.has_parent_path())
			{
				path = path.parent_path();
			}
			return path;
		}

		bool EqualsPathSegment(std::wstring_view a, std::wstring_view b)
		{
			if (a.size() != b.size())
			{
				return false;
			}

			for (size_t i = 0; i < a.size(); ++i)
			{
				wchar_t ca = a[i];
				wchar_t cb = b[i];
#ifdef _WIN32
				if (ca >= L'A' && ca <= L'Z') ca = static_cast<wchar_t>(ca - L'A' + L'a');
				if (cb >= L'A' && cb <= L'Z') cb = static_cast<wchar_t>(cb - L'A' + L'a');
#endif
				if (ca != cb)
				{
					return false;
				}
			}
			return true;
		}

		bool IsPathEscapingRoot(const std::filesystem::path& relativePath)
		{
			if (relativePath.empty() || relativePath.is_absolute())
			{
				return true;
			}

			const auto first = *relativePath.begin();
			return first == L"." || first == L"..";
		}

		std::filesystem::path ResolveProjectRoot(const std::wstring& projectPath)
		{
			std::filesystem::path normalized = StripTrailingSeparator(projectPath);
			if (normalized.has_filename())
			{
				std::wstring folder = normalized.filename().wstring();
				std::transform(folder.begin(), folder.end(), folder.begin(),
					[](wchar_t ch) { return (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch; });
				if (folder == L"assets")
				{
					return normalized.parent_path();
				}
			}
			return normalized;
		}

		uint32_t GetCookVersionForType(AssetType type)
		{
			switch (type)
			{
			case AssetType::Texture2D: return AssetCookVersions::Texture2D;
			case AssetType::Shader:    return AssetCookVersions::Shader;
			case AssetType::Material:  return AssetCookVersions::Material;
			case AssetType::Model:     return AssetCookVersions::Model;
			case AssetType::Scene:     return AssetCookVersions::Scene;
			default:                   return 0;
			}
		}

		bool AtomicWriteBinaryFile(
			const std::filesystem::path& fullDiskPath,
			std::span<const uint8_t> bytes)
		{
			std::error_code ec;
			if (fullDiskPath.has_parent_path())
			{
				std::filesystem::create_directories(fullDiskPath.parent_path(), ec);
				if (ec)
				{
					return false;
				}
			}

			std::filesystem::path tempPath = fullDiskPath;
			tempPath += L".tmp";

			bool writeOk = false;
			{
				std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
				if (out.is_open())
				{
					if (!bytes.empty())
					{
						out.write(
							reinterpret_cast<const char*>(bytes.data()),
							static_cast<std::streamsize>(bytes.size()));
					}
					out.flush();
					out.close();
					writeOk = !out.fail();
				}
			}

			if (!writeOk)
			{
				std::filesystem::remove(tempPath, ec);
				return false;
			}

			std::filesystem::rename(tempPath, fullDiskPath, ec);
			if (ec)
			{
				std::filesystem::remove(tempPath, ec);
				return false;
			}

			return true;
		}

		bool ReadBinaryFile(const std::filesystem::path& fullDiskPath, std::vector<uint8_t>& outBytes)
		{
			outBytes.clear();

			std::ifstream file(fullDiskPath, std::ios::binary | std::ios::ate);
			if (!file.is_open())
			{
				return false;
			}

			const std::streampos endPos = file.tellg();
			if (endPos <= 0)
			{
				return false;
			}

			outBytes.resize(static_cast<size_t>(endPos));
			file.seekg(0, std::ios::beg);
			if (!file.read(reinterpret_cast<char*>(outBytes.data()), static_cast<std::streamsize>(outBytes.size())))
			{
				outBytes.clear();
				return false;
			}

			return true;
		}

		bool ExtractDependenciesFromCookedPayload(
			AssetType type,
			std::span<const uint8_t> payload,
			std::vector<AssetHandle>& outDependencies)
		{
			outDependencies.clear();

			if (type == AssetType::Model)
			{
				ParsedModelPayload parsedModel{};
				if (!ParseModelPayloadView(payload, parsedModel))
				{
					BR_CORE_ERROR("ExtractDependenciesFromCookedPayload: Payload MDL1 inválido.");
					return false;
				}

				outDependencies.reserve(parsedModel.Submeshes.size());
				for (const SubmeshPayloadDesc& sub : parsedModel.Submeshes)
				{
					if (sub.MaterialHandle != 0)
					{
						outDependencies.push_back(sub.MaterialHandle);
					}
				}
			}
			else if (type == AssetType::Material)
			{
				MaterialPayloadView matView{};
				if (!ParseMaterialPayloadView(payload, matView))
				{
					BR_CORE_ERROR("ExtractDependenciesFromCookedPayload: Payload MAT1 inválido.");
					return false;
				}

				if (matView.AlbedoMap != 0) outDependencies.push_back(matView.AlbedoMap);
				if (matView.NormalMap != 0) outDependencies.push_back(matView.NormalMap);
				if (matView.MetallicRoughnessMap != 0) outDependencies.push_back(matView.MetallicRoughnessMap);
			}

			return true;
		}
	}

	EditorAssetManager::EditorAssetManager(const std::wstring& projectPath) :
		m_projectPath(projectPath),
		m_registry(ResolveProjectRoot(projectPath) / L"AssetRegistry.breg"),
		m_cookedCache(ResolveProjectRoot(projectPath) / L"Library" / L"Cooked")
	{
		m_importerManager.Initialize();
		
		// 1. Cargar handles previos ANTES de escanear disco
		m_registry.LoadFromDisk();

		// 2. Reconciliar Assets/ conservando handles existentes
		m_registry.BeginReconcile();
		ProcessDirectory(projectPath);
		m_registry.EndReconcile();

		// 3. Persistir solo si aparecieron assets nuevos o cambios de metadata
		m_registry.SaveToDisk();

		// 4. Precarga temporal existente (excluye Scene y SubAsset)
		GetAssetsDirectory(projectPath); // TODO: HACK (migrar a carga bajo demanda)

		// 5. Si la importación registró nuevos SubAssets (materiales de modelos), persistirlos
		m_registry.SaveToDisk();
	}
	
	std::shared_ptr<Asset> EditorAssetManager::GetAssetRaw(const AssetHandle& assetHandle)
	{
		if (assetHandle == 0)
		{
			return nullptr;
		}

		// 1. Fast-path bajo shared_lock
		{
			std::shared_lock<std::shared_mutex> readLock(m_assetMutex);
			if (auto memIt = m_memoryAssets.find(assetHandle); memIt != m_memoryAssets.end())
			{
				return memIt->second;
			}
			if (auto loadedIt = m_loadedAssets.find(assetHandle); loadedIt != m_loadedAssets.end())
			{
				return loadedIt->second;
			}
		}

		// 2. Consulta a m_registry fuera de m_assetMutex para evitar inversión de locks
		AssetMetadata metadata{};
		if (!m_registry.TryGetMetadata(assetHandle, metadata) || metadata.IsMissing)
		{
			return nullptr;
		}

		// Intercepción polimórfica: incluso GetAsset<Asset>(sceneHandle) devuelve instancia fresca
		if (metadata.Type == AssetType::Scene)
		{
			return LoadScene(assetHandle, nullptr);
		}

		// Si un .bscene pide un Material sub-asset antes de cargar su Model padre
		if (metadata.EntryKind == AssetEntryKind::SubAsset)
		{
			if (metadata.ParentHandle == 0 || metadata.ParentHandle == assetHandle)
			{
				return nullptr;
			}

			if (!GetAssetRaw(metadata.ParentHandle))
			{
				return nullptr;
			}

			std::shared_lock<std::shared_mutex> readLock(m_assetMutex);
			auto loadedIt = m_loadedAssets.find(assetHandle);
			return (loadedIt != m_loadedAssets.end()) ? loadedIt->second : nullptr;
		}

		// 3. Importación fuera del lock
		std::shared_ptr<Asset> asset = nullptr;
		AssetImporterContext context(*this, m_cookedCache, metadata.Handle);
		if (!m_importerManager.TryImport(metadata, context, asset) || !asset)
		{
			return nullptr;
		}

		asset->SetHandle(assetHandle);

		// 4. Publicación atómica sin sobreescribir si otro hilo cargó primero
		std::shared_ptr<Asset> canonical;
		{
			std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
			auto [it, inserted] = m_loadedAssets.try_emplace(assetHandle, std::move(asset));
			canonical = it->second;
		}

		m_registry.SetLoadedState(assetHandle, true);
		return canonical;
	}

	std::wstring EditorAssetManager::GetAbsolutePath(const std::wstring& path) const
	{
		std::filesystem::path absolutePath = m_projectPath;
		absolutePath /= path;
		
		return absolutePath.wstring();
	}

	const AssetMetadata& EditorAssetManager::GetMetadata(const AssetHandle& handle) const
	{
		return m_registry.GetMetadata(handle);
	}

	const AssetMetadata& EditorAssetManager::GetMetadata(const std::wstring& filename)
	{
		return m_registry.GetMetadata(filename);
	}

	AssetHandle EditorAssetManager::ImportAsset(const std::wstring& filename)
	{
		const std::filesystem::path fullPath(filename);
		if (ShouldSkipFile(fullPath))
		{
			return UUID::None;
		}
		
		std::error_code ec;
		if (!std::filesystem::is_regular_file(fullPath, ec) || ec)
		{
			return UUID::None;
		}
		
		std::filesystem::path relativePath = std::filesystem::relative(filename, m_projectPath).lexically_normal();
		if (ec || relativePath.empty() || IsPathEscapingRoot(relativePath))
		{
			return UUID::None;
		}
		
		const AssetType assetType = m_importerManager.GetAssetTypeByExtension(relativePath.extension().wstring());
		if (assetType == AssetType::None)
		{
			return UUID::None;
		}

		const uint64_t fileSize = std::filesystem::file_size(fullPath);
		const auto writeTime = std::filesystem::last_write_time(fullPath);
		const int64_t writeTicks = static_cast<int64_t>(writeTime.time_since_epoch().count());
		
		// Fast-path: si la ruta ya existe en el registro, conserva su handle
		if (m_registry.FindHandleByPath(relativePath) != 0)
		{
			return m_registry.RegisterOrTouchDiskAsset(relativePath, assetType, fileSize, writeTicks);
		}

		// Opcional: detectar archivos movidos/renombrados antes de crear un handle nuevo
		const uint64_t fileHash = ComputeFileContentHash(fullPath);
		if (AssetHandle relinked = m_registry.TryRelinkMovedAsset(relativePath, assetType, fileSize, writeTicks, fileHash);
			relinked != 0)
		{
			return relinked;
		}

		const AssetHandle newHandle = m_registry.RegisterOrTouchDiskAsset(relativePath, assetType, fileSize, writeTicks);
		if (newHandle != 0)
		{
			m_registry.UpdateSourceInfo(newHandle, fileSize, writeTicks, fileHash);
		}
		return newHandle;
	}

	bool EditorAssetManager::ExportSceneToPak(const Scene& activeScene, AssetHandle sceneHandle, std::span<const AssetHandle> pipelineShaderHandles, const std::filesystem::path& outputPakPath)
	{
		const AssetHandle resolvedSceneHandle = (sceneHandle != 0) ? sceneHandle : activeScene.GetHandle();
		if (resolvedSceneHandle == 0)
		{
			BR_CORE_ERROR("ExportSceneToPak: La escena no tiene un AssetHandle válido para empaquetar.");
			return false;
		}

		// 1. Serializar la escena viva directamente desde memoria (incluye cambios sin guardar)
		std::vector<uint8_t> sceneBytes;
		SceneAssetDependencies sceneDeps{};
		if (!SerializeSceneInMemory(activeScene, pipelineShaderHandles, sceneBytes, sceneDeps) || sceneBytes.empty())
		{
			BR_CORE_ERROR("ExportSceneToPak: Falló la serialización SCN1 de la escena viva.");
			return false;
		}

		BinaryReader sceneReader(sceneBytes);
		if (!sceneReader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
		{
			BR_CORE_ERROR("ExportSceneToPak: El payload SCN1 generado no tiene cabecera válida.");
			return false;
		}

		// 2. Cierre transitivo de dependencias (Scene -> Models -> Submesh Materials -> Textures + Shaders)
		std::queue<AssetHandle> pending;
		std::unordered_set<AssetHandle> visited;
		visited.insert(resolvedSceneHandle); // Garantiza que se escriba siempre el snapshot vivo de activeScene

		auto enqueue = [&](AssetHandle depHandle)
		{
			if (depHandle != 0 && visited.insert(depHandle).second)
			{
				pending.push(depHandle);
			}
		};

		for (AssetHandle h : sceneDeps.Shaders)   enqueue(h);
		for (AssetHandle h : sceneDeps.Materials) enqueue(h);
		for (AssetHandle h : sceneDeps.Models)    enqueue(h);

		struct BakedAssetEntry
		{
			AssetHandle Handle = UUID::None;
			AssetType Type = AssetType::None;
		};

		std::vector<BakedAssetEntry> entriesToPack;
		std::vector<uint8_t> scratchPayload;
		std::vector<AssetHandle> childDeps;

		while (!pending.empty())
		{
			const AssetHandle currentHandle = pending.front();
			pending.pop();

			AssetMetadata meta{};
			if (!m_registry.TryGetMetadata(currentHandle, meta) || meta.IsMissing || meta.IsMemoryOnly)
			{
				BR_CORE_ERROR(
					"ExportSceneToPak: Dependencia {} faltante o marcada como memory-only en AssetRegistry.",
					static_cast<uint64_t>(currentHandle));
				return false;
			}

			CookedEntryHeader cookedHeader{};
			scratchPayload.clear();
			if (!EnsureCookedPayload(currentHandle, meta, cookedHeader, scratchPayload))
			{
				BR_CORE_ERROR("ExportSceneToPak: No se pudo obtener/cocinar payload para asset {} (tipo {}).", static_cast<uint64_t>(currentHandle), static_cast<uint32_t>(meta.Type));
				return false;
			}

			childDeps.clear();
			if (!ExtractDependenciesFromCookedPayload(meta.Type, scratchPayload, childDeps))
			{
				BR_CORE_ERROR("ExportSceneToPak: Error extrayendo dependencias de asset {}.", static_cast<uint64_t>(currentHandle));
				return false;
			}

			for (AssetHandle child : childDeps)
			{
				enqueue(child);
			}

			entriesToPack.push_back({ currentHandle, meta.Type });
		}

		// Orden determinístico para builds reproducibles y diffs consistentes
		std::sort(entriesToPack.begin(), entriesToPack.end(),
		          [](const BakedAssetEntry& a, const BakedAssetEntry& b)
		          {
			          return static_cast<uint64_t>(a.Handle) < static_cast<uint64_t>(b.Handle);
		          });

		// 3. Escribir .pak de forma streaming (pico de RAM = 1 payload a la vez)
		if (outputPakPath.has_parent_path())
		{
			std::error_code ec;
			std::filesystem::create_directories(outputPakPath.parent_path(), ec);
			if (ec)
			{
				return false;
			}
		}

		PakWriter writer(outputPakPath);
		if (!writer.Begin())
		{
			BR_CORE_ERROR("ExportSceneToPak: No se pudo abrir PakWriter para '{}'.", outputPakPath.string());
			return false;
		}

		// Entrada de la escena viva
		{
			PakBakeItem sceneItem{};
			sceneItem.Handle = static_cast<uint64_t>(resolvedSceneHandle);
			sceneItem.AssetTypeId = static_cast<uint32_t>(AssetType::Scene);
			sceneItem.PreferCompression = true;
			sceneItem.RawPayload = std::move(sceneBytes);

			if (!writer.AppendItem(sceneItem))
			{
				BR_CORE_ERROR("ExportSceneToPak: Falló escritura de escena {} en .pak.", static_cast<uint64_t>(resolvedSceneHandle));
				return false;
			}
		}

		// Resto de assets desde CookedCache
		PakBakeItem item{};
		for (const BakedAssetEntry& entry : entriesToPack)
		{
			CookedEntryHeader hdr{};
			item.Handle = static_cast<uint64_t>(entry.Handle);
			item.AssetTypeId = static_cast<uint32_t>(entry.Type);
			item.EntryFlags = 0;
			item.PreferCompression = (entry.Type != AssetType::Texture2D);
			item.RawPayload.clear();

			if (!m_cookedCache.LoadPayload(entry.Handle, hdr, item.RawPayload) || item.RawPayload.empty())
			{
				BR_CORE_ERROR("ExportSceneToPak: Falló lectura de .bcook para asset {}.", static_cast<uint64_t>(entry.Handle));
				return false;
			}

			if (!writer.AppendItem(item))
			{
				BR_CORE_ERROR("ExportSceneToPak: Falló escritura de asset {} en .pak.", static_cast<uint64_t>(entry.Handle));
				return false;
			}
		}

		if (!writer.Finalize())
		{
			BR_CORE_ERROR("ExportSceneToPak: Falló Finalize() del archivo .pak.");
			return false;
		}

		if (m_registry.IsDirty())
		{
			m_registry.SaveToDisk();
		}

		return true;
	}

	void EditorAssetManager::RegisterSubAssetInstance(const AssetHandle& parentHandle, std::string_view subAssetKey, const std::shared_ptr<Asset>& asset)
	{
		if (!asset || parentHandle == 0)
		{
			return;
		}

		const AssetHandle subHandle = m_registry.GetOrCreateSubAssetHandle(
			parentHandle,
			subAssetKey,
			asset->GetAssetType());

		if (subHandle == 0)
		{
			return;
		}

		asset->SetHandle(subHandle);

		{
			std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
			m_loadedAssets[subHandle] = asset;
		}

		m_registry.SetLoadedState(subHandle, true);
	}

	void EditorAssetManager::UpdateSourceHash(const AssetHandle& assetHandle, uint64_t sourceHash)
	{
		if (assetHandle == 0)
		{
			return;
		}

		AssetMetadata meta{};
		if (!m_registry.TryGetMetadata(assetHandle, meta))
		{
			return;
		}

		m_registry.UpdateSourceInfo(assetHandle, meta.FileSize, meta.LastWriteTimeTicks, sourceHash);
	}

	std::shared_ptr<Scene> EditorAssetManager::LoadSceneFromDisk(const std::wstring& scenePathInAssets, std::vector<AssetHandle>* outPipelineShaderHandles)
	{
		const std::filesystem::path relativePath = NormalizeToAssetsRelativePath(scenePathInAssets);
		if (relativePath.empty())
		{
			return nullptr;
		}

		const std::filesystem::path fullDiskPath = std::filesystem::path(m_projectPath) / relativePath;
		std::error_code ec;
		if (!std::filesystem::is_regular_file(fullDiskPath, ec) || ec)
		{
			return nullptr;
		}

		// 1. Leer bytes del archivo .bscene desde disco
		auto payloadPtr = std::make_shared<ScenePayload>();
		if (!ReadBinaryFile(fullDiskPath, *payloadPtr))
		{
			return nullptr;
		}

		// 2. Validación fail-fast antes de registrar handle o crear Scene
		BinaryReader reader(*payloadPtr);
		if (!reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
		{
			BR_CORE_ERROR("LoadSceneFromDisk: Cabecera SCN1 inválida o versión incompatible.");
			return nullptr;
		}

		AssetHandle sceneHandle = m_registry.FindHandleByPath(relativePath);

		// 3. Única puerta de deserialización (batching + OnSceneInstantiated)
		std::shared_ptr<Scene> loadedScene =
			InstantiateSceneFromBytes(sceneHandle, *payloadPtr, outPipelineShaderHandles);
		if (!loadedScene)
		{
			return nullptr;
		}

		// 4. Registrar si es una escena copiada manualmente a Assets/
		bool registryChanged = false;
		if (sceneHandle == 0)
		{
			sceneHandle = m_registry.RegisterNewAsset(AssetType::Scene, relativePath);
			loadedScene->SetHandle(sceneHandle);
			registryChanged = (sceneHandle != 0);
		}

		if (loadedScene->GetName().empty())
		{
			loadedScene->SetName(relativePath.stem().wstring());
		}

		const uint64_t fileSize = static_cast<uint64_t>(payloadPtr->size());
		const uint64_t diskHash = HashBytesFNV1a64(*payloadPtr);
		const auto writeTime = std::filesystem::last_write_time(fullDiskPath, ec);
		const int64_t writeTicks = ec ? 0 : static_cast<int64_t>(writeTime.time_since_epoch().count());

		if (sceneHandle != 0)
		{
			m_registry.UpdateSourceInfo(sceneHandle, fileSize, writeTicks, diskHash);

			// 5. Sincronizar CookedCache y reemplazar snapshot en m_scenePayloadCache (zero-copy)
			if (!m_cookedCache.IsUpToDate(sceneHandle, AssetType::Scene, AssetCookVersions::Scene, diskHash))
			{
				if (!m_cookedCache.StorePayload(
					sceneHandle,
					AssetType::Scene,
					AssetCookVersions::Scene,
					diskHash,
					/*preferCompression=*/true,
					*payloadPtr))
				{
					BR_CORE_WARN("LoadSceneFromDisk: No se pudo actualizar CookedCache para escena {}.",
					             static_cast<uint64_t>(sceneHandle));
				}
			}

			CacheScenePayload(sceneHandle, std::move(payloadPtr));

			if (registryChanged || m_registry.IsDirty())
			{
				m_registry.SaveToDisk();
			}
		}

		return loadedScene;
	}

	bool EditorAssetManager::SaveSceneToDisk(Scene& scene, std::span<const AssetHandle> pipelineShaderHandles, const std::wstring& targetPathInAssets)
	{
		AssetHandle sceneHandle = scene.GetHandle();
		std::filesystem::path relativeAssetPath;
		const bool isNewOrSaveAs = (sceneHandle == 0 || !targetPathInAssets.empty());

		// Caso 1: Escena nueva o "Guardar Como" con ruta explícita
		if (isNewOrSaveAs)
		{
			if (targetPathInAssets.empty())
			{
				return false;
			}

			relativeAssetPath = NormalizeToAssetsRelativePath(targetPathInAssets);
			if (relativeAssetPath.empty())
			{
				return false;
			}

			// Si ya existe un asset en esa ruta (sobreescritura en Save As), se reutilizará su handle
			sceneHandle = m_registry.FindHandleByPath(relativeAssetPath);
		}
		// Caso 2: Escena existente (Ctrl+S)
		else
		{
			const AssetMetadata& meta = m_registry.GetMetadata(sceneHandle);
			if (!meta || meta.Type != AssetType::Scene || meta.Filename.empty())
			{
				return false;
			}
			relativeAssetPath = meta.Filename;
		}

		// Serializar con el nombre destino y restaurar el anterior si falla
		const std::wstring previousName = scene.GetName();
		const std::wstring targetName = relativeAssetPath.stem().wstring();
		if (isNewOrSaveAs)
		{
			scene.SetName(targetName);
		}

		std::vector<uint8_t> sceneBytes;
		SceneAssetDependencies deps{};
		if (!SerializeSceneInMemory(scene, pipelineShaderHandles, sceneBytes, deps) || sceneBytes.empty())
		{
			if (isNewOrSaveAs)
			{
				scene.SetName(previousName);
			}
			return false;
		}

		// Escritura atómica en Assets/<relativeAssetPath>
		const std::filesystem::path fullDiskPath = std::filesystem::path(m_projectPath) / relativeAssetPath;
		if (!AtomicWriteBinaryFile(fullDiskPath, sceneBytes))
		{
			if (isNewOrSaveAs)
			{
				scene.SetName(previousName);
			}
			return false;
		}

		// Solo tras confirmar la escritura en disco se registra/actualiza el handle en la escena
		if (sceneHandle == 0)
		{
			sceneHandle = m_registry.RegisterNewAsset(AssetType::Scene, relativeAssetPath);
			if (sceneHandle == 0)
			{
				if (isNewOrSaveAs)
				{
					scene.SetName(previousName);
				}
				return false;
			}
		}

		scene.SetHandle(sceneHandle);

		// Actualizar AssetRegistry, CookedCache y snapshot en RAM (zero-copy)
		std::error_code ec;
		const uint64_t contentHash = HashBytesFNV1a64(sceneBytes);
		const uint64_t byteSize = static_cast<uint64_t>(sceneBytes.size());
		const auto writeTime = std::filesystem::last_write_time(fullDiskPath, ec);
		const int64_t writeTicks = ec ? 0 : static_cast<int64_t>(writeTime.time_since_epoch().count());

		m_registry.UpdateSourceInfo(sceneHandle, byteSize, writeTicks, contentHash);
		if (!m_cookedCache.StorePayload(
			sceneHandle,
			AssetType::Scene,
			AssetCookVersions::Scene,
			contentHash,
			/*preferCompression=*/true,
			sceneBytes))
		{
			BR_CORE_WARN("SaveSceneToDisk: Escena guardada en disco, pero falló CookedCache para handle {}.",
			             static_cast<uint64_t>(sceneHandle));
		}

		m_registry.SaveToDisk();

		auto snapshot = std::make_shared<ScenePayload>(std::move(sceneBytes));
		CacheScenePayload(sceneHandle, std::move(snapshot));
		return true;
	}

	bool EditorAssetManager::ReloadScenePayload(AssetHandle handle)
	{
		if (handle == 0)
		{
			return false;
		}

		ScenePayloadPtr refreshed = LoadScenePayloadFromStorage(handle);
		if (!refreshed || refreshed->empty())
		{
			UnloadScenePayload(handle);
			return false;
		}

		CacheScenePayload(handle, std::move(refreshed));
		return true;
	}

	void EditorAssetManager::GarbageCollect(size_t maxToFree)
	{
		if (maxToFree == 0)
		{
			return;
		}

		std::vector<AssetHandle> freedHandles;
		freedHandles.reserve(maxToFree);

		{
			std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
			for (auto it = m_loadedAssets.begin(); it != m_loadedAssets.end(); )
			{
				if (it->second.use_count() == 1)
				{
					freedHandles.push_back(it->first);
					it = m_loadedAssets.erase(it);
					if (freedHandles.size() >= maxToFree)
					{
						break;
					}
				}
				else
				{
					++it;
				}
			}
		}

		// Actualizar el registry fuera de m_assetMutex para mantener orden de locks limpio
		for (AssetHandle handle : freedHandles)
		{
			m_registry.SetLoadedState(handle, false);
		}
	}

	void EditorAssetManager::RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback)
	{
		if (assetHandle == 0)
		{
			if (onLoadedCallback)
			{
				onLoadedCallback(nullptr);
			}
			return;
		}

		// Extraemos metadata FUERA de m_assetMutex para evitar inversión de locks
		AssetMetadata metadataCopy{};
		const bool hasMetadata = m_registry.TryGetMetadata(assetHandle, metadataCopy) && !metadataCopy.IsMissing;

		// Las escenas nunca entran en m_loadedAssets ni en m_pendingAssets; cada petición instancia una copia aislada
		if (hasMetadata && metadataCopy.Type == AssetType::Scene)
		{
			JobSystem::Get().Execute([this, assetHandle, onLoadedCallback]()
			{
				std::shared_ptr<Scene> scene = LoadScene(assetHandle, nullptr);
				if (onLoadedCallback)
				{
					onLoadedCallback(scene);
				}
			}, nullptr, JobPriority::Low);
			return;
		}

		std::shared_ptr<Asset> immediateHit = nullptr;
		std::shared_future<std::shared_ptr<Asset>> futureAsset;
		bool notFound = false;

		{
			std::unique_lock<std::shared_mutex> lock(m_assetMutex);

			if (auto memIt = m_memoryAssets.find(assetHandle); memIt != m_memoryAssets.end())
			{
				immediateHit = memIt->second;
			}
			else if (auto loadedIt = m_loadedAssets.find(assetHandle); loadedIt != m_loadedAssets.end())
			{
				immediateHit = loadedIt->second;
			}
			else if (auto pendingIt = m_pendingAssets.find(assetHandle); pendingIt != m_pendingAssets.end())
			{
				futureAsset = pendingIt->second;
			}
			else if (!hasMetadata)
			{
				notFound = true;
			}
			else
			{
				auto promise = std::make_shared<std::promise<std::shared_ptr<Asset>>>();
				futureAsset = promise->get_future().share();
				m_pendingAssets[assetHandle] = futureAsset;

				JobSystem::Get().Execute([this, assetHandle, metadataCopy, promise]() mutable
				{
					std::shared_ptr<Asset> resultAsset = nullptr;

					if (metadataCopy.EntryKind == AssetEntryKind::SubAsset)
					{
						if (metadataCopy.ParentHandle != 0 && metadataCopy.ParentHandle != assetHandle)
						{
							if (GetAssetRaw(metadataCopy.ParentHandle))
							{
								std::shared_lock<std::shared_mutex> readLock(m_assetMutex);
								if (auto it = m_loadedAssets.find(assetHandle); it != m_loadedAssets.end())
								{
									resultAsset = it->second;
								}
							}
						}
					}
					else
					{
						AssetImporterContext context(*this, m_cookedCache, assetHandle);
						std::shared_ptr<Asset> newAsset = nullptr;
						if (m_importerManager.TryImport(metadataCopy, context, newAsset) && newAsset)
						{
							newAsset->SetHandle(assetHandle);
							resultAsset = std::move(newAsset);
						}
					}

					bool markedLoaded = false;
					{
						std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
						if (resultAsset)
						{
							auto [it, inserted] = m_loadedAssets.try_emplace(assetHandle, resultAsset);
							resultAsset = it->second;
							markedLoaded = true;
						}
						m_pendingAssets.erase(assetHandle);
					}

					if (markedLoaded)
					{
						m_registry.SetLoadedState(assetHandle, true);
					}

					promise->set_value(resultAsset);
				}, nullptr, JobPriority::Low);
			}
		}

		// Invocar callback SIEMPRE fuera de m_assetMutex
		if (immediateHit || notFound)
		{
			if (onLoadedCallback)
			{
				onLoadedCallback(immediateHit);
			}
			return;
		}

		if (onLoadedCallback)
		{
			JobSystem::Get().Execute([futureAsset, onLoadedCallback]()
			{
				onLoadedCallback(futureAsset.get());
			}, nullptr, JobPriority::Low);
		}
	}

	void EditorAssetManager::UnloadAsset(const AssetHandle& assetHandle)
	{
		{
			std::unique_lock<std::shared_mutex> lock(m_assetMutex);
			m_loadedAssets.erase(assetHandle);
		}
		m_registry.SetLoadedState(assetHandle, false);
	}

	std::filesystem::path EditorAssetManager::NormalizeToAssetsRelativePath(const std::filesystem::path& path) const
	{
		if (path.empty())
		{
			return {};
		}

		const std::filesystem::path rootBase = StripTrailingSeparator(m_projectPath);
		std::error_code ec;
		std::filesystem::path result;

		if (path.is_absolute())
		{
			std::filesystem::path canonicalRoot = std::filesystem::weakly_canonical(rootBase, ec);
			if (ec)
			{
				ec.clear();
				canonicalRoot = std::filesystem::absolute(rootBase, ec).lexically_normal();
				if (ec)
				{
					return {};
				}
			}
			canonicalRoot = StripTrailingSeparator(std::move(canonicalRoot));

			std::filesystem::path canonicalTarget = std::filesystem::weakly_canonical(path, ec);
			if (ec)
			{
				ec.clear();
				canonicalTarget = std::filesystem::absolute(path, ec).lexically_normal();
				if (ec)
				{
					return {};
				}
			}

			result = canonicalTarget.lexically_relative(canonicalRoot).lexically_normal();
		}
		else
		{
			result = path.lexically_normal();

			auto it = result.begin();
			if (it != result.end() &&
				EqualsPathSegment(it->wstring(), L"assets") &&
				EqualsPathSegment(rootBase.filename().wstring(), L"assets"))
			{
				std::filesystem::path stripped;
				++it;
				for (; it != result.end(); ++it)
				{
					stripped /= *it;
				}
				result = stripped.lexically_normal();
			}
		}

		if (IsPathEscapingRoot(result))
		{
			return {};
		}

		return std::filesystem::path(result.generic_wstring());
	}

	ScenePayloadPtr EditorAssetManager::LoadScenePayloadFromStorage(const AssetHandle& handle)
	{
		AssetMetadata meta{};
		if (!m_registry.TryGetMetadata(handle, meta) ||
			meta.Type != AssetType::Scene ||
			meta.IsMemoryOnly ||
			meta.IsMissing)
		{
			return nullptr;
		}

		const uint64_t currentSourceHash = ResolveCurrentSourceHash(meta);
		if (currentSourceHash == 0)
		{
			BR_CORE_ERROR("EditorAssetManager::LoadScenePayloadFromStorage: No se pudo leer el archivo fuente para escena {}.", static_cast<uint64_t>(handle));
			return nullptr;
		}

		meta.SourceHash = currentSourceHash;

		// 1. Camino rápido: .bcook vigente en Library/Cooked/
		if (m_cookedCache.IsUpToDate(handle, AssetType::Scene, AssetCookVersions::Scene, currentSourceHash))
		{
			CookedEntryHeader header{};
			auto cachedBytes = std::make_shared<ScenePayload>();
			if (m_cookedCache.LoadPayload(handle, header, *cachedBytes) && !cachedBytes->empty())
			{
				BinaryReader reader(*cachedBytes);
				if (reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
				{
					return cachedBytes;
				}

				BR_CORE_WARN("EditorAssetManager: Payload .bcook corrupto para escena {}; se re-importará desde Assets/.", static_cast<uint64_t>(handle));
			}
		}

		// 2. Camino de importación: leer desde Assets/ vía SceneImporter::ImportPayload
		AssetImporterContext importCtx(*this, m_cookedCache, handle);
		ScenePayloadPtr importedPayload = m_importerManager.TryImportScenePayload(meta, importCtx);
		if (!importedPayload || importedPayload->empty())
		{
			return nullptr;
		}

		BinaryReader importedReader(*importedPayload);
		if (!importedReader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
		{
			BR_CORE_ERROR("EditorAssetManager: Payload importado inválido para escena {}.", static_cast<uint64_t>(handle));
			return nullptr;
		}

		if (!m_cookedCache.IsUpToDate(handle, AssetType::Scene, AssetCookVersions::Scene, currentSourceHash))
		{
			m_cookedCache.StorePayload(
				handle,
				AssetType::Scene,
				AssetCookVersions::Scene,
				currentSourceHash,
				/*preferCompression=*/true,
				*importedPayload);
		}

		return importedPayload;
	}

	AssetType EditorAssetManager::GetAssetType(const AssetHandle& handle) const
	{
		AssetMetadata meta{};
		return m_registry.TryGetMetadata(handle, meta) ? meta.Type : AssetType::None;
	}

	uint64_t EditorAssetManager::ResolveCurrentSourceHash(AssetMetadata& meta)
	{
		if (meta.EntryKind == AssetEntryKind::SubAsset)
		{
			if (meta.ParentHandle == 0 || meta.ParentHandle == meta.Handle)
			{
				return 0;
			}

			AssetMetadata parentMeta{};
			if (!m_registry.TryGetMetadata(meta.ParentHandle, parentMeta) || parentMeta.IsMissing)
			{
				return 0;
			}
			return ResolveCurrentSourceHash(parentMeta);
		}

		if (meta.Filename.empty())
		{
			return 0;
		}

		const std::filesystem::path fullPath = std::filesystem::path(m_projectPath) / meta.Filename;
		std::error_code ec;
		if (!std::filesystem::is_regular_file(fullPath, ec) || ec)
		{
			return 0;
		}

		const uint64_t fileSize = static_cast<uint64_t>(std::filesystem::file_size(fullPath, ec));
		if (ec)
		{
			return 0;
		}

		const auto writeTime = std::filesystem::last_write_time(fullPath, ec);
		if (ec)
		{
			return 0;
		}
		const int64_t writeTicks = static_cast<int64_t>(writeTime.time_since_epoch().count());

		// Fast-path sin leer disco si tamaño y timestamp coinciden
		if (meta.SourceHash != 0 &&
			meta.FileSize == fileSize &&
			meta.LastWriteTimeTicks == writeTicks)
		{
			return meta.SourceHash;
		}

		const uint64_t newHash = ComputeFileContentHash(fullPath);
		if (newHash == 0)
		{
			return 0;
		}

		meta.FileSize = fileSize;
		meta.LastWriteTimeTicks = writeTicks;
		meta.SourceHash = newHash;
		m_registry.UpdateSourceInfo(meta.Handle, fileSize, writeTicks, newHash);
		return newHash;
	}

	bool EditorAssetManager::EnsureCookedPayload(AssetHandle handle, AssetMetadata& meta, CookedEntryHeader& outHeader,
	                                             std::vector<uint8_t>& outPayload)
	{
		outPayload.clear();

		// SubAssets (p. ej. materiales embebidos en FBX/glTF) se validan y cocinan a través de su Model padre
		if (meta.EntryKind == AssetEntryKind::SubAsset)
		{
			if (meta.ParentHandle == 0 || meta.ParentHandle == handle)
			{
				return false;
			}

			AssetMetadata parentMeta{};
			if (!m_registry.TryGetMetadata(meta.ParentHandle, parentMeta) || parentMeta.IsMissing)
			{
				return false;
			}

			CookedEntryHeader parentHeader{};
			std::vector<uint8_t> parentPayload;
			if (!EnsureCookedPayload(meta.ParentHandle, parentMeta, parentHeader, parentPayload))
			{
				return false;
			}

			if (m_cookedCache.LoadPayload(handle, outHeader, outPayload) && !outPayload.empty())
			{
				return true;
			}

			// Fallback: si se borró manualmente el .bcook del SubAsset, re-importar el padre para regenerarlo
			AssetImporterContext importCtx(*this, m_cookedCache, parentMeta.Handle);
			std::shared_ptr<Asset> parentAsset;
			if (!m_importerManager.TryImport(parentMeta, importCtx, parentAsset))
			{
				return false;
			}

			return m_cookedCache.LoadPayload(handle, outHeader, outPayload) && !outPayload.empty();
		}

		if (meta.Type == AssetType::Scene)
		{
			ScenePayloadPtr scenePayload = LoadScenePayloadFromStorage(handle);
			if (!scenePayload || scenePayload->empty())
			{
				return false;
			}
			outPayload = *scenePayload;
			return true;
		}

		const uint64_t currentSourceHash = ResolveCurrentSourceHash(meta);
		if (currentSourceHash == 0)
		{
			return false;
		}

		const uint32_t cookVersion = GetCookVersionForType(meta.Type);
		if (m_cookedCache.IsUpToDate(handle, meta.Type, cookVersion, currentSourceHash))
		{
			if (m_cookedCache.LoadPayload(handle, outHeader, outPayload) && !outPayload.empty())
			{
				return true;
			}
		}

		AssetImporterContext importCtx(*this, m_cookedCache, handle);
		std::shared_ptr<Asset> importedAsset;
		if (!m_importerManager.TryImport(meta, importCtx, importedAsset) || !importedAsset)
		{
			return false;
		}

		return m_cookedCache.LoadPayload(handle, outHeader, outPayload) && !outPayload.empty();
	}

	void EditorAssetManager::GetAssetsDirectory(const std::wstring& directoryPath)
	{
		for (AssetHandle handle : m_registry.GetAllPersistentHandles())
		{
			AssetMetadata meta{};
			if (!m_registry.TryGetMetadata(handle, meta))
			{
				continue;
			}
			if (meta.Type == AssetType::Scene || meta.EntryKind == AssetEntryKind::SubAsset || meta.IsMissing)
			{
				continue;
			}
			GetAssetRaw(handle);
		}
	}

	void EditorAssetManager::ProcessDirectory(const std::wstring& directoryPath)
	{
		std::error_code ec;
		const auto opts = std::filesystem::directory_options::skip_permission_denied;

		for (std::filesystem::recursive_directory_iterator it(directoryPath, opts, ec), end;
			 it != end;
			 it.increment(ec))
		{
			if (ec)
			{
				ec.clear();
				continue;
			}

			const auto& entry = *it;
			if (entry.is_directory(ec))
			{
				if (ShouldSkipDirectory(entry.path()))
				{
					it.disable_recursion_pending();
				}
				continue;
			}

			if (entry.is_regular_file(ec))
			{
				ImportAsset(entry.path());
			}
		}
	}

	AssetMetadata EditorAssetManager::g_nullMetadata;
}
