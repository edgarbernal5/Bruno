#include "brepch.h"
#include "SceneDocument.h"

#include <Bruno/Scene/Scene.h>

#include "EditorCameraController.h"
#include "SelectionService.h"
#include "Bruno/Renderer/SceneRenderer.h"
#include "Bruno/Scene/Systems/CullingSystem.h"
#include "Content/EditorAssetManager.h"
#include "Gizmos/GizmoService.h"
#include "Bruno/Platform/DirectX/Shader.h"
#include "Bruno/Renderer/Shadows/ShadowSystem.h"

namespace Bruno
{
	SceneDocument::SceneDocument(std::shared_ptr<Scene> scene, EditorAssetManager* assetManager) :
		m_scene(scene),
		m_assetManager(assetManager)
	{
		BR_ASSERT(m_assetManager != nullptr, "SceneDocument requiere un EditorAssetManager válido.");
		
		InitializeCamera();
		InitializeGizmoService();
		InitializeSceneRenderer();
		
		m_selectionChangedHandleId = m_selectionService->SelectionChanged.connect([&](const std::vector<UUID>& selection)
		{
			Math::Matrix gizmoWorld;
			Math::Vector3 gizmoPivot;
			bool gizmoActive = m_selectionService->GetGizmoTransform(gizmoWorld, gizmoPivot);
			if (gizmoActive)
			{
				m_gizmoService->SetGizmoPosition(gizmoPivot);
				m_gizmoService->SetGizmoWorldMatrix(gizmoWorld);
			}
			m_gizmoService->SetActive(gizmoActive);
			
			SelectionChanged.emit(selection);
		});
	}

	SceneDocument::~SceneDocument()
	{
		if (m_selectionService && m_selectionChangedHandleId != 0)
		{
			m_selectionService->SelectionChanged.disconnect(m_selectionChangedHandleId);
			m_selectionChangedHandleId = 0;
		}
	}

	void SceneDocument::NewScene(const std::wstring& sceneName)
	{
		auto freshScene = std::make_shared<Scene>(sceneName);
		SetActiveScene(std::move(freshScene), {});
		SetDirtyState(false);
	}

	bool SceneDocument::Open(const std::wstring& scenePathInAssets)
	{
		if (!m_assetManager)
		{
			return false;
		}

		std::vector<AssetHandle> loadedShaders;
		auto loadedScene = m_assetManager->LoadSceneFromDisk(scenePathInAssets, &loadedShaders);
		if (!loadedScene)
		{
			return false;
		}

		if (!loadedShaders.empty())
		{
			m_pipelineShaderHandles = std::move(loadedShaders);
		}

		std::filesystem::path relativePath;
		if (const AssetMetadata* meta = m_assetManager->GetRegistry().GetMetadata(loadedScene->GetHandle()))
		{
			relativePath = meta->FilePath;
		}
		else
		{
			relativePath = scenePathInAssets;
		}

		SetActiveScene(std::move(loadedScene), std::move(relativePath));
		SetDirtyState(false);
		return true;
	}

	bool SceneDocument::Save()
	{
		if (!m_assetManager || !m_scene)
		{
			return false;
		}

		// Si la escena nunca se ha guardado en disco, la UI debe invocar SaveAs(ruta)
		if (m_scene->GetHandle() == 0 && m_assetPath.empty())
		{
			return false;
		}

		if (!m_assetManager->SaveSceneToDisk(*m_scene, m_pipelineShaderHandles, m_assetPath))
		{
			return false;
		}

		if (const AssetMetadata* meta = m_assetManager->GetRegistry().GetMetadata(m_scene->GetHandle()))
		{
			m_assetPath = meta->FilePath;
		}

		SetDirtyState(false);
		return true;
	}

