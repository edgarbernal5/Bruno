#include "brpch.h"
#include "ForwardRenderer.h"

#include "Bruno/Content/AssetManager.h"
#include "Bruno/Platform/DirectX/GraphicsDevice.h"
#include "Bruno/Platform/DirectX/GraphicsPipelineState.h"
#include "Bruno/Platform/DirectX/Profiler.h"
#include "Bruno/Platform/DirectX/RootSignature.h"
#include "Bruno/Platform/DirectX/VertexTypes.h"
#include "Bruno/Renderer/Materials/MaterialManager.h"
#include "Bruno/Renderer/Model.h"
#include "Bruno/Renderer/PSOCache.h"
#include "Bruno/Renderer/RootSignatureLibrary.h"
#include "Bruno/Renderer/Shadows/EnumTypes.h"
#include "Bruno/Renderer/Shadows/ShadowMapArray.h"
#include "Bruno/Renderer/Shadows/ShadowSystem.h"
#include "Bruno/Scene/Components.h"
#include "Bruno/Scene/Scene.h"
#include "Bruno/Scene/Systems/CullingSystem.h"

namespace Bruno
{
    ForwardRenderer::ForwardRenderer(GraphicsDevice* device, std::shared_ptr<Scene> scene, std::shared_ptr<MaterialManager> materialManager, std::shared_ptr<ShadowMapArray> shadowMapArray, AbstractAssetManager* assetManager, ShadowProperties* shadowProperties) :
        m_scene(scene),
		m_materialManager(materialManager),
		m_shadowMapArray(shadowMapArray),
		m_assetManager(assetManager),
		m_shadowProperties(shadowProperties)
    {
    	static_assert(offsetof(ForwardLightingBuffer, LightSpaceMatrices) == 848, "Error de alineación en el Constant Buffer");
    	
    	InitializeForwardRootSignature(device);
    	InitializeForwardPSO(device);
    	
    	m_globalSrvHeap = &device->GetSRVDescriptorAllocator();
    }

