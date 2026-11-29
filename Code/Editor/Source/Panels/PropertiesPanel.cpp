#include "brepch.h"
#include "PropertiesPanel.h"

#include "Scene/SelectionService.h"
#include "Scene/SceneDocument.h"
#include <Bruno/Scene/Scene.h>

#include <Berta/Controls/Properties/PropertyGridFields.h>
#include <Berta/GUI/ControlDrawBatch.h>

#include "Berta/GUI/Dispatcher.h"
#include "Content/EditorAssetManager.h"
#include "Properties/PropertyGridItems.h"

namespace Bruno
{
	PropertiesPanel::PropertiesPanel(Berta::Window* window, std::shared_ptr<SceneDocument> sceneDocument) :
		Berta::Panel(window),
		m_sceneDocument(sceneDocument)
	{
		this->SetCaption("Properties");

		m_selectionService = sceneDocument->GetSelectionService();
		m_scene = sceneDocument->GetScene();
		
		m_propertyGrid.Create(*this);

		m_layout.Create(this->Handle());
		////////// VIEW
		m_layout.Parse("{VerticalLayout {properties}}");

		m_layout.Attach("properties", m_propertyGrid);
		m_layout.Apply();

		m_selectionChangedHandleId = m_sceneDocument->SelectionChanged.connect([&](const std::vector<UUID>& selection)
		{
			BR_CORE_TRACE << "selection changed / selection.size = " << selection.size() << std::endl;

			Berta::ControlDrawBatch batchGuard(m_propertyGrid);
			
			m_propertyGrid.Clear();

			if (selection.size() != 1)
			{
				return;
			}

			auto& uuid = selection[0];
			auto entity = m_scene->GetEntityWithUUID(uuid);
			
			if (!entity)
			{
				return;
			}
			
			if (entity.HasComponent<NameComponent>())
			{
				auto categoryGeneral = m_propertyGrid.Append("General");
				
				categoryGeneral.EmplaceProperty<Berta::PropertyGridFieldString>(
					"Name",
					[entity]() -> std::wstring { return entity.GetComponent<NameComponent>().Name; },
					[entity](const std::wstring& val) mutable
					{
						entity.Patch<NameComponent>([&val](auto& component)
						{
						   component.Name = val;
						});
					}
				);
			}
			
			if (entity.HasComponent<TransformComponent>())
			{
				auto categoryTransform = m_propertyGrid.Append("Transform");
				
				categoryTransform.EmplaceVector3(
					"Position", 
					[entity]()
					{
						Berta::OptionalVector3 opt;
						auto& position = entity.GetComponent<TransformComponent>().Position;
						opt.x = position.x;
						opt.y = position.y;
						opt.z = position.z;
						
						return opt;
					},
				[entity](const Berta::OptionalVector3& val) mutable
					{
						auto &transform = entity.GetComponent<TransformComponent>();
						auto& position = transform.Position;
						auto& isDirty = transform.IsDirty;
						if (val.x.has_value())
						{
							position.x = val.x.value();
							isDirty = true;
						}
						
						if (val.y.has_value())
						{
							position.y = val.y.value();
							isDirty = true;
						}
						
						if (val.z.has_value())
						{
							position.z = val.z.value();
							isDirty = true;
						}
					}
				);
				
				categoryTransform.EmplaceVector3(
					"Rotation", 
				[entity]()
					{
						Berta::OptionalVector3 opt;
						auto& rotation = entity.GetComponent<TransformComponent>().Rotation;
						//auto currentRotation = rotation.ToEuler();
						opt.x = rotation.x;
						opt.y = rotation.y;
						opt.z = rotation.z;
						
						return opt;
					},
					[entity](const Berta::OptionalVector3& val) mutable
					{
						auto &transform = entity.GetComponent<TransformComponent>();
						auto& rotation = transform.Rotation;
						auto& isDirty = transform.IsDirty;
						
						if (val.x.has_value())
						{
							rotation.x = val.x.value();
							isDirty = true;
						}
						
						if (val.y.has_value())
						{
							rotation.y = val.y.value();
							isDirty = true;
						}
						
						if (val.z.has_value())
						{
							rotation.z = val.z.value();
							isDirty = true;
						}
					}
				);
				
				categoryTransform.EmplaceVector3(
					"Scale", 
					[entity]()
					{
						Berta::OptionalVector3 opt;
						auto& scale = entity.GetComponent<TransformComponent>().Scale;
						opt.x = scale.x;
						opt.y = scale.y;
						opt.z = scale.z;
						
						return opt;
					},
					[entity](const Berta::OptionalVector3& val) mutable
					{
						auto &transform = entity.GetComponent<TransformComponent>();
						auto& scale = transform.Scale;
						auto& isDirty = transform.IsDirty;
						if (val.x.has_value())
						{
							scale.x = val.x.value();
							isDirty = true;
						}
						
						if (val.y.has_value())
						{
							scale.y = val.y.value();
							isDirty = true;
						}
						
						if (val.z.has_value())
						{
							scale.z = val.z.value();
							isDirty = true;
						}
					}
				);
			}
			
			if (entity.HasComponent<ModelComponent>())
			{
				auto modelCategory = m_propertyGrid.Append("Model");
				modelCategory.EmplaceProperty<Berta::PropertyGridFieldString>(
					"Handle", 
					[entity]() -> std::wstring
					{
						auto handleToStr = std::to_wstring(entity.GetComponent<ModelComponent>().ModelHandle);
						return handleToStr;
					}, nullptr).SetReadOnly(true);

				modelCategory.EmplaceProperty<Berta::PropertyGridFieldUInt>("Mesh index", 
				[entity]() -> uint32_t
				{
					return entity.GetComponent<ModelComponent>().MeshIndex;
				}, nullptr).SetReadOnly(true);
				
				auto& assetManager = *m_sceneDocument->GetAssetManager();
				auto modelMaterialsSubCategories = modelCategory.AppendSubCategory("Materials");
				auto& modelComp = entity.GetComponent<ModelComponent>();
				auto ownerWindow = this->Handle();
				for (auto& [index, materialAssetHandle] : modelComp.Materials->GetMaterials())
				{
					std::ostringstream oss;
					oss << "Material " << index;
					
					modelMaterialsSubCategories.EmplaceProperty<Berta::PropertyGridFieldStringButton>(oss.str(), 
						[entity, index, &assetManager]() -> std::wstring
						{
							UUID currentHandle = entity.GetComponent<ModelComponent>().Materials->GetMaterial(index);
							if (currentHandle == UUID::None)
							{
								return L"None";
							}
							if (auto metadata = assetManager.GetMetadata(currentHandle))
							{
								return metadata.Filename;
							}
							
							return L"";
						},
						[entity, index, &assetManager](const std::wstring& typedPath) mutable
						{
							UUID newHandle = 0; //assetManager.LoadOrCreateAsset(typedPath);
							entity.Patch<ModelComponent>([newHandle, index](auto& comp)
							{
								comp.Materials->SetMaterial(index, newHandle);
							});
						},
						[entity, index, materialAssetHandle, ownerWindow, &assetManager](std::optional<std::wstring> currentValue)
						{
							Berta::Menu menuContext;
							
							menuContext.Append("Clear Material", [entity, index](Berta::MenuItem ip)
							{
								std::cout << "Clear Material " << index << std::endl;
								entity.Patch<ModelComponent>([index](auto& comp)
								{
									comp.Materials->SetMaterial(index, 0);
								});
							});
							menuContext.Append("Select asset...", [entity, materialAssetHandle](Berta::MenuItem ip)
							{
								
							});
							menuContext.AppendSeparator();
							
							menuContext.Append("Find asset in Content Browser", [entity, index](Berta::MenuItem ip)
							{
								
							});
							Berta::GUI::ShowContextMenu(std::move(menuContext), ownerWindow, Berta::GUI::GetMousePositionToWindow(ownerWindow));
						});
				}
			}
			
			if (entity.HasComponent<DirectionalLightComponent>())
			{
				auto directionalLightCategory = m_propertyGrid.Append("Directional Light");
				
				directionalLightCategory.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Intensity", 
					[entity]()
					{
						return entity.GetComponent<DirectionalLightComponent>().Intensity;
					},
					[entity](const float& val) mutable
					{
						auto &directionalLightComp = entity.GetComponent<DirectionalLightComponent>();
						directionalLightComp.Intensity = val;
					}
				);
				
				directionalLightCategory.EmplaceColor(
				"Color",
				[entity]()
				{
					auto& color = entity.GetComponent<DirectionalLightComponent>().Color;
					
					Berta::OptionalColor opt;
					opt.r = color.x * 255.0f;
					opt.g = color.y * 255.0f;
					opt.b = color.z * 255.0f;
					return opt;
				},
				[entity](const Berta::OptionalColor& val) mutable
				{
					auto &directionalLightComp = entity.GetComponent<DirectionalLightComponent>();
					auto &color = directionalLightComp.Color;
					if (val.r.has_value())
						color.x = val.r.value() / 255.0f;
					
					if (val.g.has_value())
						color.y = val.g.value() / 255.0f;
					
					if (val.b.has_value())
						color.z = val.b.value() / 255.0f;
					
				},
				[](std::optional<Berta::OptionalColor> currentColor) -> std::optional<Berta::OptionalColor>
				{
					std::cout << "Opening color picker...." << std::endl;
					std::cout << "ERROR...." << std::endl;

					return std::nullopt;
				}, false);
				
				directionalLightCategory.EmplaceProperty<Berta::PropertyGridFieldCheck>(
					"Cast Shadows", 
					[entity]()
					{
						return entity.GetComponent<DirectionalLightComponent>().CastShadows;
					},
					[entity](const bool& val) mutable
					{
						entity.GetComponent<DirectionalLightComponent>().CastShadows = val;
					}
				);
			}
			
			if (entity.HasComponent<PointLightComponent>())
			{
				auto pointLightProperty = m_propertyGrid.Append("Point Light");
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Intensity", 
					[entity]()
					{
						return entity.GetComponent<PointLightComponent>().Intensity;
					},
					[entity](const float& val) mutable
					{
						auto &pointLightComp = entity.GetComponent<PointLightComponent>();
						pointLightComp.Intensity = val;
					}
				);
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Radius", 
					[entity]()
					{
						return entity.GetComponent<PointLightComponent>().Radius;
					},
					[entity](const float& val) mutable
					{
						auto &pointLightComp = entity.GetComponent<PointLightComponent>();
						pointLightComp.Radius = val;
					}
					);
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Falloff", 
					[entity]()
					{
						return entity.GetComponent<PointLightComponent>().Falloff;
					},
					[entity](const float& val) mutable
					{
						auto &pointLightComp = entity.GetComponent<PointLightComponent>();
						pointLightComp.Falloff = val;
					}
				);
				
