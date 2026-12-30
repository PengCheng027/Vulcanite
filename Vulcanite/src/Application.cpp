#include <filesystem>

#include <GLFW/glfw3.h>

#include "Core/VulLog.h"
#include "Core/Timestep.h"

#include "Renderer/Renderer.h"

#include "Application.h"

namespace Vulcanite {
	Application* Application::s_Instance = nullptr;

	Application::Application(const ApplicationSpecification& specification)
		:m_Specification(specification) {
		VULCANITE_CORE_ASSERT(!s_Instance, "Application already exists");
		s_Instance = this;

		if (!m_Specification.WorkingDirectiory.empty()) {
			std::filesystem::current_path(m_Specification.WorkingDirectiory);
		}

		m_Window = std::unique_ptr<Window>(Window::Create(m_Specification.Name));
		m_Window->SetEventCallback(BIND_EVENT_FN(Application::OnEvent));

		Renderer::Init();
		m_ImGuiLayer = new ImGuiLayer();
		PushLayer(m_ImGuiLayer);
	}

	Application:: ~Application() {
		// 层即将销毁,先断开可能引用层内对象的关闭请求回调,避免退出阶段悬空调用。
		m_CloseRequestHandler = nullptr;

		// 1) 先让所有层 OnDetach 并销毁。
		//    必须在 s_Instance 清空、窗口/渲染器销毁之前做:
		//    层的 OnDetach 里可能还要用 Application::Get() / GetWindow() / GraphicsContext。
		m_LayerStack.Clear();
		m_ImGuiLayer = nullptr;   // ImGuiLayer 也是作为普通层被删除的,避免悬空指针

		// 2) 销毁渲染器资源(默认管线等),此时窗口/上下文仍存活
		Renderer::ShutDown();

		// 3) 最后清空单例;随后成员按声明逆序析构(窗口 → 图形上下文等)
		s_Instance = nullptr;
	}

	void Application::PushLayer(Layer* layer) {
		m_LayerStack.PushLayer(layer);
		layer->OnAttach();
	}

	void Application::PushOverlay(Layer* layer) {
		m_LayerStack.PushOverlay(layer);
		layer->OnAttach();
	}

	// WindowsWindow's mData.EventCallback bind this function
	void Application::OnEvent(Event& e) {
		EventDispatcher dispathcher(e);
		// make sure the event is'n WindowCloseEvent
		dispathcher.Dispatch<WindowCloseEvent>(BIND_EVENT_FN(Application::OnWindowClosed));

		for (auto it = m_LayerStack.end(); it != m_LayerStack.begin();) {
			(*--it)->OnEvent(e);
			if (e.Handled)
				break;
		}
	}

	void Application::Run() {
		// 帧计时:用 glfwGetTime() 计算每帧间隔(DeltaTime)
		while (m_Running) {
			float time = (float)glfwGetTime();
			Timestep timestep = time - m_LastFrameTime;
			m_LastFrameTime = time;

			for (Layer* layer : m_LayerStack) {
				layer->OnUpdate(timestep);
			}

			m_ImGuiLayer->Begin();
			for (Layer* layer : m_LayerStack) {
				layer->OnImGuiRender();
			}
			m_ImGuiLayer->End();

			m_Window->OnUpdate();
		}
	}

	bool Application::OnWindowClosed(WindowCloseEvent& e) {
		RequestClose();
		return true;
	}

	void Application::RequestClose() {
		if (m_CloseRequestHandler && !m_CloseRequestHandler()) {
			return;   // 关闭请求被拦截(例如用户在未保存场景确认框里选择了取消)
		}
		m_Running = false;
	}
}
