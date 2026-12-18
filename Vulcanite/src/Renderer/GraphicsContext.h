#pragma once

#include <cstdint>

#include "Core/Base.h"

namespace Vulcanite {
	// 图形上下文抽象:与具体图形 API(Vulkan / D3D...)无关。
	// 应用/编辑器层只通过这个接口访问渲染相关的上下文能力。
	class GraphicsContext {
	public:
		virtual ~GraphicsContext() = default;

		virtual void Init(int width = 0, int height = 0) = 0;
		virtual void* GetWindowHandle() const = 0;

		// 每帧执行:渲染 + 呈现(由 Window::OnUpdate 调用)
		virtual void OnFrame() = 0;

		// ===== 离屏 ViewPort 渲染目标(供 UI 层显示场景)=====
		// 默认关闭:场景直接渲染到主交换链/主窗口。
		// 开启后:场景先渲染到离屏纹理,UI 层用纹理句柄显示它(如 ImGui::Image)。
		virtual void SetOffscreenEnabled(bool enabled) = 0;

		// UI 层每帧调用:告诉上下文 ViewPort 需要的像素尺寸(0 会被忽略)。
		// 尺寸变化时由后端重建离屏目标并重新注册纹理。
		virtual void SetViewportSize(uint32_t width, uint32_t height) = 0;

		// 当前离屏目标尺寸(场景相机的投影宽高比应基于它)
		virtual void GetViewportExtent(uint32_t& outWidth, uint32_t& outHeight) const = 0;

		// 离屏纹理句柄(可直接作为 ImGui 的 ImTextureID 使用)。
		// 具体含义由后端决定(Vulkan 为 VkDescriptorSet,D3D 为对应的描述符句柄),
		// 上层只把它当作一个不透明的 64 位 id 传递。
		virtual uint64_t GetViewportTextureId() const = 0;

		static Scope<GraphicsContext> Create(void* windowHandle = nullptr);
	};
}
