#pragma once

#include "Scene/Entity.h"

namespace Vulcanite {
	class Scene;
}

// Sprite2D / AnimationPlayer 节点共用的 Inspector 绘制:
//  - Sprite Renderer:颜色(有纹理时禁用)、Visible、Sorting Layer、Order In Layer;
//  - Texture 2D:图片拖放、路径、清除、采样方式(线性/最近邻),以及可选的手动 UV 区域编辑。
namespace SpriteInspector {
	bool DrawSpriteRenderer(Vulcanite::Scene& scene, Vulcanite::Entity entity);
	bool DrawTexture2D(Vulcanite::Scene& scene, Vulcanite::Entity entity, bool showUVRegionEditor);
}
