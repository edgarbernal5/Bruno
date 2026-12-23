#include "brepch.h"
#include "SceneImporter.h"

#include <filesystem>
#include <fstream>

#include "Bruno/Content/CookedCache.h"
#include "Bruno/Content/Serialization/SceneSerialization.h"
#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Core/Log.h"
#include "Bruno/Core/StringHelpers.h"

namespace Bruno
{
	namespace
	{
		constexpr std::array<std::wstring_view, 1> kSceneExtensions = { L".bscene" };
		constexpr uint64_t kMaxSceneFileSizeBytes = 256ull * 1024ull * 1024ull; // 256 MB sanity guard
	}
	
	std::span<const std::wstring_view> SceneImporter::GetSupportedExtensions() const
	{
		return kSceneExtensions;
	}
	
	bool SceneImporter::TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset)
	{
		outputAsset.reset();

		// Permite validar/cocinar por el flujo genérico de TryImport sin filtrar una Scene viva
		// a m_loadedAssets. Si prefieres un contrato donde TryImport solo aplique a assets compartidos,
		// puedes usar ImportPayload() directamente desde LoadScenePayloadFromStorage().
		return ImportPayload(metadata, context) != nullptr;
	}

	ScenePayloadPtr SceneImporter::ImportPayload(const AssetMetadata& metadata, AssetImporterContext& context) const
	{
		// Ajustar a metadata.FilePath si ya renombraste metadata.Filename
		const std::filesystem::path absolutePath = context.GetAbsolutePath(metadata.Filename);

		auto payload = std::make_shared<ScenePayload>();
		if (!ReadBinaryFile(absolutePath, *payload))
		{
			return nullptr;
		}

		// Validación fail-fast: solo cabecera SCN1 + versión, sin tocar EnTT ni GPU
		BinaryReader reader(*payload);
		if (!reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
		{
			BR_CORE_ERROR("SceneImporter: Cabecera SCN1 invalida o version incompatible en {}", 
				Bruno::ToUtf8(absolutePath.wstring()));
			return nullptr;
		}

		// Si ya estás usando el flujo con CookedCache en AssetImporterContext:
		 context.StoreCookedPayload(
		     metadata.Handle,
		     AssetType::Scene,
		     AssetCookVersions::Scene,
		     metadata.SourceHash,
		     /*preferCompression=*/true,
		     *payload);

		return payload;
	}

	bool SceneImporter::ReadBinaryFile(const std::filesystem::path& absolutePath, ScenePayload& outBytes)
	{
		outBytes.clear();

		std::ifstream file(absolutePath, std::ios::binary | std::ios::ate);
		if (!file.is_open())
		{
			return false;
		}

		const std::streampos endPos = file.tellg();
		if (endPos <= 0 || static_cast<uint64_t>(endPos) > kMaxSceneFileSizeBytes)
		{
			return false;
		}

		const auto fileSize = static_cast<size_t>(endPos);
		outBytes.resize(fileSize);

		file.seekg(0, std::ios::beg);
		if (!file.read(reinterpret_cast<char*>(outBytes.data()), static_cast<std::streamsize>(fileSize)))
		{
			outBytes.clear();
			return false;
		}

		return true;
	}
}
