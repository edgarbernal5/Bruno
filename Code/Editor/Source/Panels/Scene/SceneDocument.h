#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <Bruno/Core/Events/Event.h>

#include <Bruno/Renderer/Camera.h>
#include <Bruno/Core/UUID.h>

#include "Bruno/Content/Asset.h"
#include "Bruno/Renderer/Shadows/EnumTypes.h"

namespace Bruno
{
	class ShadowSystem;
	class Shader;
	class CullingSystem;
	class SceneRenderer;
	class Scene;
	class Entity;
	class Model;

	class SelectionService;
	class EditorAssetManager;
	class GizmoService;
	class EditorCameraController;

	enum class ActionMode
	{
		Add,
		Delete,
		Modify
	};

	class SceneDocument
	{
	public:
		SceneDocument(std::shared_ptr<Scene> scene, EditorAssetManager* assetManager);
		~SceneDocument();

		SceneDocument(const SceneDocument&) = delete;
		SceneDocument& operator=(const SceneDocument&) = delete;
		SceneDocument(SceneDocument&&) = delete;
		SceneDocument& operator=(SceneDocument&&) = delete;
		
		// --- Ciclo de vida de Documento (New -> Save -> Open -> ExportToPak) ---
		void NewScene(const std::wstring& sceneName = L"Untitled");
		bool Open(const std::wstring& scenePathInAssets);
		bool Save();
		bool SaveAs(const std::wstring& targetPathInAssets);
		bool ExportToPak(const std::wstring& outputPakPath) const;
		
		// --- Edición de Escena ---
		void InstantiateModel(std::shared_ptr<Model> model);
		void UpdateSelection();
		void MarkDirty();
		
		// --- Configuración de Shaders de Pipeline para Serialización / Bake ---
		void SetPipelineShaderHandles(std::vector<AssetHandle> shaderHandles);
		[[nodiscard]] std::span<const AssetHandle> GetPipelineShaderHandles() const { return m_pipelineShaderHandles; }

		// --- Estado del Documento ---
		[[nodiscard]] bool IsDirty() const { return m_isDirty; }
		[[nodiscard]] bool HasSavedPath() const { return !m_assetPath.empty(); }
		[[nodiscard]] const std::filesystem::path& GetAssetPath() const { return m_assetPath; }
		
		[[nodiscard]] std::shared_ptr<Scene> GetScene() const { return m_scene; }
		[[nodiscard]] Camera& GetCamera() { return m_camera; }
		[[nodiscard]] const Camera& GetCamera() const { return m_camera; }
		
		[[nodiscard]] std::shared_ptr<GizmoService> GetGizmoService() const { return m_gizmoService; }
		[[nodiscard]] std::shared_ptr<SelectionService> GetSelectionService() const { return m_selectionService; }
		[[nodiscard]] EditorAssetManager* GetAssetManager() const { return m_assetManager; }
		[[nodiscard]] SceneRenderer* GetSceneRenderer() const { return m_sceneRenderer.get(); }
		[[nodiscard]] EditorCameraController* GetCameraController() const { return m_cameraController.get(); }
		[[nodiscard]] CullingSystem* GetCullingSystem() const { return m_cullingSystem.get(); }
		[[nodiscard]] ShadowSystem* GetShadowSystem() const { return m_shadowSystem.get(); }
		[[nodiscard]] ShadowProperties* GetShadowProperties() { return &m_shadowProperties; }
		[[nodiscard]] const ShadowProperties& GetShadowProperties() const { return m_shadowProperties; }
		
		// --- Eventos hacia la UI del Editor ---
		Event<Entity, ActionMode> HierarchyChanged;
		Event<std::vector<UUID>> SelectionChanged;
		Event<bool> DirtyStateChanged;
		
	private:
		void InitializeCamera();
		void InitializeGizmoService();
		void InitializeSceneRenderer();
		void SetDirtyState(bool dirty);
		
		Camera m_camera;
		std::shared_ptr<Scene> m_scene;
		std::shared_ptr<SceneRenderer> m_sceneRenderer;
		EditorAssetManager* m_assetManager{ nullptr };

		std::shared_ptr<SelectionService> m_selectionService;
		std::shared_ptr<GizmoService> m_gizmoService;
		std::shared_ptr<EditorCameraController> m_cameraController;
		std::shared_ptr<CullingSystem> m_cullingSystem;
		std::shared_ptr<ShadowSystem> m_shadowSystem;
		ShadowProperties m_shadowProperties {};

		std::filesystem::path m_assetPath;
		std::vector<AssetHandle> m_pipelineShaderHandles;
		bool m_isDirty{ false };
		
		EventHandlerId m_selectionChangedHandleId{ 0 };
	};
}
