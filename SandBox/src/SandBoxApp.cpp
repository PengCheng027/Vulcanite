#include "Core/EntryPoint.h"
#include "SandBoxLayer.h"

class SandBoxApp :public Vulcanite::Application {
public:
	SandBoxApp(const Vulcanite::ApplicationSpecification& spec)
		:Application(spec) {
		PushLayer(new Vulcanite::SandBoxLayer());
	}
};

Vulcanite::Application* Vulcanite::CreateApplication(ApplicationCommandLineArgs args) {
	ApplicationSpecification spec;
	spec.Name = "SandBox";
	spec.CommandLineArgs = args;

	return new SandBoxApp(spec);
}
