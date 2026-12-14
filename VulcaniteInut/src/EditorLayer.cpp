#include <imgui.h>

#include "Core/Assert.h"

#include "Application.h"

#include "EditorLayer.h"

EditorLayer::EditorLayer(const std::string& name)
	:Layer(name){

}

EditorLayer::~EditorLayer() {

}

void EditorLayer::OnAttach() {

}

void EditorLayer::OnDetach() {

}

void EditorLayer::OnUpdate(Vulcanite::Timestep ts) {

}

void EditorLayer::OnEvent(Vulcanite::Event& event) {
	
}

void EditorLayer::OnImGuiRender() {
    ImGui::BeginMainMenuBar();
    if (ImGui::BeginMenu("文件")) {
        if (ImGui::MenuItem("退出")) { Vulcanite::Application::Get().Close(); }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("工具")) {
        ImGui::MenuItem("控制台");
        ImGui::EndMenu();
    }

    ImGui::EndMainMenuBar();

    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);

    ImGui::Begin("ViewPort");
    ImGui::End();

    ImGui::Begin("Panel");
    ImGui::End();
}