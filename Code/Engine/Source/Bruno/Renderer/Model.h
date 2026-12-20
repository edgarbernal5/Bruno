#pragma once

#include "Bruno/Core/RTTI.h"
#include "Bruno/Content/Asset.h"
#include "Bruno/Platform/DirectX/IndexBuffer.h"
#include "Bruno/Platform/DirectX/VertexBuffer.h"
#include "Bruno/Math/Math.h"

#include <string>
#include <map>
#include <Bruno/Content/AssetTypes.h>

namespace Bruno
{
	class Mesh;
	class Material;
	class Texture;

	struct ModelVertex
	{
		Math::Vector3 Position;
		Math::Vector3 Normal;
		Math::Vector3 Tangent;
		Math::Vector3 Binormal;
		Math::Vector3 Texcoord;
	};

	struct ModelNode
	{
		static constexpr uint32_t NullNode = 0xFFFFFFFF;
		uint32_t Parent = NullNode;
		std::vector<uint32_t> Children;
		std::vector<uint32_t> Meshes;

		std::wstring Name;
		Math::Matrix LocalTransform;

		inline bool IsRoot() const { return Parent == NullNode; }
	};

	enum class TextureSemantic : uint8_t
	{
		Unknown = 0,
		DiffuseMap,
		NormalMap
	};

	enum class PropertySemantic : uint8_t
	{
		Unknown = 0,
		DiffuseColor
	};
	
	enum class ModelLightType : uint8_t
	{
		DirectionalLight,
		SpotLight,
		PointLight,
	};
	
	struct ModelLight
	{
		ModelLightType LightType { ModelLightType::DirectionalLight };
		Math::Vector3 Color{ 1.0f, 1.0f, 1.0f };
		float Intensity{ 1.0f };
		Math::Vector3 Direction{ 0.0f, -1.0f, 0.0f };
		
		float Radius{ 10.0f };
		float InnerAngle{ 15.0f };
		float OuterAngle{ 45.0f };
		
		std::wstring NodeName;
		Math::Vector3 LocalPosition;
		Math::Quaternion LocalRotation;
	};

	class ModelMaterial : public RTTI
	{
	public:
		BR_RTTI_DECLARATION(ModelMaterial, RTTI);

	public:
		std::string Name;
		std::map<TextureSemantic, std::string> TexturesBySemantic;
		std::map<PropertySemantic, std::string> Properties;
		std::map<std::string, AssetHandle> TexturesByName;
	};

	class Model : public Asset
	{
		BR_RTTI_DECLARATION(Model, Asset);

	public:
		Model(std::vector<ModelVertex>&& vertices, std::vector<uint32_t>&& indices, std::vector<std::shared_ptr<Material>>&& materials, std::vector<std::shared_ptr<Mesh>>&& meshes, std::vector<ModelNode>&& modelNodes, std::vector<ModelLight>&& modelLights, const Math::BoundingBox& modelAABB);

		AssetType GetAssetType() const override { return AssetType::Model; }

		const std::shared_ptr<IndexBuffer>& GetIndexBuffer() const { return m_indexBuffer; }
		const std::shared_ptr<VertexBuffer>& GetVertexBuffer() const { return m_vertexBuffer; }

		void SetIndexBuffer(const std::shared_ptr<IndexBuffer>& buffer);
		void SetVertexBuffer(const std::shared_ptr<VertexBuffer>& buffer);

		const std::vector<std::shared_ptr<Mesh>>& GetMeshes() const { return m_meshes; }
		std::shared_ptr<Material>& GetMaterial(uint32_t materialIndex);
		const std::vector<std::shared_ptr<Material>>& GetMaterials() const { return m_materials; }
		const std::vector<ModelLight>& GetLights() const { return m_modelLights; }

		const ModelNode& GetRootNode() const { return m_modelNodes[0]; }
		const std::vector<ModelNode>& GetNodes() const { return m_modelNodes; }
		const Math::BoundingBox& GetBoundingBox() const { return m_modelAABB; }
		
		const std::wstring& GetName() const { return m_name; }
		void SetName(const std::wstring& name) { m_name = name; }
		
		[[nodiscard]] const std::vector<ModelVertex>& GetVertices() const { return m_vertices; }
		[[nodiscard]] const std::vector<uint32_t>& GetIndices() const { return m_indices; }
		[[nodiscard]] uint32_t GetIndexElementSizeBytes() const { return sizeof(uint32_t); } // O según formato del IB
		
	private:
		std::vector<std::shared_ptr<Material>> m_materials;
		std::vector<std::shared_ptr<Mesh>> m_meshes;
		std::vector<ModelVertex> m_vertices;
		std::vector<uint32_t> m_indices;
		std::vector<ModelNode> m_modelNodes;
		std::vector<ModelLight> m_modelLights;

		std::shared_ptr<VertexBuffer> m_vertexBuffer;
		std::shared_ptr<IndexBuffer> m_indexBuffer;
		Math::BoundingBox m_modelAABB;
		std::wstring m_name;
	};

	class Mesh
	{
	public:
		Mesh() = default;
		Mesh(Mesh&&) = default;
		Mesh(const std::wstring& name, uint32_t baseVertex, uint32_t baseIndex, uint32_t vertexCount, uint32_t indexCount, uint32_t materialIndex, 
			const Math::Matrix& transform, const Math::Matrix& localTransform, const Math::BoundingBox& bbox);
		
		uint32_t GetBaseVertex() const { return m_baseVertex; }
		uint32_t GetBaseIndex() const { return m_baseIndex; }
		uint32_t GetIndexCount() const { return m_indexCount; }
		uint32_t GetVertexCount() const { return m_vertexCount; }
		uint32_t GetMaterialIndex() const { return m_materialIndex; }
		const Math::BoundingBox& GetBoundingBox() const { return m_bBox; }
		const Math::Matrix& GetTransform() const { return m_transform; }
		
		void SetNodeName(const std::wstring& nodename) { m_nodeName = nodename; }
		void SetTransform(const Math::Matrix& transform) { m_transform = transform; }
		void SetLocalTransform(const Math::Matrix& transform) { m_localTransform = transform; }
		void SetBoundingBox(const Math::BoundingBox& box) { m_bBox = box; }
		
		Mesh& operator=(Mesh&&) = default;
	private:
		std::wstring m_meshName;
		std::wstring m_nodeName;
		Math::Matrix m_transform;
		Math::Matrix m_localTransform;
		uint32_t m_baseVertex;
		uint32_t m_baseIndex;
		uint32_t m_materialIndex;
		uint32_t m_indexCount;
		uint32_t m_vertexCount;
		Math::BoundingBox m_bBox;
	};
}
