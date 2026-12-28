#pragma once

// 编辑器内部 ImGui drag-and-drop payload 类型。
// FileManager 的 .vucs 文件行是拖拽源,ViewPortWindow 的图像区域是拖放目标。
namespace EditorDragDrop {
	inline constexpr const char* kSceneFilePayload = "VUCSCENE";
}
