#pragma once

#include <string>

// glm/gtx/quaternion.hpp 属于实验性扩展,需要先定义 GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>

#include "Core/UUID.h"
#include "Core/TextureFilter.h"

namespace Vulcanite {
	// 节点的持久化类型(场景实例数据的一部分,实体通过 NodeComponent 携带)。
	enum class NodeType {
		None = 0,
		Empty = 1,
		Camera2D = 2,
		Sprite2D = 3
	};

	// 实体的节点类型:NodeLibrary 用它查回对应的 Node 原型(Inspector / 图标 / 删除都走它)。
	struct NodeComponent {
		NodeType Type = NodeType::None;
	};

	struct IDComponent {
		UUID ID{};
		IDComponent(const IDComponent&) = default;
		IDComponent(const UUID& id)
			:ID(id) {
		}
	};

	struct TagComponent {
		std::string Tag;

		TagComponent() = default;
		TagComponent(const TagComponent&) = default;
		TagComponent(const std::string& tag)
			:Tag(tag) {
		}
	};

	struct TransformComponent {
		glm::vec3 Translation = { 0.0f,0.0f,0.0f };
		glm::vec3 Rotation = { 0.0f,0.0f,0.0f };
		glm::vec3 Scale = { 1.0f,1.0f,1.0f };

		TransformComponent() = default;
		TransformComponent(const TransformComponent&) = default;
		TransformComponent(const glm::vec3& translation)
			:Translation(translation) {
		}

		glm::mat4 GetTransform() const {
			glm::mat4 rotation = glm::toMat4(glm::quat(Rotation));

			return glm::translate(glm::mat4(1.0f), Translation)
				* rotation
				* glm::scale(glm::mat4(1.0f), Scale);
		}
	};

	struct SpriteRendererComponent {
		glm::vec4 Color{ 1.0f,1.0f,1.0f,1.0f };

		// ===== 拾取/渲染共用的可见性与排序 =====
		bool Visible = true;       // 运行时隐藏:不画,也不参与 GPU 拾取
		int SortingLayer = 0;      // 图层:大的画在上面
		int OrderInLayer = 0;      // 同层内顺序:大的画在上面(后画的覆盖先画的)

		SpriteRendererComponent() = default;
		SpriteRendererComponent(const glm::vec4& color) :Color(color) {}
		SpriteRendererComponent(const SpriteRendererComponent&) = default;

		const glm::vec4& GetColor() const { return Color; }
	};

	struct CameraComponent {
		enum class ProjectionType { Orthographic, Perspective };

		ProjectionType Projection = ProjectionType::Orthographic;   // 目前只实现正交
		float OrthographicSize = 0.9f;    // 正交相机的垂直半高(世界单位):可见高度 = 2 * size
		float NearClip = -1.0f;           // 2D 走 z=0 的平面,沿用现有 OrthographicCamera 的 -1..1
		float FarClip  =  1.0f;
		float Fov = 60.0f;                // 透视(以后实现)用
		bool Primary = true;              // 是否场景的主相机
	};

	struct Texture2DComponent {
		std::string TextureFilePath;

		// 纹理坐标区域(归一化 0..1):(0,0) 为图片左上角,(1,1) 为右下角。
		// 用于图集/多帧贴图:只采样 [UVMin, UVMax] 范围内的子区域。
		glm::vec2 UVMin = { 0.0f, 0.0f };
		glm::vec2 UVMax = { 1.0f, 1.0f };

		// 采样过滤(每个纹理独立):默认线性过滤;像素风资源可切到最近邻。
		TextureFilterMode FilterMode = TextureFilterMode::Linear;

		glm::vec2 lefUpCoord = { -1.0f,1.0f }, lefDownCoord = { -1.0f,-1.0f };
		glm::vec2 rightUpCoord = { 1.0f,1.0f }, rightDownCoord = { 1.0f,-1.0f };

		Texture2DComponent() = default;
		Texture2DComponent(const std::string& textureFilePath) :TextureFilePath(textureFilePath) {}
		Texture2DComponent(const Texture2DComponent&) = default;
	};

	template<typename... Component>
	struct ComponentGroup {

	};

	using AllComponents =
		ComponentGroup<TransformComponent, SpriteRendererComponent, CameraComponent, Texture2DComponent>;
}
