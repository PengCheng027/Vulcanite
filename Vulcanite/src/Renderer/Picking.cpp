#include "Renderer/Picking.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"

namespace Vulcanite {
	PickBatch BuildPickBatch(Scene& scene) {
		PickBatch batch;

		auto& registry = scene.GetRegistry();
		auto view = registry.view<TransformComponent, SpriteRendererComponent>();

		int32_t nextId = 1;   // 0 保留给"没有命中"

		// 渲染队列 = 从底到顶;GPU 按同样顺序画 ID,后画的覆盖先画的 → 读到的就是最上面那个
		for (entt::entity e : scene.BuildRenderQueue()) {
			auto& transform = view.get<TransformComponent>(e);

			const glm::mat4 m = transform.GetTransform();
			const glm::vec3 corners[4] = {
				{ -0.5f, -0.5f, 0.0f },
				{  0.5f, -0.5f, 0.0f },
				{  0.5f,  0.5f, 0.0f },
				{ -0.5f,  0.5f, 0.0f },
			};

			const uint32_t base = static_cast<uint32_t>(batch.Vertices.size());
			for (int i = 0; i < 4; ++i) {
				const glm::vec4 world = m * glm::vec4(corners[i], 1.0f);
				batch.Vertices.push_back(PickVertex{
					glm::vec2(world.x, world.y),
					glm::vec2(0.0f, 0.0f),   // UV:当前无贴图,先占位;以后有纹理时用于 alpha 判定
					nextId
				});
			}

			batch.Indices.insert(batch.Indices.end(), { base, base + 1, base + 2, base + 2, base + 3, base });
			batch.Targets.push_back(e);
			++nextId;
		}

		return batch;
	}
}
