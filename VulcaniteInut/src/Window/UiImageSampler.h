#pragma once

#include <cstdint>

#include <imgui.h>

#include "Core/TextureFilter.h"

// 让单张 ImGui 图片按指定纹理过滤模式绘制。
//
// ImGui 的 Vulkan 后端默认把所有界面图片都绑定到线性采样器;而引擎的 Texture2D
// 有自己的「线性 / 最近邻」采样设置。窗口预览直接用 ImGui 图片显示纹理时,
// 需要按纹理的过滤模式临时切换采样器,否则最近邻像素画在预览里会变糊。
//
// ImGui 1.93 的 Vulkan 后端提供标准的 DrawCallback_SetSamplerNearest / Linear:
// 它们在绘制命令里绑定对应的采样器描述符。这里在绘制该图片前切换到最近邻,
// 绘制后立即恢复线性,不会影响字体、图标或其它界面图片。
namespace UiImageSampler {
	inline void AddImage(ImDrawList* drawList, uint64_t textureId,
		const ImVec2& pMin, const ImVec2& pMax,
		const ImVec2& uvMin, const ImVec2& uvMax,
		Vulcanite::TextureFilterMode filterMode) {
		if (drawList == nullptr || textureId == 0) {
			return;
		}
		const ImGuiPlatformIO& platformIo = ImGui::GetPlatformIO();
		const ImDrawCallback nearestCallback = platformIo.DrawCallback_SetSamplerNearest;
		const ImDrawCallback linearCallback = platformIo.DrawCallback_SetSamplerLinear;
		const bool useNearest = filterMode == Vulcanite::TextureFilterMode::Nearest
			&& nearestCallback != nullptr && linearCallback != nullptr;

		if (useNearest) {
			drawList->AddCallback(nearestCallback, nullptr);
		}
		drawList->AddImage(static_cast<ImTextureID>(textureId), pMin, pMax, uvMin, uvMax);
		if (useNearest) {
			// 恢复后端默认的线性采样,避免后续 UI 图片/文字也变成最近邻。
			drawList->AddCallback(linearCallback, nullptr);
		}
	}
}
