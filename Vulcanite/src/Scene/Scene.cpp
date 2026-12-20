#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"

namespace Vulcanite {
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
}