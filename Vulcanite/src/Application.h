#pragma once

#include <functional>
#include <memory>
#include <utility>

#include "Core/Assert.h"
#include "Core/Window.h"
#include "Core/Layer.h"
#include "Core/LayerStack.h"

#include "Events/ApplicationEvent.h"

#include "ImGui/ImGuiLayer.h"

namespace Vulcanite {
	struct ApplicationCommandLineArgs {
		int Count = 0;
		char** Args = nullptr;

		const char* operator[](int index) const {
			VULCANITE_CORE_ASSERT(index < 0, "index must greate than 0");
			return Args[index];
		}
	};

	struct ApplicationSpecification {
		std::string Name = "Vulcanite Application";
		std::string WorkingDirectiory;
		ApplicationCommandLineArgs CommandLineArgs;
	};

	class Application {
	public:
		Application(const ApplicationSpecification& specification = {});
		virtual ~Application();

		void OnEvent(Event& e);

		void Run();

		void PushLayer(Layer* layer);
		void PushOverlay(Layer* layer);

		inline static Application& Get() { return *s_Instance; }
		inline Window& GetWindow() { return *m_Window; }
		inline ImGuiLayer* GetImGuiLayer() { return m_ImGuiLayer; }
		inline void Close() { RequestClose(); }

		// 关闭请求拦截:回调返回 true 表示允许退出,返回 false 表示暂不退出
		// (例如编辑器弹出"存在尚未保存的场景"确认框)。
		using CloseRequestHandler = std::function<bool()>;
		void SetCloseRequestHandler(CloseRequestHandler handler) {
			m_CloseRequestHandler = std::move(handler);
		}
	private:
		void RequestClose();
		bool OnWindowClosed(WindowCloseEvent& e);
		ApplicationSpecification m_Specification;
		Scope<Window> m_Window;
		bool m_Running = true;
		float m_LastFrameTime = 0.0f;
		CloseRequestHandler m_CloseRequestHandler;
		LayerStack m_LayerStack;

		ImGuiLayer* m_ImGuiLayer = nullptr;

		static Application* s_Instance;
	};

	Application* CreateApplication(ApplicationCommandLineArgs args);
}
