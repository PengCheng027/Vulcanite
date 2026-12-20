#include "Scene/Entity.h"

namespace Vulcanite {
	Entity::Entity(entt::entity handle, Scene* scene)
		:m_Handle(handle), m_Scene(scene) {
	}
	
	Entity::~Entity() {
	
	}

	bool Entity::IsValid() const {
		return m_Scene != nullptr && m_Scene->GetRegistry().valid(m_Handle);
	}

	bool Entity::operator==(const Entity& other) const {
		return m_Handle == other.m_Handle && m_Scene == other.m_Scene;
	}

	bool Entity::operator!=(const Entity& other) const {
		return !(*this == other);
	}

	entt::entity Entity::GetHandle() const {
		return m_Handle;
	}

	Scene* Entity::GetScene() const {
		return m_Scene;
	}
}