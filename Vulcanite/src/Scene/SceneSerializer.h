#pragma once

#include <string>

namespace Vulcanite {
	class Scene;

	// 场景的 JSON 序列化/反序列化。
	// 文件格式:
	//   { "version": 1, "scene": { "name": "..." }, "entities": [ { ... } ] }
	// 只保存实例数据:UUID / Tag / NodeComponent / Transform / SpriteRenderer / Camera;
	// 不保存 entt handle、Node 原型指针、纹理 / ImGui id 等运行时数据。
	class SceneSerializer {
	public:
		explicit SceneSerializer(Scene& scene);

		// 把场景写到 JSON 文件;成功返回 true。
		bool Serialize(const std::string& filePath) const;

		// 从 JSON 文件恢复场景当前内容(成功时替换现有实体),成功返回 true。
		// 失败时返回 false,且场景可能只恢复了部分内容(SceneManager::LoadScene 会在
		// 新建的临时 Scene 上调用,失败时丢弃,不会破坏当前活动场景)。
		bool Deserialize(const std::string& filePath);

	private:
		Scene* m_Scene = nullptr;
	};
}
