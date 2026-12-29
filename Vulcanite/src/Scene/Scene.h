#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>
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

		// ===== 编辑器 dirty 状态(运行时,不写入 .vucs)=====
		// 创建/删除实体、修改 Scene 名以及 Inspector 编辑会标脏;保存成功或反序列化完成会清脏。
		bool IsDirty() const { return m_Dirty; }
		// 每次真实内容修改调用 MarkDirty:同时递增编辑版本号,撤销历史据此判断是否需要取快照。
		void MarkDirty() { ++m_EditRevision; m_Dirty = true; }
		void MarkSaved() { m_Dirty = false; }
		// 只同步脏标记(例如撤销/重做后按历史基线修正),不代表内容变化,不递增编辑版本号。
		void SetDirtyFlag(bool dirty) { m_Dirty = dirty; }
		uint64_t GetEditRevision() const { return m_EditRevision; }

		// 渲染队列:所有可见 Sprite,按 (SortingLayer, OrderInLayer) 从小到大 = 从底到顶。
		// RenderLayer 画场景、GPU 拾取构建 PickBatch 共用这同一份顺序,保证"看到什么就点到什么"。
		std::vector<entt::entity> BuildRenderQueue() const;

		// ===== 场景相机(CameraComponent 挂在 Entity 上)=====
		// 返回第一个 CameraComponent::Primary == true 的实体;没有则返回 entt::null。
		entt::entity GetPrimaryCameraEntity() const;

		// view = inverse(相机的平移 * 旋转)   (相机自己的 TransformComponent,忽略 Scale)
		glm::mat4 GetCameraView(entt::entity camera) const;

		// viewProj = ortho(view) * view;aspect = 渲染目标宽/高(如 ViewPortWidth/ViewPortHeight)。
		// 只实现正交投影(ProjectionType::Perspective 暂未支持)。
		glm::mat4 GetCameraViewProjection(entt::entity camera, float aspect) const;

	private:
		entt::registry m_Registry;
		std::string m_Name;
		std::string m_FilePath;
		UUID m_UUID;
		bool m_Dirty = false;
		uint64_t m_EditRevision = 0;
	};
}
