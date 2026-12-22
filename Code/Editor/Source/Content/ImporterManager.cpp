#include "brepch.h"
#include "ImporterManager.h"

#include "AssetImporter.h"
#include "Importers/ModelImporter.h"
#include "Importers/ShaderImporter.h"
#include "Importers/TextureImporter.h"

namespace Bruno
{
	void ImporterManager::Initialize()
	{
		m_importers.clear();
		m_extensionMap.clear();
		m_sceneImporter = nullptr;

		RegisterImporter<ModelImporter>();
		RegisterImporter<TextureImporter>();
		RegisterImporter<ShaderImporter>();

		RegisterImporter<SceneImporter>();
		if (auto it = m_importers.find(AssetType::Scene); it != m_importers.end())
		{
			m_sceneImporter = static_cast<const SceneImporter*>(it->second.get());
		}
	}

	AssetType ImporterManager::GetAssetTypeByExtension(std::wstring_view extension) const
	{
		if (extension.empty())
		{
			return AssetType::None;
		}

		const auto it = m_extensionMap.find(NormalizeExtension(extension));
		return (it != m_extensionMap.end()) ? it->second : AssetType::None;
	}

	bool ImporterManager::TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset)
	{
		const auto it = m_importers.find(metadata.Type);
		if (it == m_importers.end() || !it->second)
		{
			BR_CORE_WARN << "There is no importer for assets of type: " << GetAssetTypeStringFrom(metadata.Type) << std::endl;
			return false;
		}

		return it->second->TryImport(metadata, context, outputAsset);
	}

	ScenePayloadPtr ImporterManager::TryImportScenePayload(const AssetMetadata& metadata, AssetImporterContext& context) const
	{
		if (!m_sceneImporter || metadata.Type != AssetType::Scene)
		{
			return nullptr;
		}

		return m_sceneImporter->ImportPayload(metadata, context);
	}

	std::wstring ImporterManager::NormalizeExtension(std::wstring_view extension)
	{
		std::wstring result;
		result.reserve(extension.size());
		for (wchar_t ch : extension)
		{
			// Las extensiones de assets son ASCII; evitar dependencias de locale
			if (ch >= L'A' && ch <= L'Z')
			{
				result.push_back(static_cast<wchar_t>(ch - L'A' + L'a'));
			}
			else
			{
				result.push_back(ch);
			}
		}
		return result;
	}
}
