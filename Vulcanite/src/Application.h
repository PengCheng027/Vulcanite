#pragma once

#include <memory>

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
		inline void Close() { m_Running = false; }
	private:
		bool OnWindowClosed(WindowCloseEvent& e);
		ApplicationSpecification m_Specification;
		Scope<Window> m_Window;
		bool m_Running = true;
		float m_LastFrameTime = 0.0f;
		LayerStack m_LayerStack;

		ImGuiLayer* m_ImGuiLayer = nullptr;

		static Application* s_Instance;
	};

	Application* CreateApplication(ApplicationCommandLineArgs args);
}