	bool SceneDocument::SaveAs(const std::wstring& targetPathInAssets)
	{
		if (!m_assetManager || !m_scene || targetPathInAssets.empty())
		{
			return false;
		}

		// Forzamos la creación de un nuevo handle si se guarda bajo otra ruta
		const std::filesystem::path normalizedTarget = m_assetManager->NormalizeToAssetsRelativePath(targetPathInAssets);
		if (normalizedTarget.empty())
		{
			return false;
		}

		if (normalizedTarget != m_assetPath)
		{
			m_scene->SetHandle(0);
		}

		if (!m_assetManager->SaveSceneToDisk(*m_scene, m_pipelineShaderHandles, normalizedTarget))
		{
			return false;
		}

		m_assetPath = normalizedTarget;
		SetDirtyState(false);
		return true;
	}

	bool SceneDocument::ExportToPak(const std::wstring& outputPakPath) const
	{
		if (!m_assetManager || !m_scene)
		{
			return false;
		}

		const AssetHandle exportHandle = (m_scene->GetHandle() != 0)
			? m_scene->GetHandle()
			: static_cast<AssetHandle>(UUID{});

		return m_assetManager->ExportSceneToPak(
			*m_scene,
			exportHandle,
			m_pipelineShaderHandles,
			outputPakPath);
	}

	void SceneDocument::InstantiateModel(std::shared_ptr<Model> model)
	{
		if (!model || !m_scene)
		{
			return;
		}
		
		Entity rootEntity = m_scene->InstantiateModel(model);
		m_sceneRenderer->InitEntitiesForRender();
		
		MarkDirty();
		HierarchyChanged.emit(rootEntity, ActionMode::Add);
	}

	void SceneDocument::UpdateSelection()
	{
		auto& selection = m_selectionService->GetSelections();
		Math::Matrix gizmoWorld;
		Math::Vector3 gizmoPivot;
		bool gizmoActive = m_selectionService->GetGizmoTransform(gizmoWorld, gizmoPivot);
		if (gizmoActive)
		{
			m_gizmoService->SetGizmoPosition(gizmoPivot);
			m_gizmoService->SetGizmoWorldMatrix(gizmoWorld);
		}
		m_gizmoService->SetActive(gizmoActive);
		
		SelectionChanged.emit(selection);
	}

	void SceneDocument::MarkDirty()
	{
		SetDirtyState(true);
	}

	void SceneDocument::SetPipelineShaderHandles(std::vector<AssetHandle> shaderHandles)
	{
		m_pipelineShaderHandles = std::move(shaderHandles);
	}

	void SceneDocument::InitializeCamera()
	{
		m_camera.LookAt(Math::Vector3(0, 0, -25), Math::Vector3(0, 0, 0), Math::Vector3(0, 1, 0));
		m_camera.SetLens(Math::ConvertToRadians(45.0f), Math::Viewport(0, 0, 1, 1), 1.0f, 1000.0f);
	}

