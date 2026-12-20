#pragma once
#include <string>

#include <entt/entt.hpp>

#include "Core/UUID.h"

namespace Vulcanite {
	class Entity;

	class Scene {
	public:
		Scene() = default;
		virtual ~Scene();

		Entity CreateEntity(const std::string& name = "Entity");
		void DestroyEntity(Entity entity);

		entt::registry& GetRegistry();
		const entt::registry& GetRegistry() const;

	private:
		entt::registry m_Registry;
		std::string m_Name;
		std::string m_FilePath;
		UUID m_UUID;
	};
}