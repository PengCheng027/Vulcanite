#pragma once
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "Core/UUID.h"

namespace Vulcanite {
	class Entity;

	class Scene {
	public:
		Scene(const std::string& name = "DefaultScene");
		virtual ~Scene();

		Entity CreateEntity(const std::string& name = "Entity");
		void DestroyEntity(Entity entity);

		entt::registry& GetRegistry();
		const entt::registry& GetRegistry() const;

		const std::string& GetName() const;
		void SetName(const std::string& name);

		UUID GetUUID() const;

		const std::string& GetFilePath() const;
		void SetFilePath(const std::string& filePath);

		// 渲染队列:所有可见 Sprite,按 (SortingLayer, OrderInLayer) 从小到大 = 从底到顶。
		// RenderLayer 画场景、GPU 拾取构建 PickBatch 共用这同一份顺序,保证"看到什么就点到什么"。
		std::vector<entt::entity> BuildRenderQueue() const;

	private:
		entt::registry m_Registry;
		std::string m_Name;
		std::string m_FilePath;
		UUID m_UUID;
	};
}