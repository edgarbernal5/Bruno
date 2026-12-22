#pragma once

#include "Bruno/Content/AssetMetadata.h"
#include "Bruno/Content/AssetTypes.h"
#include "Bruno/Content/Asset.h"
#include "AssetImporter.h"
#include "AssetImporterContext.h"

#include <unordered_map>
#include <memory>

#include "Importers/SceneImporter.h"

namespace Bruno
{
	class ImporterManager
	{
	public:
		ImporterManager() = default;
		~ImporterManager() = default;

		ImporterManager(const ImporterManager&) = delete;
		ImporterManager& operator=(const ImporterManager&) = delete;
		
		void Initialize();
		
		AssetType GetAssetTypeByExtension(std::wstring_view extension) const;
		
		bool TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset);
		
		// Vía directa y sin casting para cargar blueprints binarios SCN1
		ScenePayloadPtr TryImportScenePayload(const AssetMetadata& metadata, AssetImporterContext& context) const;
		
	private:
		template <typename TImporter, typename... TArgs>
		void RegisterImporter(TArgs&&... args)
		{
			static_assert(std::is_base_of_v<AbstractAssetImporter, TImporter>,
				"TImporter debe heredar de AbstractAssetImporter");

			auto importer = std::make_unique<TImporter>(std::forward<TArgs>(args)...);
			const AssetType type = importer->GetAssetType();

			for (std::wstring_view ext : importer->GetSupportedExtensions())
			{
				m_extensionMap[std::wstring(ext)] = type;
			}

			m_importers[type] = std::move(importer);
		}

		static std::wstring NormalizeExtension(std::wstring_view extension);
		
		std::unordered_map<AssetType, std::unique_ptr<AbstractAssetImporter>> m_importers;
		std::unordered_map<std::wstring, AssetType> m_extensionMap;
		
		// Puntero no-propietario para acceso directo O(1) desde TryImportScenePayload
		const SceneImporter* m_sceneImporter = nullptr;
	};
}
