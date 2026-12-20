#include "brepch.h"
#include "EditorAssetManager.h"

#include <filesystem>

#include "Bruno/Content/Packaging/PakWriter.h"
#include "Bruno/Content/Serialization/EnumTypes.h"
#include "Bruno/Content/Serialization/MaterialPayloadSerializer.h"
#include "Bruno/Content/Serialization/ModelPayloadSerializer.h"
#include "Bruno/Content/Serialization/ShaderPayloadSerializer.h"
#include "Bruno/Content/Serialization/Texture2DPayloadSerializer.h"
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
			const std::wstring ext = filePath.extension().wstring();
			return name == L"AssetRegistry.breg" || ext == L".tmp" || ext == L".corrupt" || ext == L".bcook";
		}
	}

	AssetMetadata EditorAssetManager::g_nullMetadata;
	
	EditorAssetManager::EditorAssetManager(const std::wstring& projectPath) :
		m_projectPath(projectPath),
		m_registry(std::filesystem::path(projectPath) / L"AssetRegistry.breg")
	{
		m_importerManager.Initialize();
		
		m_payloadSerializers.Emplace<MaterialPayloadSerializer>();
		m_payloadSerializers.Emplace<ModelPayloadSerializer>();
		m_payloadSerializers.Emplace<ShaderPayloadSerializer>();
		m_payloadSerializers.Emplace<Texture2DPayloadSerializer>();
		
		// 1. Cargar handles previos ANTES de escanear disco
		m_registry.LoadFromDisk();

		// 2. Reconciliar Assets/ conservando handles existentes
		m_registry.BeginReconcile();
		ProcessDirectory(projectPath);
		m_registry.EndReconcile();

		// 3. Persistir solo si aparecieron assets nuevos o cambios de metadata
		m_registry.SaveToDisk();

		// 4. Precarga temporal existente (excluye Scene y SubAsset)
		GetAssetsDirectory(projectPath); // TODO: HACK

		// 5. Si la importación registró nuevos SubAssets (materiales de modelos), persistirlos
		m_registry.SaveToDisk();
	}
	
	void EditorAssetManager::AddMemoryOnlyAssetRaw(std::shared_ptr<Asset> asset)
	{
		if (!asset)
		{
			return;
		}

		const AssetHandle handle = asset->GetHandle();
		const AssetType type = asset->GetAssetType();

		// Regla crítica: una Scene jamás vive mutable dentro de m_memoryAssets.
		// Se congela en un snapshot SCN1 inmutable.
		if (type == AssetType::Scene)
		{
			auto scene = std::static_pointer_cast<Scene>(asset);
			auto snapshotBytes = std::make_shared<ScenePayload>();
			SceneAssetDependencies deps{};
			if (!SerializeSceneInMemory(*scene, {}, *snapshotBytes, deps))
			{
				BT_CORE_ERROR("EditorAssetManager: fallo al congelar snapshot SCN1 en memoria.");
				return;
			}

			AssetMetadata metadata{};
			metadata.Handle = handle;
			metadata.Type = AssetType::Scene;
			metadata.IsLoaded = false; // No hay instancia viva cacheada
			metadata.IsMemoryOnly = true;
			m_assetTable[handle] = metadata;

			UpdateScenePayloadCache(handle, std::move(snapshotBytes));
			return;
		}

		AssetMetadata metadata{};
		metadata.Handle = handle;
		metadata.IsLoaded = true;
		metadata.Type = type;
		metadata.IsMemoryOnly = true;
		m_assetTable[handle] = metadata;
		m_memoryAssets[handle] = std::move(asset);
		
		/*
		AssetMetadata metadata;
		metadata.Handle = asset->GetHandle();
		metadata.IsLoaded = true;
		metadata.Type = asset->GetAssetType();
		metadata.IsMemoryOnly = true;
		m_assetTable[metadata.Handle] = metadata;

		m_memoryAssets[metadata.Handle] = asset;*/
	}

	std::shared_ptr<Asset> EditorAssetManager::GetAssetRaw(const AssetHandle& assetHandle)
	{
		if (assetHandle == 0)
		{
			return nullptr;
		}
		
		// Intercepción polimórfica: incluso vía GetAsset<Asset>(handle) devuelve copia fresca
		/*auto& metadata = GetMetadata(assetHandle);
		if (metadata && metadata.Type == AssetType::Scene)
		{
			return LoadScene(assetHandle, nullptr);
		}*/
		
		if (IsMemoryAsset(assetHandle))
		{
			return m_memoryAssets[assetHandle];
		}

		AssetMetadata metadata{};
		if (!m_registry.TryGetMetadata(assetHandle, metadata) || metadata.IsMissing)
		{
			return nullptr;
		}

		if (auto it = m_loadedAssets.find(assetHandle); it != m_loadedAssets.end())
		{
			return it->second;
		}

		// Caso crítico: si un .bscene pide un Material sub-asset antes de cargar su Model padre
		if (metadata.EntryKind == AssetEntryKind::SubAsset)
		{
			if (metadata.ParentHandle == 0 || metadata.ParentHandle == assetHandle)
			{
				return nullptr;
			}

			// Cargar el modelo padre ejecuta ModelImporter y puebla m_loadedAssets[subHandle]
			if (!GetAssetRaw(metadata.ParentHandle))
			{
				return nullptr;
			}

			auto loadedIt = m_loadedAssets.find(assetHandle);
			return (loadedIt != m_loadedAssets.end()) ? loadedIt->second : nullptr;
		}

		std::shared_ptr<Asset> asset = nullptr;
		AssetImporterContext context(*this, metadata.Handle); // Ver paso 4
		if (!m_importerManager.TryImport(metadata, context, asset) || !asset)
		{
			return nullptr;
		}

		asset->SetHandle(assetHandle);
		m_loadedAssets[assetHandle] = asset;
		m_registry.SetLoadedState(assetHandle, true);
		return asset;
	}

	std::wstring EditorAssetManager::GetAbsolutePath(const std::wstring& path) const
	{
		std::filesystem::path absolutePath = m_projectPath;
		absolutePath /= path;

		return absolutePath;
	}

	AssetMetadata& EditorAssetManager::GetMetadata(const AssetHandle& handle)
	{
		if (m_assetTable.Contains(handle))
		{
			return m_assetTable[handle];
		}

		return g_nullMetadata;
	}

	const AssetMetadata& EditorAssetManager::GetMetadata(const std::wstring& filename)
	{
		std::filesystem::path relativePath = std::filesystem::relative(filename, m_projectPath);

		for (auto& [handle, metadata] : m_assetTable)
		{
			if (metadata.Filename == relativePath)
			{
				return metadata;
			}
		}
		return g_nullMetadata;
	}

	AssetHandle EditorAssetManager::ImportAsset(const std::wstring& filename)
	{
		const std::filesystem::path fullPath(filename);
		if (ShouldSkipFile(fullPath))
		{
			return 0;
		}
		
		std::filesystem::path relativePath = std::filesystem::relative(filename, m_projectPath).lexically_normal();
		if (relativePath.empty())
		{
			return 0;
		}
		
		const AssetType assetType = m_importerManager.GetAssetTypeByExtension(relativePath.extension().wstring());
		if (assetType == AssetType::None)
		{
			return 0;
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
	
	bool EditorAssetManager::BakePak(const std::wstring& outputPakPath)
	{
		PakWriter writer(outputPakPath);
		if (!writer.Begin())
		{
			return false;
		}

		std::shared_lock<std::shared_mutex> lock(m_assetMutex);
		for (const auto& [handle, metadata] : m_assetTable)
		{
			if (metadata.IsMemoryOnly)
			{
				continue;
			}

			// Asegura tener el asset cargado/importado para serializar su payload binario
			std::shared_ptr<Asset> asset = GetAssetRaw(handle);
			if (!asset)
			{
				continue;
			}

			AssetSerializeOptions options{};
			PakBakeItem item{};
			item.Handle = static_cast<uint64_t>(handle);
			item.AssetTypeId = static_cast<uint32_t>(metadata.Type);
			
			// Serializa el asset a bytes crudos listos para DeserializeAsset en RuntimeAssetManager
			if (!SerializeAssetToPayload(*asset, item.RawPayload, options))
			{
				return false;
			}
			
			// Texturas ya comprimidas (ej. DDS/BCn) suelen ganar poco o nada con zlib
			//const bool isAlreadyCompressedTexture = (metadata.Type == AssetType::Texture);
			//item.PreferCompression = !isAlreadyCompressedTexture;
			
			item.PreferCompression = options.PreferCompression;
			item.EntryFlags = options.EntryFlags;
			
			if (!writer.AppendItem(item))
			{
				return false;
			}
		}

		return writer.Finalize();
	}

	std::shared_ptr<Scene> EditorAssetManager::LoadSceneFromDisk(const std::wstring& scenePathInAssets,
		std::vector<AssetHandle>* outPipelineShaderHandles)
	{
		const std::filesystem::path relativePath = NormalizeToAssetsRelativePath(scenePathInAssets);
	    if (relativePath.empty())
	    {
	        BT_CORE_ERROR("LoadSceneFromDisk: Ruta inválida o fuera de Assets/: {}", scenePathInAssets.string());
	        return nullptr;
	    }

	    const std::filesystem::path fullDiskPath = m_assetsRootDirectory / relativePath;
	    std::error_code ec;
	    if (!std::filesystem::exists(fullDiskPath, ec))
	    {
	        BT_CORE_ERROR("LoadSceneFromDisk: No existe el archivo de escena: {}", fullDiskPath.string());
	        return nullptr;
	    }

	    // 1. Leer bytes del archivo .bscene desde disco
	    std::ifstream file(fullDiskPath, std::ios::binary | std::ios::ate);
	    if (!file.is_open())
	    {
	        return nullptr;
	    }

	    const std::streamsize fileSize = file.tellg();
	    if (fileSize <= 0)
	    {
	        return nullptr;
	    }
	    file.seekg(0, std::ios::beg);

	    std::vector<uint8_t> sceneBytes(static_cast<size_t>(fileSize));
	    if (!file.read(reinterpret_cast<char*>(sceneBytes.data()), fileSize))
	    {
	        return nullptr;
	    }

	    // 2. Obtener o registrar el AssetHandle en AssetRegistry (soporta escenas copiadas manualmente a Assets/)
	    AssetHandle sceneHandle = m_registry.FindHandleByPath(relativePath);
	    if (sceneHandle == 0)
	    {
	        sceneHandle = m_registry.RegisterNewAsset(AssetType::Scene, relativePath);
	        m_registry.SaveToDisk();
	    }

	    // 3. Mantener CookedCache sincronizado si el archivo cambió en disco
	    const uint64_t diskHash = HashBytesFNV1a64(sceneBytes);
	    CookedEntryHeader cachedHeader{};
	    if (!m_cookedCache.ReadHeader(sceneHandle, cachedHeader) || cachedHeader.SourceHash != diskHash)
	    {
	        m_cookedCache.StorePayload(sceneHandle, AssetType::Scene, diskHash, sceneBytes);
	    }

	    // 4. Reconstruir la Scene en memoria y disparar la carga de sus dependencias
	    auto loadedScene = std::make_shared<Scene>();
	    loadedScene->SetHandle(sceneHandle);

	    if (!DeserializeSceneFromPayload(sceneBytes, *loadedScene, *this, outPipelineShaderHandles))
	    {
	        BT_CORE_ERROR("LoadSceneFromDisk: Fallo al deserializar payload SCN1 en {}", relativePath.string());
	        return nullptr;
	    }

	    if (loadedScene->GetName().empty())
	    {
	        loadedScene->SetName(relativePath.stem().wstring());
	    }

	    return loadedScene;
	}

	bool EditorAssetManager::SaveSceneToDisk(Scene& scene, std::span<const AssetHandle> pipelineShaderHandles, const std::wstring& targetPathInAssets)
	{
		AssetHandle sceneHandle = scene.GetHandle();
	    std::filesystem::path relativeAssetPath;

	    // Caso 1: Escena nueva (o "Guardar Como" con nueva ruta explícita)
	    if (sceneHandle == 0 || !targetPathInAssets.empty())
	    {
	        if (targetPathInAssets.empty())
	        {
	            BT_CORE_ERROR("SaveSceneToDisk: Se requiere una ruta destino para una escena nueva.");
	            return false;
	        }

	        relativeAssetPath = NormalizeToAssetsRelativePath(targetPathInAssets);
	        if (relativeAssetPath.empty())
	        {
	            BT_CORE_ERROR("SaveSceneToDisk: La ruta debe estar dentro de la carpeta Assets/.");
	            return false;
	        }

	        // Si ya existía un asset en esa ruta (ej. sobreescritura en diálogo Save As), reutilizar su handle
	        if (AssetHandle existingAtPath = m_registry.FindHandleByPath(relativeAssetPath); existingAtPath != 0)
	        {
	            sceneHandle = existingAtPath;
	        }
	        else
	        {
	            sceneHandle = m_registry.RegisterNewAsset(AssetType::Scene, relativeAssetPath);
	        }

	        scene.SetHandle(sceneHandle);
	        scene.SetName(relativeAssetPath.stem().wstring());
	    }
	    // Caso 2: Escena existente (Ctrl+S)
	    else
	    {
	        const AssetMetadata* meta = m_registry.GetMetadata(sceneHandle);
	        if (!meta)
	        {
	            BT_CORE_ERROR("SaveSceneToDisk: AssetHandle {} no encontrado en AssetRegistry.", static_cast<uint64_t>(sceneHandle));
	            return false;
	        }
	        relativeAssetPath = meta->FilePath;
	    }

	    // Serializar el estado vivo del registry a bytes (SCN1)
	    std::vector<uint8_t> sceneBytes;
	    SceneAssetDependencies deps{};
	    if (!SerializeSceneInMemory(scene, pipelineShaderHandles, sceneBytes, deps))
	    {
	        return false;
	    }

	    // Escritura atómica en Assets/<relativeAssetPath>
	    const std::filesystem::path fullDiskPath = m_assetsRootDirectory / relativeAssetPath;
	    std::error_code ec;
	    std::filesystem::create_directories(fullDiskPath.parent_path(), ec);

	    std::filesystem::path tempPath = fullDiskPath;
	    tempPath += L".tmp";

	    {
	        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
	        if (!out.is_open()) return false;
	        out.write(reinterpret_cast<const char*>(sceneBytes.data()), static_cast<std::streamsize>(sceneBytes.size()));
	        if (!out.good()) return false;
	    }

	    std::filesystem::rename(tempPath, fullDiskPath, ec);
	    if (ec)
	    {
	        std::filesystem::remove(tempPath, ec);
	        return false;
	    }

	    // Actualizar CookedCache y persistir el AssetRegistry (.bproj / registry)
	    const uint64_t contentHash = HashBytesFNV1a64(sceneBytes);
	    m_cookedCache.StorePayload(sceneHandle, AssetType::Scene, contentHash, sceneBytes);
	    m_registry.SaveToDisk();

	    return true;
	}

	void EditorAssetManager::GarbageCollect(size_t maxToFree)
	{
		// Bloqueo exclusivo porque vamos a modificar el mapa de memoria
		std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
		
		const int MAX_ASSETS_TO_FREE_PER_JOB = 10;
		int freedCount = 0;
		
		// Iteramos sobre todos los assets cargados actualmente
		for (auto it = m_loadedAssets.begin(); it != m_loadedAssets.end(); )
		{
			// Si el use_count() es 1, significa que SOLO el AssetManager tiene la referencia.
			// Ninguna entidad o sistema activo lo está utilizando.
			if (it->second.use_count() == 1)
			{
				// 1. Actualizamos la metadata para reflejar que ya no está en RAM
				m_assetTable[it->first].IsLoaded = false;
            
				// 2. Al borrarlo del mapa, el use_count baja a 0.
				// Esto dispara el destructor del Asset (Texture2D, Model, etc.)
				// el cual liberará su VRAM automáticamente gracias al RAII.
				it = m_loadedAssets.erase(it);
				
				if (++freedCount >= MAX_ASSETS_TO_FREE_PER_JOB)
				{
					break;
				}
			}
			else
			{
				++it; // Aún está en uso, pasamos al siguiente
			}
		}
	}

	void EditorAssetManager::RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback)
	{
		std::shared_future<std::shared_ptr<Asset>> futureAsset;
		bool isFirstRequester = false;

		// 1. FASE DE INTERCEPCIÓN (Lock Exclusivo y rápido)
		{
			std::unique_lock<std::shared_mutex> lock(m_assetMutex);

			// A. ¿Ya está cargado y listo en RAM?
			if (IsMemoryAsset(assetHandle))
			{
				if (onLoadedCallback)
				{
					onLoadedCallback(m_memoryAssets[assetHandle]);
				}
				return;
			}
			if (m_loadedAssets.find(assetHandle) != m_loadedAssets.end())
			{
				if (onLoadedCallback)
				{
					onLoadedCallback(m_loadedAssets[assetHandle]);
				}
				return;
			}

			// B. ¿Alguien más ya lo está cargando en este preciso instante?
			if (m_pendingAssets.find(assetHandle) != m_pendingAssets.end())
			{
				// ¡Estampida interceptada! Solo copiamos el futuro.
				futureAsset = m_pendingAssets[assetHandle];
			} 
			else
			{
				// C. Somos los primeros. Creamos la promesa y registramos el futuro.
				auto promise = std::make_shared<std::promise<std::shared_ptr<Asset>>>();
				futureAsset = promise->get_future().share();
	            
				m_pendingAssets[assetHandle] = futureAsset;
				isFirstRequester = true;

				// Extraemos la metadata de forma segura
				AssetMetadata metadataCopy = GetMetadata(assetHandle);
				if (!metadataCopy)
				{
					m_pendingAssets.erase(assetHandle); // Fallo rápido
					if (onLoadedCallback)
					{
						onLoadedCallback(nullptr);
					}
					return;
				}

				// ==========================================
				// 2. EL TRABAJO PESADO (Solo se ejecuta 1 vez)
				// ==========================================
				// Usamos 'mutable' para poder modificar (cumplir) la promesa movida[cite: 2]
				JobSystem::Get().Execute([this, assetHandle, metadataCopy, promise]() mutable 
				{
					AssetImporterContext context(*this);
					std::shared_ptr<Asset> newAsset = nullptr;

					// I/O Lento (Assimp, Decodificación PNG, etc.)
					bool importSuccess = m_importerManager.TryImport(metadataCopy, context, newAsset);

					// Sección crítica para consolidar la memoria
					{
						std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
	                    
						if (importSuccess)
						{
							m_loadedAssets[assetHandle] = newAsset;
							m_assetTable[assetHandle].IsLoaded = true;
						}
	                    
						// Ya no está "en vuelo", lo borramos del mapa temporal
						m_pendingAssets.erase(assetHandle); 
					}

					// Despierta a todos los std::shared_future en espera
					promise->set_value(newAsset);
				}, nullptr, JobPriority::Low);
			}
		}

		// ==========================================
		// 3. LA RESOLUCIÓN DEL CALLBACK (Para los 100 requirientes)
		// ==========================================
		if (onLoadedCallback)
		{
			// En lugar de bloquear el hilo principal con future.get(), 
			// lanzamos un micro-job que esperará la resolución asíncronamente.
			JobSystem::Get().Execute([futureAsset, onLoadedCallback]() 
			{
				// .get() bloqueará este micro-job secundario hasta que p.set_value() suceda.
				// Al ser std::shared_future, es seguro que múltiples hilos llamen a get() a la vez.
				const std::shared_ptr<Asset> asset = futureAsset.get();
				onLoadedCallback(asset);
			}, nullptr, JobPriority::Low);
		}
	}

	void EditorAssetManager::UnloadAsset(const AssetHandle& assetHandle)
	{
		std::unique_lock<std::shared_mutex> lock(m_assetMutex);
		m_loadedAssets.erase(assetHandle);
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
		for (const auto& entry : std::filesystem::directory_iterator(directoryPath))
		{
			if (entry.is_directory())
			{
				ProcessDirectory(entry.path());
			}
			else
			{
				ImportAsset(entry.path());
			}
		}
	}

	AssetType EditorAssetManager::GetAssetTypeByExtension(const std::string& fileExtension)
	{
		auto it = g_AssetExtensionMap.find(fileExtension);
		if (it != g_AssetExtensionMap.end())
		{
			return it->second;
		}

		return AssetType::None;
	}

	bool EditorAssetManager::SerializeAssetToPayload(const Asset& asset, std::vector<uint8_t>& outPayload, AssetSerializeOptions& outOptions) const
	{
		const IAssetPayloadSerializer* serializer = m_payloadSerializers.Find(asset.GetAssetType());
		if (!serializer)
		{
			return false;
		}

		return serializer->Serialize(asset, outPayload, outOptions);
	}
}