    void ForwardRenderer::Render(GraphicsContext* graphicsContext, Camera& camera, uint32_t frameIndex, const std::vector<CascadeData>& cascades, const FrameCullingResults& cullingData)
    {
    	graphicsContext->TransitionResource(m_shadowMapArray.get(), ResourceState::PixelShaderResource);
		auto& device = Graphics::GetDevice();
    	
		/*
		ID3D12GraphicsCommandList* cmdList = graphicsContext->GetNative();
		
		ScopedCpuTimer totalCpuTimer(&Profiler::Get().Stats.CpuTotalRenderTimeMs);
		{
			ScopedCpuTimer cullingTimer(&Profiler::Get().Stats.CpuCullingTimeMs);
			//m_frustumCulling->Update();
			ExecuteMassiveCulling(camera);
			Profiler::Get().Stats.TotalEntities = m_frustumCulling->GetTotalEntities();
			Profiler::Get().Stats.RenderedEntities = m_frustumCulling->GetTotalVisibleEntities();
		}*/
    	
    	if (m_lastShadowFilterQuality != m_shadowProperties->m_filterQuality)
    	{
    		InitializeForwardRootSignature(device);
    	}
    	
		auto& visibleEntities = cullingData.MainCamera;
		
		VertexBuffer* currentVB = nullptr;
		GraphicsPipelineState* currentPSO = nullptr;
		
		// 2. --- RENDERIZADO GPU ---
		//Profiler::Get().StartGpuTimer(cmdList);

		m_materialManager->UpdateGPUBuffer(*graphicsContext);
		
		graphicsContext->SetPipelineState(m_forwardPSO.get());
		graphicsContext->SetRootSignature(m_forwardRootSig.get());
		
		ForwardLightingBuffer lightData = {};
		lightData.CameraPosition = camera.GetPosition();

    	// EXTRAER VECTOR FORWARD DE LA CÁMARA
    	Math::Vector3 camForward = camera.GetViewInverse().Forward();
    	camForward.Normalize();
    	lightData.CameraForward = camForward;
    	
		// 1. Luz Ambiental Fuerte para forzar visibilidad
		lightData.GlobalAmbientColor = Math::Vector3(0.15f, 0.15f, 0.15f); 
    	lightData.NumCascades = m_shadowMapArray->GetNumCascades(); // ej. 4
    	lightData.FilterQuality = static_cast<uint32_t>(m_shadowProperties->m_filterQuality);
    	lightData.ShadowLightSize = m_shadowProperties->m_ShadowLightSize;
    	lightData.ShadowMapResolution = static_cast<float>(m_shadowProperties->m_resolution);
    	
		auto entitiesLightsGroup = m_scene->GetAllEntitiesWith<TransformComponent, DirectionalLightComponent>();
		for (auto lightEntity : entitiesLightsGroup)
		{
			auto [transformComponent, directionalLight] = entitiesLightsGroup.get<TransformComponent, DirectionalLightComponent>(lightEntity);
			
			lightData.Sun.Direction = directionalLight.WorldDirection;
			lightData.Sun.Intensity = directionalLight.Intensity;
			lightData.Sun.Color = directionalLight.Color;
			
			m_directionalLightDir = directionalLight.WorldDirection;
			float splitsDistances[4];
			for (uint32_t i = 0; i < lightData.NumCascades; i++)
			{
				lightData.LightSpaceMatrices[i] = cascades[i].LightViewProj.Transpose();
				splitsDistances[i] = cascades[i].SplitDistance;
			}
			lightData.CascadeSplits = Math::Vector4(
				splitsDistances[0], 
				splitsDistances[1], 
				splitsDistances[2], 
				splitsDistances[3]
			);
			break;
		}
		lightData.ActivePointLightCount = 0;
    	auto pointView = m_scene->GetAllEntitiesWith<TransformComponent, PointLightComponent>();
    	for (auto entity : pointView)
    	{
    		if (lightData.ActivePointLightCount >= 8)
    		{
    			break;
    		}
    		
    		const auto& [transform, light] = pointView.get<TransformComponent, PointLightComponent>(entity);
    		if (light.Intensity <= 0.0f || light.Radius <= 0.0f)
    		{
    			continue;
    		}

    		Math::Vector3 lightPos = transform.WorldTransform.Translation();
    		
    		auto& inst = lightData.PointLights[lightData.ActivePointLightCount];
    		
    		inst.Position     = lightPos;
    		inst.Radius       = light.Radius;
    		inst.Color        = light.Color;
    		inst.Intensity    = light.Intensity;

    		lightData.ActivePointLightCount++;
    	}
    	
		lightData.ActiveSpotLightCount = 0;
    	auto spotView = m_scene->GetAllEntitiesWith<TransformComponent, SpotLightComponent>();
    	for (auto entity : spotView)
    	{
    		if (lightData.ActiveSpotLightCount >= 8)
    		{
    			break;
    		}
    		
    		const auto& [transform, light] = spotView.get<TransformComponent, SpotLightComponent>(entity);
    		if (light.Intensity <= 0.0f || light.Range <= 0.0f)
    		{
    			continue;
    		}

    		Math::Vector3 lightPos = transform.WorldTransform.Translation();
    		Math::Vector3 lightDir = transform.WorldTransform.Forward();
    		lightDir.Normalize();

    		float outerRadius = light.Range * std::tan(light.OuterCutoffAngle);
    		Math::Matrix scaleMat = Math::Matrix::CreateScale(outerRadius, outerRadius, light.Range);
    		Math::Matrix rotTrans = transform.WorldTransform;
    		rotTrans.Translation(lightPos);

    		auto& inst = lightData.SpotLights[lightData.ActiveSpotLightCount];
    		//inst.World        = (scaleMat * rotTrans).Transpose();
    		inst.Position     = lightPos;
    		inst.Radius       = light.Range;
    		inst.Color        = light.Color;
    		inst.Intensity    = 1.0f;
    		inst.Direction    = lightDir;
    		inst.InnerConeCos = std::cos(Math::ConvertToRadians(light.InnerCutoffAngle));
    		inst.OuterConeCos = std::cos(Math::ConvertToRadians(light.OuterCutoffAngle));
    		
    		lightData.ActiveSpotLightCount++;
    	}
    	for (uint32_t i = 0; i < lightData.NumCascades; ++i)
    	{
    		//lightData.CascadeTexelBias.x[i] = cascades[i].TexelDepthBias;
    	}
		m_forwardLightsCB.Update(*graphicsContext, lightData);
		
    	graphicsContext->SetDescriptorHeaps({ m_globalSrvHeap });
    	
		// Setear Luces en el Índice 2 (b2)
		graphicsContext->SetConstantBuffer(2, m_forwardLightsCB);
		
		// Vincular el StructuredBuffer de Materiales a 't0' (Índice 3) usando su Allocation específica
		graphicsContext->SetDescriptorTable(3, m_materialManager->GetSRVAllocation());
		graphicsContext->SetDescriptorTable(4, device->GetSRVDescriptorAllocator());
		
    	// Bindear la textura Array de sombras y el Sampler de comparación
    	graphicsContext->SetDescriptorTable(5, m_shadowMapArray->GetSVRAllocation());
    	
		for (auto entt : visibleEntities)
		{
			Entity entity { entt, m_scene.get()};
			const auto& modelComponent = entity.GetComponent<ModelComponent>();
			const auto& transformComponent = entity.GetComponent<TransformComponent>();
			
			if (modelComponent.RuntimeMaterialIndex == INVALID_TEXTURE_INDEX)
			{
				continue;
			}
			
			auto model = m_assetManager->GetAsset<Model>(modelComponent.ModelHandle);
			uint32_t meshIndex = modelComponent.MeshIndex;
			auto& meshes = model->GetMeshes();
			auto& mesh = meshes[meshIndex];
			
			auto& indexBuffer = model->GetIndexBuffer();
			auto& vertexBuffer = model->GetVertexBuffer();
			if (currentVB != vertexBuffer.get())
			{
				graphicsContext->SetVertexBuffer(0, vertexBuffer.get());
				graphicsContext->SetIndexBuffer(indexBuffer.get());
				currentVB = vertexBuffer.get();
			}
			// Preparar las transformaciones (b0)
			const Math::Matrix& world = transformComponent.WorldTransform;
			
			SceneObjectBuffer objConstants;
			objConstants.World = world.Transpose();
			objConstants.ViewProjection = camera.GetViewProjection().Transpose();
			
			// Alocar dinámicamente y bindear al Root Parameter 0 (b0)
			ConstantBuffer<SceneObjectBuffer> transformCB;
			transformCB.Update(*graphicsContext, objConstants);
			graphicsContext->SetConstantBuffer(0, transformCB);

			// Bindear el ID Bindless del material (b1)
			graphicsContext->SetPushConstant(1, modelComponent.RuntimeMaterialIndex, 0);
			
			graphicsContext->SetPrimitiveTopology(PrimitiveTopology::TriangleList);
			graphicsContext->DrawIndexedInstanced(mesh->GetIndexCount(),
			                                      1,
			                                      mesh->GetBaseIndex(),
			                                      mesh->GetBaseVertex(),
			                                      0);
			
			Profiler::Get().Stats.DrawCalls++;
			Profiler::Get().Stats.TriangleCount += (mesh->GetIndexCount() / 3);
		}
		
		//Profiler::Get().StopGpuTimer(cmdList);
		
		// Le ordenamos a la GPU copiar los tiempos al buffer leíble
		//Profiler::Get().ResolveGpuTimestamps(cmdList);
	}

