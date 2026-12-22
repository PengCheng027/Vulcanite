#pragma once

#include <string>

// glm/gtx/quaternion.hpp 属于实验性扩展,需要先定义 GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>

#include "Core/UUID.h"

namespace Vulcanite {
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

	template<typename... Component>
	struct ComponentGroup {

	};

	using AllComponents =
		ComponentGroup<TransformComponent,SpriteRendererComponent>;
}