	void SceneDocument::InitializeGizmoService()
	{
		auto device = Graphics::GetDevice();
		m_selectionService = std::make_shared<SelectionService>(m_scene, m_assetManager);
		
		m_gizmoService = std::make_shared<GizmoService>(device, m_camera);
		m_gizmoService->Initialize();
		m_gizmoService->SetTranslationCallback([&](const Math::Vector3& newPosition)
		{
			bool anyModified = false;
			for (auto& uuid : m_selectionService->GetSelections())
			{
				Entity entity = m_scene->GetEntityWithUUID(uuid);
				if (!entity || !entity.HasComponent<TransformComponent>())
				{
					continue;
				}
				
				// Usamos 'patch' para que EnTT dispare el evento 'on_update<TransformComponent>'
				entity.Patch<TransformComponent>([this, entity, &newPosition](auto& transform) 
				{
					Math::Matrix parentWorldMatrix = Math::Matrix::Identity;
		            
					if (Entity parent = entity.GetParent())
					{
						parentWorldMatrix = m_scene->GetWorldSpaceMatrix(parent);
					}
		            
					Math::Matrix inverseTransform;
					parentWorldMatrix.Invert(inverseTransform);
		            
					// Transform (Punto) aplica rotación, escala y traslación inversa
					// Esto convierte perfectamente la coordenada absoluta 'newPosition' al espacio local
					transform.Position = Math::Vector3::Transform(newPosition, inverseTransform);
					
					// Marcamos el transform como sucio para que el TransformSystem 
					// recalcule las matrices World/Local de esta entidad y de TODOS sus hijos en el próximo frame.
					transform.IsDirty = true;
				});
				anyModified = true;
			}
			
			if (anyModified)
			{
				MarkDirty();
			}
		});
		m_gizmoService->SetRotationCallback([&](const Math::Quaternion& delta)
		{
			bool anyModified = false;
			for (auto& uuid : m_selectionService->GetSelections())
			{
				Entity entity = m_scene->GetEntityWithUUID(uuid);
				if (!entity || !entity.HasComponent<TransformComponent>())
				{
					continue;
				}
				
				entity.Patch<TransformComponent>([this, entity, &delta](auto& transform) 
				{
					Math::Matrix parentWorldMatrix = Math::Matrix::Identity;
					Entity parent = entity.GetParent();
					if (parent)
					{
						parentWorldMatrix = m_scene->GetWorldSpaceMatrix(parent);
					}

					// Extraemos solo la rotación del padre en espacio de mundo
					Math::Vector3 dummyScale, dummyPos;
					Math::Quaternion parentRot;
					parentWorldMatrix.Decompose(dummyScale, parentRot, dummyPos);

					Math::Quaternion invParentRot;
					parentRot.Inverse(invParentRot);

					// Matemáticas de Jerarquía DX12
					// 1. Llevamos la rotación local al Mundo: (transform.Rotation * parentRot)
					// 2. Le sumamos el delta del ratón: (* delta)
					// 3. Lo devolvemos al espacio Local: (* invParentRot)
					transform.Rotation = transform.Rotation * parentRot * delta * invParentRot;
					transform.Rotation.Normalize(); // Previene degradación de precisión flotante
					
					transform.IsDirty = true;
				});
				anyModified = true;
			}

			if (anyModified)
			{
				MarkDirty();
			}
		});
		
		m_gizmoService->SetScaleCallback([&](const Math::Vector3& delta, bool isUniform)
		{
			const Math::Vector3 newDelta = delta * 0.1f;
			bool anyModified = false;

			for (auto& uuid : m_selectionService->GetSelections())
			{
				Entity entity = m_scene->GetEntityWithUUID(uuid);
				if (!entity || !entity.HasComponent<TransformComponent>()) 
				{
					continue;
				}

				entity.Patch<TransformComponent>([newDelta, isUniform](auto& transform) 
				{
					Math::Vector3 newScale = transform.Scale;

					if (isUniform)
					{
						float uniformDelta = 1.0f + (newDelta.x + newDelta.y + newDelta.z) / 3.0f;
						newScale *= uniformDelta;
					}
					else
					{
						newScale += newDelta;
					}

					// Validación simple de límites (evita escalas invertidas o colapso a 0)
					if (newScale.x > 0.001f && newScale.y > 0.001f && newScale.z > 0.001f)
					{
						transform.Scale = newScale;
						transform.IsDirty = true;
					}
				});
				anyModified = true;
			}

			if (anyModified)
			{
				MarkDirty();
			}
		});
		
		m_cameraController = std::make_shared<EditorCameraController>(m_camera, m_scene.get(), m_selectionService.get());
	}

	void SceneDocument::InitializeSceneRenderer()
	{
		m_shadowSystem = std::make_shared<ShadowSystem>(m_camera, m_scene);
		m_cullingSystem = std::make_shared<CullingSystem>(m_camera, m_scene, m_shadowSystem);
		m_sceneRenderer = std::make_shared<SceneRenderer>(m_scene, m_cullingSystem, m_assetManager, &m_shadowProperties);
	}

	void SceneDocument::SetDirtyState(bool dirty)
	{
		if (m_isDirty == dirty)
		{
			return;
		}

		m_isDirty = dirty;
		DirtyStateChanged.emit(m_isDirty);
	}
}