    void ForwardRenderer::InitializeForwardRootSignature(GraphicsDevice* device)
    {
        auto prototypeSig = std::make_shared<RootSignature>(*device);

        // b0: Transformaciones. ¡Visible SOLO para el Vertex Shader recuperado!
        prototypeSig->AddConstantBufferView(0, 0, ShaderVisibility::Vertex);

        // b1: ID del Material Bindless.
        prototypeSig->AddConstants(1, 1, 0, ShaderVisibility::Pixel);

        // b2: Arreglo de Luces Fijas Y Posición de la Cámara (Datos de Iluminación).
        prototypeSig->AddConstantBufferView(2, 0, ShaderVisibility::Pixel);

        // t0: StructuredBuffer de Materiales (1 solo descriptor)
        prototypeSig->AddDescriptorTableSRV(1, 0, 0, ShaderVisibility::Pixel);

        // t1: Arreglo infinito de Texturas Bindless (-1 / UINT_MAX)
        prototypeSig->AddDescriptorTableSRV(UINT_MAX, 1, 0, ShaderVisibility::Pixel);
    	
    	// t0: Arreglo de shadow map, space = 1;
        prototypeSig->AddDescriptorTableSRV(1, 0, 1, ShaderVisibility::Pixel);

    	// s0: Sampler principal (Wrap, Anisotrópico, etc.)
    	prototypeSig->AddStaticSampler(
			0, 0, // s0, space 0
			TextureFilter::Anisotropic,
			TextureAddressMode::Wrap,
			ShaderVisibility::Pixel
		);
    	
    	if (m_shadowProperties->m_filterQuality == ShadowFilterQuality::None)
    	{
    		prototypeSig->AddStaticSampler(
				1, 0, // s1, space 0
				TextureFilter::Comparison_Point,
				TextureAddressMode::Clamp,       
				ShaderVisibility::Pixel,
				ComparisonFunc::LessEqual
			);
    	}
    	else
    	{
    		prototypeSig->AddStaticSampler(
				1, 0, // s1, space 0
				TextureFilter::Comparison_MinMag_Linear_MipPoint, // IMPORTANTE: Debe ser un filtro de comparación para PCF
				TextureAddressMode::Clamp,       // IMPORTANTE: Clamp o Border para que la sombra no se repita en los bordes
				ShaderVisibility::Pixel,
				ComparisonFunc::LessEqual
			);
    	}
    	m_lastShadowFilterQuality = m_shadowProperties->m_filterQuality;
    	
        m_forwardRootSig = RootSignatureLibrary::GetOrCreate(prototypeSig);
    }

