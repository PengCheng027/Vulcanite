#pragma once

// 编辑器内部 ImGui drag-and-drop payload 类型。
//  - .vucs 文件行 → ViewPortWindow 图像区域(加载场景)
//  - 图片文件行   → Sprite2DNode 的 Texture 2D 区域(设置精灵纹理)
namespace EditorDragDrop {
	inline constexpr const char* kSceneFilePayload = "VUCSCENE";
	inline constexpr const char* kImageFilePayload = "VUCIMAGE";
}
