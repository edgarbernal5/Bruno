#include "brepch.h"
#include "EditorAssetManager.h"

#include <filesystem>

#include "Bruno/Content/Packaging/PakWriter.h"
#include "Bruno/Core/JobSystem.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(EditorAssetManager);

	EditorAssetManager::EditorAssetManager(const std::wstring& projectPath) :
		m_projectPath(projectPath)
	{
		m_importerManager.Initialize();
		ProcessDirectory(projectPath);
		GetAssetsDirectory(projectPath);//TODO: HACK
	}

	void EditorAssetManager::AddMemoryOnlyAsset(std::shared_ptr<Asset> asset)
	{
		AssetMetadata metadata;
		metadata.Handle = asset->GetHandle();
		metadata.IsLoaded = true;
		metadata.Type = asset->GetAssetType();
		metadata.IsMemoryOnly = true;
		m_assetTable[metadata.Handle] = metadata;

		m_memoryAssets[metadata.Handle] = asset;
	}

	std::shared_ptr<Asset> EditorAssetManager::GetAssetRaw(const AssetHandle& assetHandle)
	{
		if (IsMemoryAsset(assetHandle))
		{
			return m_memoryAssets[assetHandle];
		}

		auto& metadata = GetMetadata(assetHandle);
		if (!metadata)
		{
			return nullptr;
		}

		std::shared_ptr<Asset> asset = nullptr;
		if (!metadata.IsLoaded)
		{
			AssetImporterContext context(*this);
			if (!m_importerManager.TryImport(metadata, context, asset))
			{
				return nullptr;
			}
			metadata.IsLoaded = true;
			m_loadedAssets[assetHandle] = asset;
		}
		else
		{
			asset = m_loadedAssets[assetHandle];
		}
		return asset;
	}

	std::wstring EditorAssetManager::GetAbsolutePath(const std::wstring& path)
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
		std::filesystem::path relativePath = std::filesystem::relative(filename, m_projectPath);
		auto& metadata = GetMetadata(relativePath);
		if (metadata)
		{
			return metadata.Handle;
		}

		std::string extension = relativePath.extension().string();
		std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch){ return std::tolower(ch); });
		
		AssetType assetType = GetAssetTypeByExtension(extension);
		if (assetType == AssetType::None)
		{
			return 0;
		}

		AssetMetadata newMetadata;
		newMetadata.Handle = {};
		newMetadata.Filename = relativePath;
		newMetadata.Type = assetType;
		m_assetTable[newMetadata.Handle] = newMetadata;

		return newMetadata.Handle;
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

			PakBakeItem item{};
			item.Handle = static_cast<uint64_t>(handle);
			item.AssetTypeId = static_cast<uint32_t>(metadata.Type);

			// Texturas ya comprimidas (ej. DDS/BCn) suelen ganar poco o nada con zlib
			const bool isAlreadyCompressedTexture = (metadata.Type == AssetType::Texture);
			item.PreferCompression = !isAlreadyCompressedTexture;

			// Serializa el asset a bytes crudos listos para DeserializeAsset en RuntimeAssetManager
			//if (!SerializeAssetToPayload(*asset, item.RawPayload))
			{
				return false;
			}

			if (!writer.AppendItem(item))
			{
				return false;
			}
		}

		return writer.Finalize();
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
	        if (IsMemoryAsset(assetHandle)) {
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
	        if (m_pendingAssets.find(assetHandle) != m_pendingAssets.end()) {
	            // ¡Estampida interceptada! Solo copiamos el futuro.
	            futureAsset = m_pendingAssets[assetHandle];
	        } 
	        else {
	            // C. Somos los primeros. Creamos la promesa y registramos el futuro.
	        	auto promise = std::make_shared<std::promise<std::shared_ptr<Asset>>>();
	        	futureAsset = promise->get_future().share();
	            
	            m_pendingAssets[assetHandle] = futureAsset;
	            isFirstRequester = true;

	            // Extraemos la metadata de forma segura
	            AssetMetadata metadataCopy = GetMetadata(assetHandle);
	            if (!metadataCopy) {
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
	            std::shared_ptr<Asset> asset = futureAsset.get();
	            onLoadedCallback(asset);
	        });
	    }
	}

	void EditorAssetManager::UnloadAsset(const AssetHandle& assetHandle)
	{
	}

	void EditorAssetManager::GetAssetsDirectory(const std::wstring& directoryPath)
	{
		for (auto& [handle, metadata] : m_assetTable)
		{
			auto asset = GetAssetRaw(handle);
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

	AssetMetadata EditorAssetManager::g_nullMetadata;
}
