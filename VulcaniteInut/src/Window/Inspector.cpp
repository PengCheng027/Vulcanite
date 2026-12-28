#include <imgui.h>

#include "EditorLayer.h"            // SelectedEntity
#include "Node/NodeLibrary.h"
#include "Scene/Entity.h"
#include "Scene/SceneManager.h"
#include "Window/Inspector.h"

InspectorWindow::InspectorWindow(Vulcanite::SceneManager& scenes, NodeLibrary& nodeLibrary,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes), m_NodeLibrary(&nodeLibrary) {
}

InspectorWindow::~InspectorWindow() {

}

void InspectorWindow::DrawWindowList() {
    // 右上角只保留 dock node 的关闭按钮 ×(BeginWindow 临时隐藏了标签上的小 ×)。
    if (!BeginWindow()) {
        ImGui::End();
        return;
    }

    if (m_Scenes != nullptr) {
        Vulcanite::Scene* scene = m_Scenes->GetActiveScene();
        if (scene != nullptr && SelectedEntity != entt::null && scene->GetRegistry().valid(SelectedEntity)) {
            // Inspector 不再判断实体上挂了哪些组件、也不判断 NodeType:
            // 找到创建该实体的 Node 原型,由对应派生类的 DrawInspectors 绘制自己的控件。
            const Node* nodeType = m_NodeLibrary != nullptr ? m_NodeLibrary->FindNodeType(*scene, SelectedEntity) : nullptr;
            if (nodeType != nullptr) {
                if (nodeType->DrawInspectors(*scene, Vulcanite::Entity(SelectedEntity, scene))) {
                    scene->MarkDirty();   // 本次有控件修改了场景数据
                }
            } else {
                ImGui::TextUnformatted("No node type registered for this entity");
            }
        } else {
            ImGui::TextUnformatted("No entity selected");
        }
    }

    ImGui::End();
}