				pointLightProperty.EmplaceColor(
				"Color",
				[entity]()
				{
					auto& color = entity.GetComponent<PointLightComponent>().Color;
					
					Berta::OptionalColor opt;
					opt.r = color.x * 255.0f;
					opt.g = color.y * 255.0f;
					opt.b = color.z * 255.0f;
					return opt;
				},
				[entity](const Berta::OptionalColor& val) mutable
				{
					auto &pointLightComp = entity.GetComponent<PointLightComponent>();
					auto &color = pointLightComp.Color;
					if (val.r.has_value())
						color.x = val.r.value() / 255.0f;
					
					if (val.g.has_value())
						color.y = val.g.value() / 255.0f;
					
					if (val.b.has_value())
						color.z = val.b.value() / 255.0f;
					
				},
				[](std::optional<Berta::OptionalColor> currentColor) -> std::optional<Berta::OptionalColor>
				{
					std::cout << "Opening color picker...." << std::endl;
					std::cout << "ERROR...." << std::endl;

					return std::nullopt;
				}, false);
			}
			
			if (entity.HasComponent<SpotLightComponent>())
			{
				auto pointLightProperty = m_propertyGrid.Append("Spot Light");
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Intensity", 
					[entity]()
					{
						return entity.GetComponent<SpotLightComponent>().Intensity;
					},
					[entity](const float& val) mutable
					{
						auto &pointLightComp = entity.GetComponent<SpotLightComponent>();
						pointLightComp.Intensity = val;
					}
				);
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Range", 
					[entity]()
					{
						return entity.GetComponent<SpotLightComponent>().Range;
					},
					[entity](const float& val) mutable
					{
						auto &pointLightComp = entity.GetComponent<SpotLightComponent>();
						pointLightComp.Range = val;
					}
				);
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Inner Cutoff Angle", 
					[entity]()
					{
						return entity.GetComponent<SpotLightComponent>().InnerCutoffAngle;
					},
					[entity](const float& val) mutable
					{
						auto &spotLightComp = entity.GetComponent<SpotLightComponent>();
						spotLightComp.InnerCutoffAngle = val;
					}
				);
				
				pointLightProperty.EmplaceProperty<Berta::PropertyGridFieldFloat>(
					"Outer Cutoff Angle", 
					[entity]()
					{
						return entity.GetComponent<SpotLightComponent>().OuterCutoffAngle;
					},
					[entity](const float& val) mutable
					{
						auto &spotLightComp = entity.GetComponent<SpotLightComponent>();
						spotLightComp.OuterCutoffAngle = val;
					}
				);
				
				pointLightProperty.EmplaceColor(
				"Color",
				[entity]()
				{
					auto& color = entity.GetComponent<SpotLightComponent>().Color;
					
					Berta::OptionalColor opt;
					opt.r = color.x * 255.0f;
					opt.g = color.y * 255.0f;
					opt.b = color.z * 255.0f;
					return opt;
				},
				[entity](const Berta::OptionalColor& val) mutable
				{
					auto &spotLightComp = entity.GetComponent<SpotLightComponent>();
					auto &color = spotLightComp.Color;
					if (val.r.has_value())
					{
						color.x = val.r.value() / 255.0f;
					}
					
					if (val.g.has_value())
					{
						color.y = val.g.value() / 255.0f;
					}
					
					if (val.b.has_value())
					{
						color.z = val.b.value() / 255.0f;
					}
					
				},
				[](std::optional<Berta::OptionalColor> currentColor) -> std::optional<Berta::OptionalColor>
				{
					std::cout << "Opening color picker...." << std::endl;
					std::cout << "ERROR...." << std::endl;

					return std::nullopt;
				}, false);
			}
		});
		
		m_propertyGrid.GetEvents().PropertyChanged.Connect([this](const Berta::ArgPropertyGrid& args)
		{
			BR_CORE_TRACE << "property_changed / grid. label = " << args.Property.GetLabel() << ". value = " << Berta::StringUtils::WideToUTF8(args.Property.GetValueAsString()) << std::endl;
		});
		
		m_nameUpdateConnection = m_sceneDocument->GetScene()->OnComponentUpdated<NameComponent>().connect<&PropertiesPanel::OnComponentUpdated>(this);
		m_transformUpdateConnection = m_sceneDocument->GetScene()->OnComponentUpdated<TransformComponent>().connect<&PropertiesPanel::OnComponentUpdated>(this);
		m_modelUpdateConnection = m_sceneDocument->GetScene()->OnComponentUpdated<ModelComponent>().connect<&PropertiesPanel::OnComponentUpdated>(this);
	}

	PropertiesPanel::~PropertiesPanel()
	{
		m_sceneDocument->SelectionChanged.disconnect(m_selectionChangedHandleId);
	}

	void PropertiesPanel::OnComponentUpdated(entt::registry& registry, entt::entity updatedEntity)
	{
		const auto& selection = m_selectionService->GetSelections();
		if (selection.size() != 1)
		{
			return;
		}

		auto selectedEntity = m_scene->GetEntityWithUUID(selection[0]);
		Entity entity{ updatedEntity, m_sceneDocument->GetScene().get() };
		
		if (selectedEntity && selectedEntity == entity)
		{
			if (!m_isDirty)
			{
				m_isDirty = true;
				Berta::Dispatcher::Get().Enqueue([this]() 
				{
					m_propertyGrid.RefreshAll();
					m_isDirty = false;
				});
			}
		}
	}
}
