#include <algorithm>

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
		return Entity(en, this);
	}

	void Scene::DestroyEntity(Entity entity) {
		if (entity.IsValid()) {
			m_Registry.destroy(entity.GetHandle());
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
		m_Name = name;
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
}