#include "brepch.h"
#include "ModelImporter.h"

#include "Berta/Core/Base.h"
#include "Bruno/Content/AssetRegistry.h"
#include "Bruno/Content/CookedCache.h"
#include "Bruno/Content/Serialization/Models/EnumTypes.h"
#include "Bruno/Core/StringHelpers.h"
#include "Bruno/Renderer/Materials/Material.h"

namespace Bruno
{
	bool ModelImporter::TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset)
	{
		Assimp::Importer importer;

		uint32_t flags = aiProcess_Triangulate |
			aiProcess_OptimizeMeshes |
			aiProcess_ImproveCacheLocality |
			aiProcess_JoinIdenticalVertices |
			//aiProcess_SortByPType | 
			aiProcess_FindInvalidData |
			aiProcess_FindDegenerates |
			aiProcess_GenSmoothNormals |
			aiProcess_ConvertToLeftHanded |
			aiProcess_FlipUVs;

		//TODO: sort by primitive type (i.e. aiProcess_SortByPType)
		//Look at AssimpMeshImporter.cpp in Hazel
		//aiProcessPreset_TargetRealtime_MaxQuality | aiProcess_ConvertToLeftHanded

		importer.SetPropertyInteger(AI_CONFIG_PP_FD_REMOVE, true);

		auto assetFilename = context.GetAbsolutePath(metadata.Filename);
		const aiScene* aiScene = importer.ReadFile(WStringToString(assetFilename), flags);
		if (aiScene == nullptr)
		{
			return false;
		}

		std::vector<std::shared_ptr<Material>> materials;
		if (aiScene->HasMaterials())
		{
			std::filesystem::path directory = assetFilename;
			ProcessMaterials(aiScene, directory.parent_path(), materials, context);
		}

		std::vector<ModelVertex> vertices;
		std::vector<uint32_t> indices;
		std::vector<std::shared_ptr<Mesh>> meshes;
		if (aiScene->HasMeshes())
		{
			uint32_t vertexCount = 0;
			uint32_t indexCount = 0;

			for (size_t i = 0; i < aiScene->mNumMeshes; i++)
			{
				ProcessMesh(aiScene->mMeshes[i], vertices, indices, meshes, vertexCount, indexCount);
			}
		}

		std::vector<ModelNode> modelNodes;
		auto& rootNode = modelNodes.emplace_back();
		rootNode.Parent = ModelNode::NullNode;
		ProcessNode(aiScene->mRootNode, 0, modelNodes, meshes, Math::Matrix::Identity);
		
		std::vector<ModelLight> modelLights;
		ProcessLights(aiScene, modelLights);
		
		// ==========================================================
		// Cálculo del Bounding Box Global del Modelo
		// ==========================================================
		Math::BoundingBox modelAABB;
		bool isFirstMesh = true;

		for (const auto& mesh : meshes)
		{
			Math::BoundingBox transformedSubmeshAABB;
			mesh->GetBoundingBox().Transform(transformedSubmeshAABB, mesh->GetTransform());

			if (isFirstMesh)
			{
				modelAABB = transformedSubmeshAABB;
				isFirstMesh = false;
			}
			else
			{
				Math::BoundingBox::CreateMerged(modelAABB, modelAABB, transformedSubmeshAABB);
			}
		}
		
		// COCINAR MDL1 A DISCO MIENTRAS vertices E indices SIGUEN EN MEMORIA LOCAL
		ModelPayloadData cookDesc{};
		cookDesc.Name = metadata.FilePath.stem().string();
		cookDesc.VertexStride = sizeof(ModelVertex);
		cookDesc.VertexCount = static_cast<uint32_t>(vertices.size());
		cookDesc.Use16BitIndices = false;
		cookDesc.VertexBytes = std::span<const uint8_t>(
			reinterpret_cast<const uint8_t*>(vertices.data()),
			vertices.size() * sizeof(ModelVertex));
		cookDesc.IndexBytes = std::span<const uint8_t>(
			reinterpret_cast<const uint8_t*>(indices.data()),
			indices.size() * sizeof(uint32_t));
		
		// Rellenar cookDesc.Submeshes (con material->GetHandle()) y cookDesc.Nodes...
		for (size_t i = 0; i < meshes.size(); ++i)
		{
			SubmeshPayloadData sub{};
			sub.BaseVertex = meshes[i]->GetBaseVertex();
			sub.BaseIndex = meshes[i]->GetBaseIndex();
			sub.IndexCount = meshes[i]->GetIndexCount();
			sub.VertexCount = meshes[i]->GetVertexCount();
			sub.MaterialHandle = (meshes[i]->GetMaterialIndex() < materials.size())
				? materials[meshes[i]->GetMaterialIndex()]->GetHandle()
				: AssetHandle{ 0 };
			cookDesc.Submeshes.push_back(sub);
		}
		
		std::vector<uint8_t> mdlPayload;
		if (SerializeModelPayloadData(cookDesc, mdlPayload))
		{
			context.StoreCookedPayload(
				metadata.Handle,
				AssetType::Model,
				AssetCookVersions::Model,
				metadata.SourceHash,
				/*preferCompression=*/true,
				mdlPayload
			);
		}
		
		std::wstring name = Berta::StringUtils::UTF8ToWide(aiScene->mName.C_Str());
		auto newModel = std::make_shared<Model>(std::move(vertices), std::move(indices), std::move(materials), std::move(meshes), std::move(modelNodes), std::move(modelLights), modelAABB);
		newModel->SetHandle(metadata.Handle);
		newModel->SetName(name);

		outputAsset = std::move(newModel);
		return true;
	}

	void ModelImporter::ProcessMesh(aiMesh* aiMesh, std::vector<ModelVertex>& vertices, std::vector<uint32_t>& indices, std::vector<std::shared_ptr<Mesh>>& meshes, uint32_t& baseVertex, uint32_t& baseIndex)
	{
		Math::Vector3 aabbMin = { FLT_MAX, FLT_MAX, FLT_MAX };
		Math::Vector3 aabbMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

		for (uint32_t i = 0; i < aiMesh->mNumVertices; i++)
		{
			auto& vertex = vertices.emplace_back();
			vertex.Position = Math::Vector3 { aiMesh->mVertices[i].x, aiMesh->mVertices[i].y, aiMesh->mVertices[i].z };

			aabbMin.x = std::min<float>(aabbMin.x, vertex.Position.x);
			aabbMin.y = std::min<float>(aabbMin.y, vertex.Position.y);
			aabbMin.z = std::min<float>(aabbMin.z, vertex.Position.z);
			aabbMax.x = std::max<float>(aabbMax.x, vertex.Position.x);
			aabbMax.y = std::max<float>(aabbMax.y, vertex.Position.y);
			aabbMax.z = std::max<float>(aabbMax.z, vertex.Position.z);

			if (aiMesh->HasNormals())
			{
				vertex.Normal = Math::Vector3 { aiMesh->mNormals[i].x, aiMesh->mNormals[i].y, aiMesh->mNormals[i].z };
			}
				
			if (aiMesh->HasTangentsAndBitangents())
			{
				vertex.Tangent = Math::Vector3 { aiMesh->mTangents[i].x, aiMesh->mTangents[i].y, aiMesh->mTangents[i].z };
				vertex.Binormal = Math::Vector3 { aiMesh->mBitangents[i].x, aiMesh->mBitangents[i].y, aiMesh->mBitangents[i].z };
			}

			if (aiMesh->HasTextureCoords(0))
			{
				vertex.Texcoord = Math::Vector3 { aiMesh->mTextureCoords[0][i].x, aiMesh->mTextureCoords[0][i].y, aiMesh->mTextureCoords[0][i].z };
			}
		}

		/*uint32_t colorChannelCount = aiMesh->GetNumColorChannels();
		mesh->VertexColors.reserve(colorChannelCount);
		for (uint32_t i = 0; i < colorChannelCount; i++)
		{
			std::vector<Math::Vector4> vertexColors;
			vertexColors.reserve(aiMesh->mNumVertices);
			aiColor4D* aiVertexColors = aiMesh->mColors[i];
			for (uint32_t j = 0; j < aiMesh->mNumVertices; j++)
			{
				vertexColors.emplace_back(reinterpret_cast<const float*>(&aiVertexColors[j]));
			}
			mesh->VertexColors.push_back(std::move(vertexColors));
		}*/

		if (aiMesh->HasFaces())
		{
			for (uint32_t i = 0; i < aiMesh->mNumFaces; i++)
			{
				BR_ASSERT(aiMesh->mFaces[i].mNumIndices == 3, "Must have 3 indices!");

				uint32_t index0 = aiMesh->mFaces[i].mIndices[0];
				uint32_t index1 = aiMesh->mFaces[i].mIndices[1];
				uint32_t index2 = aiMesh->mFaces[i].mIndices[2];

				indices.push_back(index0);
				indices.push_back(index1);
				indices.push_back(index2);
			}
		}

		Math::BoundingBox aabb;
		aabb.Center = (aabbMax + aabbMin) * 0.5f;
		aabb.Extents = (aabbMax - aabbMin) * 0.5f;

		auto mesh = std::make_shared<Mesh>(Berta::StringUtils::UTF8ToWide(aiMesh->mName.C_Str()), baseVertex, baseIndex, aiMesh->mNumVertices, aiMesh->mNumFaces * 3, aiMesh->mMaterialIndex, Math::Matrix::Identity, Math::Matrix::Identity, aabb);

		baseVertex += aiMesh->mNumVertices;
		baseIndex += aiMesh->mNumFaces * 3;

		meshes.emplace_back(mesh);
	}

	void ModelImporter::ProcessNode(aiNode* aiNode, uint32_t nodeIndex, std::vector<ModelNode>& modelNodes, std::vector<std::shared_ptr<Mesh>>& meshes, const Math::Matrix& parentTransform)
	{
		auto& node = modelNodes[nodeIndex];
		node.Name = Berta::StringUtils::UTF8ToWide(aiNode->mName.C_Str());
		node.LocalTransform = ToMatrix(aiNode->mTransformation);

		Math::Matrix transform = parentTransform * node.LocalTransform;
		for (uint32_t i = 0; i < aiNode->mNumMeshes; i++)
		{
			uint32_t submeshIndex = aiNode->mMeshes[i];
			auto& submesh = meshes[submeshIndex];
			submesh->SetNodeName(Berta::StringUtils::UTF8ToWide(aiNode->mName.C_Str()));
			submesh->SetTransform(transform);
			submesh->SetLocalTransform(node.LocalTransform);

			node.Meshes.push_back(submeshIndex);
		}

		uint32_t parentNodeIndex = static_cast<uint32_t>(modelNodes.size()) - 1;
		node.Children.resize(aiNode->mNumChildren);
		for (uint32_t i = 0; i < aiNode->mNumChildren; i++)
		{
			auto& child = modelNodes.emplace_back();

			uint32_t childIndex = static_cast<uint32_t>(modelNodes.size()) - 1;
			child.Parent = parentNodeIndex;
			modelNodes[nodeIndex].Children[i] = childIndex;
			ProcessNode(aiNode->mChildren[i], childIndex, modelNodes, meshes, transform);
		}
	}

	void ModelImporter::ProcessMaterials(const aiScene* aiScene, const std::wstring& directory, std::vector<std::shared_ptr<Material>>& materials, AssetImporterContext& context)
	{
		std::unordered_map<std::string, uint32_t> nameOccurrences;
		
		for (uint32_t i = 0; i < aiScene->mNumMaterials; i++)
		{
			aiMaterial* aiMaterial = aiScene->mMaterials[i];
			auto materialContent = std::make_shared<Material>();

			aiString name;
			aiMaterial->Get(AI_MATKEY_NAME, name);
			materialContent->Name = name.C_Str();

			ProcessTexturesForMaterial(*materialContent, aiMaterial, directory, context);

			// Clave estable y sin colisiones si Assimp devuelve nombres vacíos o repetidos
			std::string baseName = materialContent->Name.empty()
				? ("material_" + std::to_string(i))
				: AssetRegistry::NormalizeSubAssetKey(materialContent->Name);
			
			const uint32_t occurrence = nameOccurrences[baseName]++;
			const std::string subAssetKey = (occurrence == 0)
				? ("mat:" + baseName)
				: ("mat:" + baseName + "#" + std::to_string(occurrence));

			context.RegisterSubAsset(subAssetKey, materialContent);
			materials.emplace_back(std::move(materialContent));
		}
	}

	void ModelImporter::ProcessTexturesForMaterial(Material& materialContentItem, aiMaterial* aiMaterial, const std::wstring& directory, AssetImporterContext& context)
	{
		auto ImportTextureType = [&](aiTextureType type) -> AssetHandle 
		{
			if (aiMaterial->GetTextureCount(type) == 0)
			{
				return 0;
			}

			aiString textureRelativePath;
			if (aiMaterial->GetTexture(type, 0, &textureRelativePath) == AI_SUCCESS)
			{
				std::filesystem::path filenameTexture(directory);
				filenameTexture /= textureRelativePath.C_Str();

				if (std::filesystem::exists(filenameTexture))
				{
					// Importa el asset y devuelve el Handle
					return context.ImportAsset(filenameTexture);
				}
			}
			return 0;
		};
		
		// 1. Extraer Texturas PBR
		// Primero intentamos BaseColor (PBR), si no, caemos a Diffuse clásico
		materialContentItem.AlbedoMap = ImportTextureType(aiTextureType_BASE_COLOR);
		if (materialContentItem.AlbedoMap == 0)
		{
			materialContentItem.AlbedoMap = ImportTextureType(aiTextureType_DIFFUSE);
		}

		// Normal Map
		materialContentItem.NormalMap = ImportTextureType(aiTextureType_NORMALS);

		// Metallic / Roughness (Si usas un workflow combinado ej. GLTF)
		// GLTF suele guardarlo como UNKNOWN o SHININESS en viejas versiones de Assimp.
		materialContentItem.MetallicRoughnessMap = ImportTextureType(aiTextureType_UNKNOWN); 

		// 2. Extraer Valores Escalares PBR (Colors)
		aiColor4D color;
		if (aiMaterial->Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS)
		{
			materialContentItem.AlbedoTint = Math::Vector4(color.r, color.g, color.b, color.a);
		}
		
		//materialContentItem.AlbedoTint = Math::Vector4(1, 1, 1, 1);
		
		float metallic = 0.0f;
		if (aiMaterial->Get(AI_MATKEY_METALLIC_FACTOR, metallic) == AI_SUCCESS)
		{
			materialContentItem.MetallicFactor = metallic;
		}

		float roughness = 0.5f;
		if (aiMaterial->Get(AI_MATKEY_ROUGHNESS_FACTOR, roughness) == AI_SUCCESS)
		{
			materialContentItem.RoughnessFactor = roughness;
		}
	}

	void ModelImporter::ProcessLights(const aiScene* aiScene, std::vector<ModelLight>& outLights)
	{
		if (!aiScene->HasLights())
		{
			return;
		}
		
		for (uint32_t i = 0; i < aiScene->mNumLights; i++)
		{
			aiLight* aiLight = aiScene->mLights[i];
			
			if (aiLight->mType == aiLightSource_DIRECTIONAL)
			{
				auto& newLight = outLights.emplace_back();
				newLight.LightType = ModelLightType::DirectionalLight;
				newLight.NodeName = Berta::StringUtils::UTF8ToWide(aiLight->mName.C_Str());
				
				// Assimp a veces premultiplica la intensidad en el color difuso. 
				// Separamos la intensidad normalizando el color.
				Math::Vector3 rawColor(aiLight->mColorDiffuse.r, aiLight->mColorDiffuse.g, aiLight->mColorDiffuse.b);
            
				newLight.Intensity = rawColor.Length();
				if (newLight.Intensity > 0.0001f)
				{
					rawColor.Normalize();
				}
				newLight.Color = rawColor;

				Math::Vector3 localDirection(aiLight->mDirection.x, aiLight->mDirection.y, aiLight->mDirection.z);
            
				aiNode* lightNode = aiScene->mRootNode->FindNode(aiLight->mName);
				Math::Matrix globalTransform = Math::Matrix::Identity;
            
				if (lightNode)
				{
					Math::Matrix localTransform = ToMatrix(lightNode->mTransformation);

					DirectX::XMVECTOR scale;
					DirectX::XMVECTOR rotation;
					DirectX::XMVECTOR translation;
            
					DirectX::XMMatrixDecompose(&scale, &rotation, &translation, localTransform);

					newLight.LocalPosition = translation;
					newLight.LocalRotation = rotation;
				}
				else
				{
					// Fallback de seguridad por si el exportador (ej. Blender/Maya) rompió el enlace del nodo
					newLight.LocalPosition = Math::Vector3 { aiLight->mPosition.x, aiLight->mPosition.y, aiLight->mPosition.z };
					newLight.LocalRotation = Math::Quaternion::Identity; 
				}
			}
			else if (aiLight->mType == aiLightSource_POINT)
			{
			}
			else if (aiLight->mType == aiLightSource_SPOT)
			{
			}
		}
	}

	Math::Matrix ModelImporter::ToMatrix(const aiMatrix4x4& aiMatrix)
	{
		Math::Matrix transform;
		transform._11 = aiMatrix.a1;
		transform._12 = aiMatrix.b1;
		transform._13 = aiMatrix.c1;
		transform._14 = aiMatrix.d1;

		transform._21 = aiMatrix.a2;
		transform._22 = aiMatrix.b2;
		transform._23 = aiMatrix.c2;
		transform._24 = aiMatrix.d2;

		transform._31 = aiMatrix.a3;
		transform._32 = aiMatrix.b3;
		transform._33 = aiMatrix.c3;
		transform._34 = aiMatrix.d3;

		transform._41 = aiMatrix.a4;
		transform._42 = aiMatrix.b4;
		transform._43 = aiMatrix.c4;
		transform._44 = aiMatrix.d4;

		return transform;
	}
}