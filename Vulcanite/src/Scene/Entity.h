#pragma once

#include <entt/entt.hpp>

#include "Core/Assert.h"

#include "Scene/Scene.h"

namespace Vulcanite {
	class Entity {
	public:
		Entity() = default;
		Entity(entt::entity handle, Scene* scene);
		virtual ~Entity();

		template<typename T,typename... Args>
		T& AddComponent(Args&&...args) {
			VULCANITE_CORE_ASSERT(!HasComponent<T>(), "Entity already has component!");
			return m_Scene->GetRegistry().emplace<T>(m_Handle, std::forward<Args>(args)...);
		}

		template<typename T>
		T& GetComponent() {
			VULCANITE_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
			return m_Scene->GetRegistry().get<T>(m_Handle);
		}

		template<typename T>
		bool HasComponent() const {
			return m_Scene != nullptr && m_Scene->GetRegistry().all_of<T>(m_Handle);
		}

		template<typename T>
		bool RemoveComponent() {
			return HasComponent<T>() && m_Scene->GetRegistry().remove<T>(m_Handle) > 0;
		}

		bool IsValid() const;

		bool operator==(const Entity& other) const;
		bool operator!=(const Entity& other) const;

		operator entt::entity() const {
			return m_Handle;
		}

		operator bool() const {
			return IsValid();
		}

		entt::entity GetHandle() const;
		Scene* GetScene() const;

	private:
		entt::entity m_Handle{ entt::null };
		Scene* m_Scene = nullptr;
	};
}