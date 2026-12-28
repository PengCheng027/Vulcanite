#include <cmath>
#include <cstdint>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "Core/VulLog.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"

namespace Vulcanite {
	namespace {
		// ordered_json:保持字段写入顺序(version / scene / entities …),文件更好读、diff 更稳定
		using json = nlohmann::ordered_json;

		constexpr int kSceneFormatVersion = 1;

		// JSON 里保存的是 double;float 直接转 double 会出现 0.18000000715255737 这类长数字。
		// 在 double 域保留 6 位小数,写出来就是 0.18 / 0.95,而不是 float 的二进制尾数。
		double ToJsonNumber(float value) {
			return std::round(static_cast<double>(value) * 1000000.0) / 1000000.0;
		}

		json Vec3ToJson(const glm::vec3& v) {
			return json::array({ ToJsonNumber(v.x), ToJsonNumber(v.y), ToJsonNumber(v.z) });
		}

		json Vec4ToJson(const glm::vec4& v) {
			return json::array({ ToJsonNumber(v.x), ToJsonNumber(v.y), ToJsonNumber(v.z), ToJsonNumber(v.w) });
		}

		glm::vec3 Vec3FromJson(const json& value) {
			if (!value.is_array() || value.size() != 3) {
				throw std::runtime_error("expected an array of 3 numbers");
			}
			return glm::vec3(value[0].get<float>(), value[1].get<float>(), value[2].get<float>());
		}

		glm::vec4 Vec4FromJson(const json& value) {
			if (!value.is_array() || value.size() != 4) {
				throw std::runtime_error("expected an array of 4 numbers");
			}
			return glm::vec4(
				value[0].get<float>(), value[1].get<float>(),
				value[2].get<float>(), value[3].get<float>());
		}

		const char* NodeTypeToString(NodeType type) {
			switch (type) {
			case NodeType::Empty:    return "Empty";
			case NodeType::Camera2D: return "Camera2D";
			case NodeType::Sprite2D: return "Sprite2D";
			default:                 return nullptr;
			}
		}

		std::optional<NodeType> NodeTypeFromString(const std::string& text) {
			if (text == "None") return NodeType::None;
			if (text == "Empty") return NodeType::Empty;
			if (text == "Camera2D") return NodeType::Camera2D;
			if (text == "Sprite2D") return NodeType::Sprite2D;
			return std::nullopt;
		}

		const char* ProjectionTypeToString(CameraComponent::ProjectionType type) {
			switch (type) {
			case CameraComponent::ProjectionType::Orthographic: return "Orthographic";
			case CameraComponent::ProjectionType::Perspective:  return "Perspective";
			default: return nullptr;
			}
		}

		CameraComponent::ProjectionType ProjectionTypeFromString(const std::string& text) {
			if (text == "Orthographic") return CameraComponent::ProjectionType::Orthographic;
			if (text == "Perspective") return CameraComponent::ProjectionType::Perspective;
			throw std::runtime_error("unknown camera projection: " + text);
		}
	}

	SceneSerializer::SceneSerializer(Scene& scene)
		: m_Scene(&scene) {
	}

	bool SceneSerializer::Serialize(const std::string& filePath) const {
		if (m_Scene == nullptr) {
			return false;
		}

		json root;
		root["version"] = kSceneFormatVersion;
		root["scene"]["name"] = m_Scene->GetName();

		json entities = json::array();
		const entt::registry& registry = m_Scene->GetRegistry();

		// 与 Hierarchy 一样按 TagComponent view 的顺序输出(即编辑器里看到的顺序)
		auto view = registry.view<TagComponent>();
		for (entt::entity handle : view) {
			json entityJson;
			entityJson["tag"] = view.get<TagComponent>(handle).Tag;

			if (registry.all_of<IDComponent>(handle)) {
				entityJson["uuid"] = registry.get<IDComponent>(handle).ID.ToString();
			}
			if (registry.all_of<NodeComponent>(handle)) {
				if (const char* typeName = NodeTypeToString(registry.get<NodeComponent>(handle).Type)) {
					entityJson["nodeType"] = typeName;
				}
			}
			if (registry.all_of<TransformComponent>(handle)) {
				const auto& transform = registry.get<TransformComponent>(handle);
				entityJson["transform"] = {
					{ "translation", Vec3ToJson(transform.Translation) },
					{ "rotation", Vec3ToJson(transform.Rotation) },
					{ "scale", Vec3ToJson(transform.Scale) },
				};
			}
			if (registry.all_of<SpriteRendererComponent>(handle)) {
				const auto& sprite = registry.get<SpriteRendererComponent>(handle);
				entityJson["spriteRenderer"] = {
					{ "color", Vec4ToJson(sprite.Color) },
					{ "visible", sprite.Visible },
					{ "sortingLayer", sprite.SortingLayer },
					{ "orderInLayer", sprite.OrderInLayer },
				};
			}
			if (registry.all_of<CameraComponent>(handle)) {
				const auto& camera = registry.get<CameraComponent>(handle);
				entityJson["camera"] = {
					{ "projection", ProjectionTypeToString(camera.Projection) },
					{ "orthographicSize", ToJsonNumber(camera.OrthographicSize) },
					{ "nearClip", ToJsonNumber(camera.NearClip) },
					{ "farClip", ToJsonNumber(camera.FarClip) },
					{ "fov", ToJsonNumber(camera.Fov) },
					{ "primary", camera.Primary },
				};
			}

			entities.push_back(std::move(entityJson));
		}
		root["entities"] = std::move(entities);

		std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
		if (!out.is_open()) {
			VULCANITE_CORE_ERROR("SceneSerializer: cannot open file for writing: {0}", filePath);
			return false;
		}

		out << root.dump(2) << '\n';
		if (!out.good()) {
			VULCANITE_CORE_ERROR("SceneSerializer: failed while writing: {0}", filePath);
			return false;
		}
		return true;
	}

