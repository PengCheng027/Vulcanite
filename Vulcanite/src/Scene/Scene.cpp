#include <algorithm>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"

namespace Vulcanite {
	Scene::Scene(const std::string& name) 
		:m_Name(name){
		
	}

	Scene::~Scene() {
	
	}

	Entity Scene::CreateEntity(const std::string& name) {
		const entt::entity en = m_Registry.create();
		m_Registry.emplace<IDComponent>(en, UUID{});
		m_Registry.emplace<TagComponent>(en, name);
		m_Registry.emplace<TransformComponent>(en);
		m_Dirty = true;   // 新建实体属于场景修改(反序列化结束时会 MarkSaved)
		return Entity(en, this);
	}

	void Scene::DestroyEntity(Entity entity) {
		if (entity.IsValid()) {
			m_Registry.destroy(entity.GetHandle());
			m_Dirty = true;
		}
	}

	entt::registry& Scene::GetRegistry() {
		return m_Registry;
	}

	const entt::registry& Scene::GetRegistry() const {
		return m_Registry;
	}

	const std::string& Scene::GetName() const {
		return m_Name;
	}

	void Scene::SetName(const std::string& name) {
		if (m_Name != name) {
			m_Name = name;
			m_Dirty = true;
		}
	}

	UUID Scene::GetUUID() const {
		return m_UUID;
	}

	const std::string& Scene::GetFilePath() const {
		return m_FilePath;
	}

	void Scene::SetFilePath(const std::string& filePath) {
		m_FilePath = filePath;
	}

	std::vector<entt::entity> Scene::BuildRenderQueue() const {
		std::vector<entt::entity> queue;

		// 只收录有 Transform + Sprite 且 Visible 的实体(隐藏的不画、也不参与拾取)
		auto view = m_Registry.view<TransformComponent, SpriteRendererComponent>();
		for (entt::entity e : view) {
			const auto& sprite = view.get<SpriteRendererComponent>(e);
			if (!sprite.Visible) {
				continue;
			}
			queue.push_back(e);
		}

		// (SortingLayer, OrderInLayer) 升序 = 从底到顶;stable_sort 保持同键实体的注册顺序
		std::stable_sort(queue.begin(), queue.end(), [&view](entt::entity a, entt::entity b) {
			const auto& sa = view.get<SpriteRendererComponent>(a);
			const auto& sb = view.get<SpriteRendererComponent>(b);
			if (sa.SortingLayer != sb.SortingLayer) return sa.SortingLayer < sb.SortingLayer;
			return sa.OrderInLayer < sb.OrderInLayer;
		});

		return queue;
	}

	entt::entity Scene::GetPrimaryCameraEntity() const {
		auto view = m_Registry.view<CameraComponent>();
		for (entt::entity e : view) {
			if (view.get<CameraComponent>(e).Primary) {
				return e;
			}
		}
		return entt::null;
	}

	glm::mat4 Scene::GetCameraView(entt::entity camera) const {
		const auto& tr = m_Registry.get<TransformComponent>(camera);

		// 相机世界姿态 = 平移 * 旋转(和 OrthographicCamera::RecalculateViewMatrix 一致;Scale 不影响视野)
		const glm::mat4 world = glm::translate(glm::mat4(1.0f), tr.Translation)
			* glm::toMat4(glm::quat(tr.Rotation));

		return glm::inverse(world);
	}

	glm::mat4 Scene::GetCameraViewProjection(entt::entity camera, float aspect) const {
		const auto& cam = m_Registry.get<CameraComponent>(camera);
		if (aspect <= 0.0f) {
			aspect = 1.0f;
		}

		// 正交通视锥:高度 = 2*OrthographicSize,宽度 = 高度*aspect
		const float halfH = cam.OrthographicSize;
		const float halfW = halfH * aspect;

		// 沿用现有 OrthographicCamera 的 Y 翻转约定(bottom=+halfH, top=-halfH)
		const glm::mat4 proj = glm::ortho(-halfW, halfW, halfH, -halfH, cam.NearClip, cam.FarClip);
		return proj * GetCameraView(camera);
	}
}