    void ForwardRenderer::InitializeForwardPSO(GraphicsDevice* device)
    {
        GraphicsPipelineStateDesc psoDesc = {};
        
        psoDesc.RootSignature = m_forwardRootSig.get();
        psoDesc.InputLayout = VertexPositionNormalTexture::GetLayout();
		
        psoDesc.VertexShaderDesc = { L"engine/Shaders/ForwardOpaque.hlsl", L"VSMain", L"vs_6_0" };
        psoDesc.PixelShaderDesc = { L"engine/Shaders/ForwardOpaque.hlsl", L"PSMain", L"ps_6_0" };
		
        psoDesc.RasterizerDesc.CullMode = CullMode::Back;
        psoDesc.RasterizerDesc.FillMode = FillMode::Solid;
        psoDesc.RasterizerDesc.FrontCounterClockwise = true;
        
        psoDesc.Topology = PrimitiveTopology::TriangleList;
    
        // Formatos de Salida (DEBEN coincidir con tu SwapChain y DepthBuffer)
        psoDesc.NumRenderTargets = 1;
        psoDesc.RTVFormats[0] = TextureFormat::R8G8B8A8_Unorm;
        psoDesc.DSVFormat = TextureFormat::D24_Unorm_S8_Uint;
		
        m_forwardPSO = PSOCache::GetOrCreate(device, psoDesc);
    }
}
