#include "Core/VulLog.h"

#include "Application.h"

#include "EditorLayer.h"
#include "RenderLayer.h"

// 独立可执行项目入口:目前只验证"能起窗口 + 跑主循环"。
// 后续可以在这里 PushLayer 自己的示例层(或接 ImGuiLayer)。
int main() {
	Vulcanite::Log::Init();

	{
		Vulcanite::Scene scene;
		Vulcanite::Application app;
		app.PushLayer(new EditorLayer());
		app.PushLayer(new RenderLayer(scene));
		app.Run();
	}

	Vulcanite::Log::Shutdown();
	return 0;
}