	bool SceneSerializer::Deserialize(const std::string& filePath) {
		if (m_Scene == nullptr) {
			return false;
		}

		std::ifstream in(filePath, std::ios::binary);
		if (!in.is_open()) {
			VULCANITE_CORE_ERROR("SceneSerializer: cannot open scene file: {0}", filePath);
			return false;
		}

		json root;
		try {
			in >> root;
		} catch (const nlohmann::json::exception& e) {
			VULCANITE_CORE_ERROR("SceneSerializer: failed to parse JSON '{0}': {1}", filePath, e.what());
			return false;
		}

		try {
			if (!root.is_object()) {
				throw std::runtime_error("scene root is not an object");
			}

			const int version = root.value("version", 0);
			if (version != kSceneFormatVersion) {
				throw std::runtime_error("unsupported scene version: " + std::to_string(version));
			}

			const auto sceneIt = root.find("scene");
			if (sceneIt == root.end() || !sceneIt->is_object()) {
				throw std::runtime_error("missing 'scene' object");
			}
			const std::string sceneName = sceneIt->value("name", std::string("Untitled"));

			const auto entitiesIt = root.find("entities");
			if (entitiesIt == root.end() || !entitiesIt->is_array()) {
				throw std::runtime_error("missing 'entities' array");
			}
			const json& entities = *entitiesIt;

			entt::registry& registry = m_Scene->GetRegistry();
			registry.clear();
			m_Scene->SetName(sceneName);

			// Hierarchy 按 view<TagComponent> 遍历,EnTT 的该 view 顺序与实体注册顺序相反。
			// 逆序创建实体,读档后的 Hierarchy 显示顺序才与存档前一致。
			for (std::size_t i = entities.size(); i > 0; --i) {
				const json& entityJson = entities[i - 1];
				if (!entityJson.is_object()) {
					throw std::runtime_error("entity entry is not an object");
				}

				const std::string tag = entityJson.value("tag", std::string("Entity"));
				Entity entity = m_Scene->CreateEntity(tag);
				const entt::entity handle = entity.GetHandle();

				if (auto it = entityJson.find("uuid"); it != entityJson.end()) {
					if (!it->is_string()) {
						throw std::runtime_error("entity 'uuid' is not a string");
					}
					const UUID uuid = UUID::FromString(it->get<std::string>());
					if (uuid == UUID(0)) {
						throw std::runtime_error("invalid entity uuid: " + it->get<std::string>());
					}
					registry.get<IDComponent>(handle).ID = uuid;
				}

				if (auto it = entityJson.find("nodeType"); it != entityJson.end()) {
					if (!it->is_string()) {
						throw std::runtime_error("entity 'nodeType' is not a string");
					}
					const std::optional<NodeType> type = NodeTypeFromString(it->get<std::string>());
					if (!type.has_value()) {
						throw std::runtime_error("unknown node type: " + it->get<std::string>());
					}
					if (*type != NodeType::None) {
						entity.AddComponent<NodeComponent>(*type);
					}
				}

				if (auto it = entityJson.find("transform"); it != entityJson.end()) {
					if (!it->is_object()) {
						throw std::runtime_error("entity 'transform' is not an object");
					}
					auto& transform = registry.get<TransformComponent>(handle);
					if (auto f = it->find("translation"); f != it->end()) transform.Translation = Vec3FromJson(*f);
					if (auto f = it->find("rotation"); f != it->end()) transform.Rotation = Vec3FromJson(*f);
					if (auto f = it->find("scale"); f != it->end()) transform.Scale = Vec3FromJson(*f);
				}

				if (auto it = entityJson.find("spriteRenderer"); it != entityJson.end()) {
					if (!it->is_object()) {
						throw std::runtime_error("entity 'spriteRenderer' is not an object");
					}
					auto& sprite = entity.AddComponent<SpriteRendererComponent>();
					if (auto f = it->find("color"); f != it->end()) sprite.Color = Vec4FromJson(*f);
					sprite.Visible = it->value("visible", sprite.Visible);
					sprite.SortingLayer = it->value("sortingLayer", sprite.SortingLayer);
					sprite.OrderInLayer = it->value("orderInLayer", sprite.OrderInLayer);
				}

				if (auto it = entityJson.find("camera"); it != entityJson.end()) {
					if (!it->is_object()) {
						throw std::runtime_error("entity 'camera' is not an object");
					}
					auto& camera = entity.AddComponent<CameraComponent>();
					if (auto f = it->find("projection"); f != it->end()) {
						if (!f->is_string()) throw std::runtime_error("camera 'projection' is not a string");
						camera.Projection = ProjectionTypeFromString(f->get<std::string>());
					}
					camera.OrthographicSize = it->value("orthographicSize", camera.OrthographicSize);
					camera.NearClip = it->value("nearClip", camera.NearClip);
					camera.FarClip = it->value("farClip", camera.FarClip);
					camera.Fov = it->value("fov", camera.Fov);
					camera.Primary = it->value("primary", camera.Primary);
				}
			}
		} catch (const std::exception& e) {
			VULCANITE_CORE_ERROR("SceneSerializer: failed to deserialize '{0}': {1}", filePath, e.what());
			return false;
		}

		// Deserialize 中 CreateEntity/SetName 会标脏;读档完成代表与磁盘一致,清脏。
		m_Scene->MarkSaved();
		return true;
	}
}
