#include <imgui.h>

#include "Core/Assert.h"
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
	ImGui::Begin("Hello vulcanite");
	ImGui::End();
}