#include "brpch.h"
#include "Material.h"

#include "MaterialManager.h"
#include "Bruno/Content/AssetManager.h"

namespace Bruno
{
	BR_RTTI_DEFINITIONS(Material);

	Material::Material()
	{
		m_handle = {};
	}

	void Material::SetAlbedoTextureIndex(MaterialManager& manager, uint32_t bindlessIndex)
	{
		if (RuntimeMaterialIndex == INVALID_TEXTURE_INDEX)
		{
			return;
		}

		MaterialData& gpuMat = manager.GetMaterial(RuntimeMaterialIndex);
		gpuMat.AlbedoTextureIndex = bindlessIndex;
		manager.MarkAsDirty();
	}

	void Material::SetNormalTextureIndex(MaterialManager& manager, uint32_t bindlessIndex)
	{
		if (RuntimeMaterialIndex == INVALID_TEXTURE_INDEX)
		{
			return;
		}

		MaterialData& gpuMat = manager.GetMaterial(RuntimeMaterialIndex);
		gpuMat.NormalTextureIndex = bindlessIndex;
		manager.MarkAsDirty();
	}

	void Material::SyncToGPU(MaterialManager& manager, uint32_t albedoBindlessIndex, uint32_t normalBindlessIndex)
	{
		MaterialData gpuData{};
		gpuData.AlbedoTint = AlbedoTint;
		gpuData.MetallicFactor = MetallicFactor;
		gpuData.RoughnessFactor = RoughnessFactor;
		gpuData.AlbedoTextureIndex = albedoBindlessIndex;
		gpuData.NormalTextureIndex = normalBindlessIndex;

		if (RuntimeMaterialIndex == INVALID_TEXTURE_INDEX)
		{
			RuntimeMaterialIndex = manager.CreateMaterial(gpuData);
		}
		else
		{
			manager.SetMaterial(RuntimeMaterialIndex, gpuData);
		}
	}
}
