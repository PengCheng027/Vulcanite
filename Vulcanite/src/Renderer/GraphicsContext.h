#pragma once

#include <cstdint>

#include "Core/Base.h"

namespace Vulcanite {
	struct PickBatch;
	class Texture2D;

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

		// 等待 GPU 完成已提交的工作。释放可能仍被 GPU 使用的资源(纹理/材质描述符等)前调用。
		virtual void WaitIdle() = 0;

		// 把一张已经由 Texture2D::Create(path) 创建好的纹理注册给 ImGui,
		// 返回可直接作为 ImTextureID 使用的 64 位值(0 = 失败)。
		// 这里不重新加载/上传图像:图像与视图由 Texture2D 持有,GraphicsContext 只负责
		// 把它的 ImageView 注册成 ImGui 的 sampled-image 描述符。
		// GraphicsContext 持有该 Texture2D 的 Ref 直到上下文销毁(晚于 GPU waitIdle),
		// 避免窗口/UI 对象先析构时释放 GPU 仍在采样的纹理。
		virtual uint64_t RegisterImGuiTexture(const Ref<Texture2D>& texture) = 0;

		// ===== GPU 拾取(鼠标点击选对象)=====
		// 把 batch 里的几何按当前相机投影渲染进 R32_UINT 的 ID 目标,再读回 (px,py) 处的一个像素。
		// px/py 为离屏目标的实际像素坐标(左上角为原点);返回本次 batch 的实体序号 1..N,0 = 未命中。
		// 仅做一次性的 GPU 提交(阻塞到读回完成),不改变场景的最终颜色输出。
		virtual uint32_t PickPixel(uint32_t px, uint32_t py, const PickBatch& batch) = 0;

		static Scope<GraphicsContext> Create(void* windowHandle = nullptr);
	};
}
