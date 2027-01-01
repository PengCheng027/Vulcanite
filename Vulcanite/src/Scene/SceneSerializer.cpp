#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/PathUtils.h"
#include "Core/TextureFilter.h"
#include "Core/VulLog.h"
#include "Scene/AnimationPlayer.h"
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

		json Vec2ToJson(const glm::vec2& v) {
			return json::array({ ToJsonNumber(v.x), ToJsonNumber(v.y) });
		}

		json Vec3ToJson(const glm::vec3& v) {
			return json::array({ ToJsonNumber(v.x), ToJsonNumber(v.y), ToJsonNumber(v.z) });
		}

		json Vec4ToJson(const glm::vec4& v) {
			return json::array({ ToJsonNumber(v.x), ToJsonNumber(v.y), ToJsonNumber(v.z), ToJsonNumber(v.w) });
		}

		glm::vec2 Vec2FromJson(const json& value) {
			if (!value.is_array() || value.size() != 2) {
				throw std::runtime_error("expected an array of 2 numbers");
			}
			return glm::vec2(value[0].get<float>(), value[1].get<float>());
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
			case NodeType::AnimationPlayer: return "AnimationPlayer";
			default:                 return nullptr;
			}
		}

		std::optional<NodeType> NodeTypeFromString(const std::string& text) {
			if (text == "None") return NodeType::None;
			if (text == "Empty") return NodeType::Empty;
			if (text == "Camera2D") return NodeType::Camera2D;
			if (text == "Sprite2D") return NodeType::Sprite2D;
			if (text == "AnimationPlayer") return NodeType::AnimationPlayer;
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

		// 场景内容 → JSON。文件保存与内存快照共用这一份结构,保证快照和 .vucs 永远一致。
		json SceneToJson(const Scene& scene) {
			json root;
			root["version"] = kSceneFormatVersion;
			root["scene"]["name"] = scene.GetName();

			json entities = json::array();
			const entt::registry& registry = scene.GetRegistry();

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
				if (registry.all_of<Texture2DComponent>(handle)) {
					const auto& texture = registry.get<Texture2DComponent>(handle);
					if (!texture.TextureFilePath.empty()) {
						entityJson["texture2D"] = {
							{ "path", texture.TextureFilePath },
							{ "filter", TextureFilterModeToString(texture.FilterMode) },
							{ "uvMin", Vec2ToJson(texture.UVMin) },
							{ "uvMax", Vec2ToJson(texture.UVMax) },
						};
					}
				}
				if (registry.all_of<AnimationPlayerComponent>(handle)) {
					const auto& anim = registry.get<AnimationPlayerComponent>(handle);
					// 只保存配置;Playing / PlaybackTime 是运行时状态,不写入场景/快照。
					// 自定义帧序列模式下 frameCount 写出实际帧数;未使用自定义帧时保持旧网格字段。
					json animationJson = {
						{ "columns", anim.Columns },
						{ "rows", anim.Rows },
						{ "startFrame", anim.StartFrame },
						{ "frameCount", anim.Frames.empty() ? anim.FrameCount : static_cast<int>(anim.Frames.size()) },
						{ "fps", ToJsonNumber(anim.FramesPerSecond) },
						{ "loop", anim.Loop },
					};
					// 自定义帧序列:每帧独立保存纹理路径与 UV 区域;为空时不写 frames,读取时按精灵表网格播放。
					if (!anim.Frames.empty()) {
						json framesJson = json::array();
						for (const auto& frame : anim.Frames) {
							framesJson.push_back({
								{ "texture", frame.TexturePath },
								{ "uvMin", Vec2ToJson(frame.UVMin) },
								{ "uvMax", Vec2ToJson(frame.UVMax) },
							});
						}
						animationJson["frames"] = std::move(framesJson);
					}
					entityJson["animationPlayer"] = std::move(animationJson);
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
			return root;
		}

		// JSON 文本 → 场景当前内容。成功后清脏(历史层/调用方会按需重新同步脏标记)。
		bool DeserializeSceneFromText(Scene& scene, const std::string& text, const std::string& sourceLabel) {
			json root;
			try {
				root = json::parse(text);
			} catch (const nlohmann::json::exception& e) {
				VULCANITE_CORE_ERROR("SceneSerializer: failed to parse JSON '{0}': {1}", sourceLabel, e.what());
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

				entt::registry& registry = scene.GetRegistry();
				registry.clear();
				scene.SetName(sceneName);

				// Hierarchy 按 view<TagComponent> 遍历,EnTT 的该 view 顺序与实体注册顺序相反。
				// 逆序创建实体,读档后的 Hierarchy 显示顺序才与存档前一致。
				for (std::size_t i = entities.size(); i > 0; --i) {
					const json& entityJson = entities[i - 1];
					if (!entityJson.is_object()) {
						throw std::runtime_error("entity entry is not an object");
					}

					const std::string tag = entityJson.value("tag", std::string("Entity"));
					Entity entity = scene.CreateEntity(tag);
					const entt::entity handle = entity.GetHandle();
					NodeType entityNodeType = NodeType::None;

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
						entityNodeType = *type;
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

					bool hasTextureComponent = false;
					if (auto it = entityJson.find("texture2D"); it != entityJson.end()) {
						if (!it->is_object()) {
							throw std::runtime_error("entity 'texture2D' is not an object");
						}
						auto& texture = entity.AddComponent<Texture2DComponent>();
						hasTextureComponent = true;
						if (auto f = it->find("path"); f != it->end()) {
							if (!f->is_string()) {
								throw std::runtime_error("texture2D 'path' is not a string");
							}
							texture.TextureFilePath = f->get<std::string>();
						}
						// filter 是后加的可选字段:旧场景没有该字段时保持默认 Linear,
						// 与改动前的采样效果一致;新保存的场景会显式写入 "linear" / "nearest"。
						if (auto f = it->find("filter"); f != it->end()) {
							if (!f->is_string()) {
								throw std::runtime_error("texture2D 'filter' is not a string");
							}
							const std::string filterText = f->get<std::string>();
							TextureFilterMode filterMode = TextureFilterMode::Linear;
							if (!TextureFilterModeFromString(filterText, filterMode)) {
								throw std::runtime_error("unsupported texture2D filter: " + filterText);
							}
							texture.FilterMode = filterMode;
						}
						if (auto f = it->find("uvMin"); f != it->end()) {
							texture.UVMin = Vec2FromJson(*f);
						}
						if (auto f = it->find("uvMax"); f != it->end()) {
							texture.UVMax = Vec2FromJson(*f);
						}
						const auto validUV = [](const glm::vec2& uv) {
							return uv.x >= 0.0f && uv.x <= 1.0f && uv.y >= 0.0f && uv.y <= 1.0f;
						};
						if (!validUV(texture.UVMin) || !validUV(texture.UVMax)
							|| texture.UVMin.x > texture.UVMax.x || texture.UVMin.y > texture.UVMax.y) {
							throw std::runtime_error("texture2D UV region must be within [0,1] with uvMin <= uvMax");
						}
					}

					if (auto it = entityJson.find("animationPlayer"); it != entityJson.end()) {
						if (!it->is_object()) {
							throw std::runtime_error("entity 'animationPlayer' is not an object");
						}
						auto& anim = entity.AddComponent<AnimationPlayerComponent>();
						anim.Columns = it->value("columns", anim.Columns);
						anim.Rows = it->value("rows", anim.Rows);
						anim.StartFrame = it->value("startFrame", anim.StartFrame);
						anim.FrameCount = it->value("frameCount", anim.FrameCount);
						anim.FramesPerSecond = it->value("fps", anim.FramesPerSecond);
						anim.Loop = it->value("loop", anim.Loop);
						if (auto framesIt = it->find("frames"); framesIt != it->end()) {
							if (!framesIt->is_array()) {
								throw std::runtime_error("animationPlayer 'frames' is not an array");
							}
							std::vector<AnimationFrame> frames;
							frames.reserve(framesIt->size());
							for (const auto& frameJson : *framesIt) {
								if (!frameJson.is_object()) {
									throw std::runtime_error("animationPlayer 'frames' entry is not an object");
								}
								AnimationFrame frame;
								if (auto f = frameJson.find("texture"); f != frameJson.end()) {
									if (!f->is_string()) {
										throw std::runtime_error("animationPlayer frame 'texture' is not a string");
									}
									frame.TexturePath = f->get<std::string>();
								}
								if (auto f = frameJson.find("uvMin"); f != frameJson.end()) {
									frame.UVMin = Vec2FromJson(*f);
								}
								if (auto f = frameJson.find("uvMax"); f != frameJson.end()) {
									frame.UVMax = Vec2FromJson(*f);
								}
								frames.push_back(std::move(frame));
							}
							anim.Frames = std::move(frames);
						}
						anim.Playing = true;
						anim.PlaybackTime = 0.0f;
						Animation::Normalize(anim);
					}

					// 旧版场景的 Sprite2D 没有 texture2D 字段:加载时自动补一个空纹理组件,
					// 使旧场景里的精灵也能直接在 Inspector 中拖入纹理。
					// AnimationPlayer 同样需要 Texture2D 组件来在 Inspector 里拖入精灵表。
					if ((entityNodeType == NodeType::Sprite2D || entityNodeType == NodeType::AnimationPlayer)
						&& !hasTextureComponent) {
						entity.AddComponent<Texture2DComponent>();
					}
				}
			} catch (const std::exception& e) {
				VULCANITE_CORE_ERROR("SceneSerializer: failed to deserialize '{0}': {1}", sourceLabel, e.what());
				return false;
			}

			// Deserialize 中 CreateEntity/SetName 会标脏;读档完成代表与磁盘/快照一致,清脏。
			// 撤销/重做场景内容后,历史层会根据"当前快照 vs 保存基线"重新设置脏标记。
			scene.MarkSaved();
			return true;
		}
	}

	SceneSerializer::SceneSerializer(Scene& scene)
		: m_Scene(&scene) {
	}

	std::string SceneSerializer::SerializeToString() const {
		if (m_Scene == nullptr) {
			return {};
		}
		return SceneToJson(*m_Scene).dump();
	}

	bool SceneSerializer::Serialize(const std::string& filePath) const {
		if (m_Scene == nullptr) {
			return false;
		}

		std::ofstream out(Vulcanite::PathFromUtf8(filePath), std::ios::binary | std::ios::trunc);
		if (!out.is_open()) {
			VULCANITE_CORE_ERROR("SceneSerializer: cannot open file for writing: {0}", filePath);
			return false;
		}

		out << SceneToJson(*m_Scene).dump(2) << '\n';
		if (!out.good()) {
			VULCANITE_CORE_ERROR("SceneSerializer: failed while writing: {0}", filePath);
			return false;
		}
		return true;
	}

	bool SceneSerializer::DeserializeFromString(const std::string& text) {
		if (m_Scene == nullptr) {
			return false;
		}
		return DeserializeSceneFromText(*m_Scene, text, "<scene snapshot>");
	}

	bool SceneSerializer::Deserialize(const std::string& filePath) {
		if (m_Scene == nullptr) {
			return false;
		}

		std::ifstream in(Vulcanite::PathFromUtf8(filePath), std::ios::binary);
		if (!in.is_open()) {
			VULCANITE_CORE_ERROR("SceneSerializer: cannot open scene file: {0}", filePath);
			return false;
		}

		const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		return DeserializeSceneFromText(*m_Scene, text, filePath);
	}
}
