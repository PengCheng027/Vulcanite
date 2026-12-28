#include <imgui.h>

#include "EditorLayer.h"            // SelectedEntity
#include "Node/NodeLibrary.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/SceneManager.h"
#include "Window/CreateNode.h"
#include "Window/Hierarchy.h"

HierarchyWindow::HierarchyWindow(Vulcanite::SceneManager& scenes, NodeLibrary& nodeLibrary, CreateNodeWindow& createNodeWindow,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes), m_NodeLibrary(&nodeLibrary), m_CreateNodeWindow(&createNodeWindow) {
}

HierarchyWindow::~HierarchyWindow() {

}

void HierarchyWindow::DrawWindowList() {
    // 右上角只保留 dock node 的关闭按钮 ×(BeginWindow 临时隐藏了标签上的小 ×)。
    if (!BeginWindow()) {
        ImGui::End();
        return;
    }
    if (m_Scenes != nullptr) {
        if (Vulcanite::Scene* scene = m_Scenes->GetActiveScene()) {
            // ===== 工具栏:加号按钮(自绘,保证 "+" 在按钮内几何居中),悬停提示"添加子元素" =====
            const ImVec4 toolbarBg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
            const ImVec4 hoverBg{ toolbarBg.x + 0.09f, toolbarBg.y + 0.09f, toolbarBg.z + 0.10f, toolbarBg.w };
            const ImVec4 activeBg{ toolbarBg.x + 0.15f, toolbarBg.y + 0.15f, toolbarBg.z + 0.16f, toolbarBg.w };

            const ImVec2 buttonSize(30.0f, 30.0f);
            const ImVec2 buttonPos = ImGui::GetCursorScreenPos();
            const bool addClicked = ImGui::InvisibleButton("##hierarchy_add", buttonSize);
            const bool addHovered = ImGui::IsItemHovered();
            const bool addActive = ImGui::IsItemActive();

            if (addHovered) {
                ImGui::SetTooltip("添加子元素");
            }

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            if (addHovered || addActive) {
                drawList->AddRectFilled(buttonPos,
                    ImVec2(buttonPos.x + buttonSize.x, buttonPos.y + buttonSize.y),
                    ImGui::GetColorU32(addActive ? activeBg : hoverBg), 4.0f);
            }

            // "+" 用十字线自绘:横线中心 y = 竖线中心 x = 按钮几何中心 → 上下左右严格居中
            const ImVec2 center(buttonPos.x + buttonSize.x * 0.5f, buttonPos.y + buttonSize.y * 0.5f);
            const float arm = 8.0f;         // 臂长:总长 16px
            const float thickness = 3.0f;   // 线宽
            const ImU32 iconColor = ImGui::GetColorU32(ImGuiCol_Text);
            drawList->AddLine(ImVec2(center.x - arm, center.y), ImVec2(center.x + arm, center.y), iconColor, thickness);
            drawList->AddLine(ImVec2(center.x, center.y - arm), ImVec2(center.x, center.y + arm), iconColor, thickness);

            // ===== 点击 + :显示 CreateNodeWindow(普通窗口,由 App 集中管理,不进「窗口」菜单) =====
            if (addClicked && m_CreateNodeWindow != nullptr) {
                m_CreateNodeWindow->Open();
            }

            ImGui::Separator();

            // ===== 实体列表:每行 = 创建节点时的图标 + Tag(与 CreateNodeWindow 同一张纹理) =====
            const float rowHeight = 26.0f;
            const float iconSize = 16.0f;
            const float rowWidth = ImGui::GetContentRegionAvail().x;

            entt::entity pendingDelete = entt::null;   // 遍历结束后再删,避免销毁正在遍历的 view 元素

            auto view = scene->GetRegistry().view<Vulcanite::TagComponent>();
            for (entt::entity e : view) {
                const std::string& tag = view.get<Vulcanite::TagComponent>(e).Tag;

                ImGui::PushID(static_cast<int>(e));
                const ImVec2 rowTopLeft = ImGui::GetCursorScreenPos();
                const bool clicked = ImGui::InvisibleButton("##hierarchy_entity", ImVec2(rowWidth, rowHeight));
                const bool hovered = ImGui::IsItemHovered();
                if (clicked) {
                    SelectedEntity = e;
                }

                const bool selected = (SelectedEntity == e);
                const ImVec2 rowBottomRight(rowTopLeft.x + rowWidth, rowTopLeft.y + rowHeight);
                if (selected) {
                    drawList->AddRectFilled(rowTopLeft, rowBottomRight, ImGui::GetColorU32(ImGuiCol_Header), 3.0f);
                } else if (hovered) {
                    drawList->AddRectFilled(rowTopLeft, rowBottomRight, ImGui::GetColorU32(ImGuiCol_HeaderHovered), 3.0f);
                }

                // 按实体查回创建它时使用的 Node 原型,读取该类型自己的 16×16 图标纹理
                const Node* nodeType = m_NodeLibrary != nullptr ? m_NodeLibrary->FindNodeType(*scene, e) : nullptr;
                const uint64_t iconTexture = nodeType != nullptr ? nodeType->GetIconTextureID() : 0;
                const ImVec2 iconTopLeft(rowTopLeft.x + 8.0f, rowTopLeft.y + (rowHeight - iconSize) * 0.5f);
                if (iconTexture != 0) {
                    drawList->AddImage(static_cast<ImTextureID>(iconTexture), iconTopLeft,
                        ImVec2(iconTopLeft.x + iconSize, iconTopLeft.y + iconSize));
                }

                const float textY = rowTopLeft.y + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f;
                drawList->AddText(ImVec2(rowTopLeft.x + 34.0f, textY),
                    ImGui::GetColorU32(ImGuiCol_Text), tag.c_str());

                // ===== 右键该行:弹出上下文菜单 =====
                if (ImGui::BeginPopupContextItem("##hierarchy_entity_context")) {
                    if (ImGui::MenuItem("删除节点")) {
                        pendingDelete = e;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }

                ImGui::PopID();
            }

            // 真正删除延迟到列表遍历结束之后,不破坏 EnTT view 的迭代器
            if (pendingDelete != entt::null) {
                const Vulcanite::Entity entityToDelete(pendingDelete, scene);
                if (SelectedEntity == pendingDelete) {
                    SelectedEntity = entt::null;
                }
                if (m_NodeLibrary != nullptr) {
                    // 虚派发到对应 Node::DeleteNode,随后由 Scene 销毁实体
                    m_NodeLibrary->DeleteNode(*scene, entityToDelete);
                } else {
                    scene->DestroyEntity(entityToDelete);
                }
            }
        }
    }
    ImGui::End();
}
