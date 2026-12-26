#include <imgui.h>

#include "EditorLayer.h"            // SelectedEntity
#include "Node/NodeLibrary.h"
#include "Scene/SceneManager.h"
#include "Window/CreateNode.h"

CreateNodeWindow::CreateNodeWindow(Vulcanite::SceneManager& scenes, NodeLibrary& nodeLibrary,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes), m_NodeLibrary(&nodeLibrary) {
	// 默认隐藏:点击 Hierarchy 的 + 时调用 Open() 才显示
	Close();
}

CreateNodeWindow::~CreateNodeWindow() {

}

void CreateNodeWindow::DrawWindowList() {
    // 每次显示时出现在主视口中央,大小与 Godot 的创建节点对话框近似
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 center(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                        viewport->WorkPos.y + viewport->WorkSize.y * 0.5f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(600.0f, 440.0f), ImGuiCond_Appearing);

    if (!BeginWindow()) {
        ImGui::End();
        return;
    }

    Vulcanite::Scene* scene = m_Scenes != nullptr ? m_Scenes->GetActiveScene() : nullptr;
    if (scene == nullptr) {
        ImGui::TextUnformatted("没有活动场景");
        ImGui::End();
        return;
    }

    if (m_NodeLibrary == nullptr) {
        ImGui::TextUnformatted("节点库未初始化");
        ImGui::End();
        return;
    }

    // 列表内容完全来自 NodeLibrary:名称 / 描述 / 图标 / 创建逻辑都在 Node 派生类里。
    const auto& nodeTypes = m_NodeLibrary->GetNodeTypes();
    if (nodeTypes.empty()) {
        ImGui::TextUnformatted("没有可创建的节点类型");
        ImGui::End();
        return;
    }

    if (m_SelectedNode == nullptr) {
        m_SelectedNode = nodeTypes.front().get();
    }

    // ===== 选项列表:每行 = 左侧图标 + 名称,点击只改变选择,不创建实体 =====
    ImGui::BeginChild("##create_node_list", ImVec2(0.0f, -160.0f), ImGuiChildFlags_Borders);
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float rowHeight = 26.0f;
        const float iconSize = 16.0f;
        const float rowWidth = ImGui::GetContentRegionAvail().x;

        for (size_t i = 0; i < nodeTypes.size(); ++i) {
            const Node* node = nodeTypes[i].get();
            if (node == nullptr) {
                continue;
            }

            ImGui::PushID(static_cast<int>(i));

            const ImVec2 rowTopLeft = ImGui::GetCursorScreenPos();
            const bool clicked = ImGui::InvisibleButton("##node_row", ImVec2(rowWidth, rowHeight));
            const bool hovered = ImGui::IsItemHovered();
            if (clicked) {
                m_SelectedNode = node;   // 只选中,不创建
            }

            const bool selected = (m_SelectedNode == node);
            const ImVec2 rowBottomRight(rowTopLeft.x + rowWidth, rowTopLeft.y + rowHeight);
            if (selected) {
                drawList->AddRectFilled(rowTopLeft, rowBottomRight, ImGui::GetColorU32(ImGuiCol_Header), 3.0f);
            } else if (hovered) {
                drawList->AddRectFilled(rowTopLeft, rowBottomRight, ImGui::GetColorU32(ImGuiCol_HeaderHovered), 3.0f);
            }

            // 图标是 Aseprite 绘制的 16×16 单色纹理,由 Node 自己加载并注册给 ImGui。
            const uint64_t iconTexture = node->GetIconTextureID();
            const ImVec2 iconTopLeft(rowTopLeft.x + 8.0f, rowTopLeft.y + (rowHeight - iconSize) * 0.5f);
            if (iconTexture != 0) {
                drawList->AddImage(static_cast<ImTextureID>(iconTexture), iconTopLeft,
                    ImVec2(iconTopLeft.x + iconSize, iconTopLeft.y + iconSize));
            }

            // 文字在图标右侧,垂直居中
            const float textY = rowTopLeft.y + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f;
            drawList->AddText(ImVec2(rowTopLeft.x + 34.0f, textY),
                ImGui::GetColorU32(ImGuiCol_Text), node->GetName().c_str());

            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    // ===== 描述区:显示当前选中类型的说明 =====
    ImGui::SeparatorText("描述:");
    ImGui::BeginChild("##create_node_desc", ImVec2(0.0f, 78.0f), ImGuiChildFlags_Borders);
    ImGui::TextWrapped("%s", m_SelectedNode != nullptr ? m_SelectedNode->GetDescription().c_str() : "");
    ImGui::EndChild();

    // ===== 底部按钮:创建 / 取消 —— 创建时只调用 NodeLibrary,不按节点类型分支 =====
    const float buttonWidth = 150.0f;
    const float buttonSpacing = 24.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
        (ImGui::GetContentRegionAvail().x - (buttonWidth * 2.0f + buttonSpacing)) * 0.5f);

    if (ImGui::Button("创建", ImVec2(buttonWidth, 0.0f))) {
        if (m_SelectedNode != nullptr) {
            // 真正的创建逻辑在对应 Node 派生类的 AddNode() 里(经 NodeLibrary 虚派发)
            Vulcanite::Entity entity = m_NodeLibrary->CreateNode(*m_SelectedNode, *scene);
            if (entity) {
                SelectedEntity = entity.GetHandle();   // 新建后立即选中
                Close();                               // 关闭 CreateNode 窗口
            }
        }
    }
    ImGui::SameLine(0.0f, buttonSpacing);
    if (ImGui::Button("取消", ImVec2(buttonWidth, 0.0f))) {
        Close();
    }

    ImGui::End();
}
