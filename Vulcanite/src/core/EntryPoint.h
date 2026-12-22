#pragma once

#include "Core/VulLog.h"
#include "Core/Base.h"

#include "Application.h"

extern Vulcanite::Application* Vulcanite::CreateApplication(ApplicationCommandLineArgs args);

int main(int argc, char** argv) {
	Vulcanite::Log::Init();
	auto app = Vulcanite::CreateApplication({ argc,argv });
	app->Run();
	Vulcanite::Log::Shutdown();
	delete app;

	return 0;
}