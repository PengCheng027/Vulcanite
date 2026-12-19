#pragma once

#include <functional>

#include "Events/Event.h"

namespace Vulcanite {
	class GraphicsContext;

	struct WindowProps {
		std::string Title;
		unsigned int Width;
		unsigned int Height;

		WindowProps(const std::string& title = "Vulcanite Engine",
			unsigned int width = 1280,
			unsigned int height = 720)
			:Title(title), Width(width), Height(height) {

		}
	};

	class Window {
	public:
		using EventCallbackFn = std::function<void(Event&)>;

		virtual ~Window() {}

		virtual void OnUpdate() = 0;

		virtual unsigned int GetWidth() const = 0;
		virtual unsigned int GetHeight() const = 0;

		// 图形上下文(平台无关接口):应用/编辑器层通过它访问渲染能力,
		// 不直接依赖具体后端(VulkanContext / D3D 上下文)。
		virtual GraphicsContext* GetGraphicsContext() = 0;

		// Width attributes
		virtual void SetEventCallback(const EventCallbackFn& callback) = 0;
		virtual void SetVSync(bool enabled) = 0;
		virtual bool IsVSync() const = 0;

		// 光标捕获(用于中键拖拽平移相机等):
		//   captured = true  → 记录当前光标在窗口内容区的位置,然后隐藏并锁定光标;
		//   captured = false → 恢复显示光标,并把光标放回记录的位置。
		virtual void SetCursorCaptured(bool captured) = 0;

		static Window* Create(const WindowProps& props = WindowProps());
	};
}