#pragma once

#include <GLFW/glfw3.h>

#include "Core/Base.h"
#include "Core/Window.h"

#include "Renderer/GraphicsContext.h"

namespace Vulcanite {
	class WindowsWindow :public Window {
	public:
		WindowsWindow(const WindowProps& props);
		virtual ~WindowsWindow();

		void OnUpdate() override;

		inline unsigned int GetWidth() const override { return m_Data.Width; }
		inline unsigned int GetHeight() const override { return m_Data.Height; }

		inline GraphicsContext* GetGraphicsContext() override { return m_Context.get(); }

		// Window attributes
		inline void SetEventCallback(const EventCallbackFn& callback) override { m_Data.EventCallback = callback; }
		void SetVSync(bool enabled) override;
		bool IsVSync() const override;

		// 光标捕获:记录光标位置并隐藏/锁定鼠标;松开时恢复显示并回到记录的位置
		void SetCursorCaptured(bool captured) override;
	private:
		virtual void Init(const WindowProps& props);
		virtual void Shutdown();

	private:
		GLFWwindow* m_Window;
		Scope<GraphicsContext> m_Context;

		struct WindowData {

			std::string Title;
			unsigned int Width, Height;
			bool VSync;

			EventCallbackFn EventCallback;
		};

		WindowData m_Data;

		// 光标捕获状态:进入捕获时记录光标在窗口内容区的位置,退出时回到该位置
		bool m_CursorCaptured = false;
		double m_SavedCursorX = 0.0;
		double m_SavedCursorY = 0.0;
	};
}