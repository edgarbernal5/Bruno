#pragma once

#include "Bruno/Content/Asset.h"
#include <string>
#include <map>

#include "EnumTypes.h"
#include "Bruno/Math/Math.h"
#include "Bruno/Platform/DirectX/DescriptorAllocator.h"

namespace Bruno
{
	class MaterialManager;
	class GraphicsDevice;
	class Texture;
	class AbstractAssetManager;
	
	class Material : public Asset
	{
		BR_RTTI_DECLARATION(Material, Asset);

	public:
		Material();

		AssetType GetAssetType() const override { return AssetType::Material; }
		
		void SetAlbedoTextureIndex(MaterialManager& manager, uint32_t bindlessIndex);
		void SetNormalTextureIndex(MaterialManager& manager, uint32_t bindlessIndex);
		void SyncToGPU(MaterialManager& manager, uint32_t albedoBindlessIndex = INVALID_TEXTURE_INDEX, uint32_t normalBindlessIndex = INVALID_TEXTURE_INDEX);
		
		std::string Name;

		AssetHandle AlbedoMap = AssetHandle::None;
		AssetHandle NormalMap = AssetHandle::None;
		AssetHandle MetallicRoughnessMap = AssetHandle::None;

		Math::Vector4 AlbedoTint = { 1.0f, 1.0f, 1.0f, 1.0f };
		float MetallicFactor = 0.0f;
		float RoughnessFactor = 0.5f;
		
		// --- ENLACE CON EL RENDERER (LA LLAVE BINDLESS) ---
		// Este es el ID que el sistema le asignará al instanciarse en la GPU.
		// Lo inicializamos en un valor inválido.
		uint32_t RuntimeMaterialIndex = INVALID_TEXTURE_INDEX;
		
	private:
	};
}
