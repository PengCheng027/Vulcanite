#pragma once

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>
#include <entt/entt.hpp>

namespace Vulcanite {
	class Scene;

	// GPU 拾取用的顶点:世界坐标 + 贴图坐标(为将来的纹理 alpha 判定预留) + 本次拾取的实体序号
	struct PickVertex {
		glm::vec2 Position;
		glm::vec2 UV;
		int32_t   EntityId;    // 1..N;0 保留给"没有命中"
	};
	static_assert(sizeof(PickVertex) == 20, "PickVertex 必须与 shader_pick.vert 的顶点布局严格一致");

	// 一次拾取提交所需的全部 CPU 数据:
	//   Vertices/Indices  → 交给 GPU 的光栅化几何(按渲染队列顺序,从底到顶)
	//   Targets[id - 1]   → 读回的 ID → 实体(仅本次拾取有效)
	struct PickBatch {
		std::vector<PickVertex> Vertices;
		std::vector<uint32_t>   Indices;
		std::vector<entt::entity> Targets;
	};

	// 从 Scene 构建拾取批次:只包含 BuildRenderQueue() 里(可见、已排序)的 Sprite;
	// 顺序与 RenderLayer 的绘制顺序完全一致,后画的(更上面的)会覆盖先画的 ID。
	PickBatch BuildPickBatch(Scene& scene);
}
