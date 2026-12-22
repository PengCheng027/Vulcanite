#include <cmath>
#include <cstdint>

#include <imgui.h>

#include "Core/Assert.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/GraphicsContext.h"
#include "Renderer/Picking.h"

#include "Scene/Components.h"

#include "Application.h"

#include "EditorLayer.h"



EditorLayer::EditorLayer(Vulcanite::SceneManager& scenes, const std::string& name)
	:Layer(name), m_Scenes(&scenes) {

}

EditorLayer::~EditorLayer() {

}

void EditorLayer::OnAttach() {
	// 开启离屏渲染:场景先画到离屏纹理,ViewPort 窗口里用 ImGui::Image 显示。
	// 只通过平台无关的 GraphicsContext 接口访问,不依赖具体图形后端。
	m_GraphicsContext = Vulcanite::Application::Get().GetWindow().GetGraphicsContext();
	if (m_GraphicsContext != nullptr) {
		m_GraphicsContext->SetOffscreenEnabled(true);
	}
}

void EditorLayer::OnDetach() {
	// 注意:此时 Application 已进入析构(s_Instance 早已置空),不能再调用 Application::Get()。
	// 窗口在 Application 的成员里晚于 LayerStack 销毁,所以 OnAttach 里缓存的上下文指针仍有效。
	if (m_GraphicsContext != nullptr) {
		m_GraphicsContext->SetOffscreenEnabled(false);
		m_GraphicsContext = nullptr;
	}
}

void EditorLayer::OnUpdate(Vulcanite::Timestep ts) {
	
}

void EditorLayer::OnEvent(Vulcanite::Event& event) {
	
}

void EditorLayer::OnImGuiRender() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("文件")) {
            if (ImGui::MenuItem("退出")) { Vulcanite::Application::Get().Close(); }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("工具")) {
            ImGui::MenuItem("控制台");
            ImGui::EndMenu();
        }

        ImGui::EndMainMenuBar();
    }

    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);

    ImGui::Begin("ViewPort");
    {
        ViewPortHovered = ImGui::IsWindowHovered();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
		ViewPortWidth = avail.x;
		ViewPortHeight = avail.y;

        Vulcanite::GraphicsContext* ctx = Vulcanite::Application::Get().GetWindow().GetGraphicsContext();
        if (ctx != nullptr && avail.x > 0.0f && avail.y > 0.0f) {
            // ViewPort 尺寸变化时,在这里同步离屏目标(后端内部会重建纹理并重新注册)
            const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
            ctx->SetViewportSize(
                static_cast<uint32_t>(avail.x * scale.x),
                static_cast<uint32_t>(avail.y * scale.y));

            // 不透明的纹理句柄 → 直接作为 ImGui::Image 的 ImTextureID 使用
            const uint64_t tex = ctx->GetViewportTextureId();
            if (tex != 0) {
                ImGui::Image(static_cast<ImTextureID>(tex),
                    avail, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f));

                // ===== GPU 拾取:左键点击 ViewPort =====
                // ImGui::IsItemHovered() 必须紧跟在 Image 之后(它判断的最后一个 item 就是 Image)
                if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && m_Scenes != nullptr) {
                    Vulcanite::Scene* scene = m_Scenes->GetActiveScene();
                    if (scene != nullptr) {
                        uint32_t extentW = 0, extentH = 0;
                        ctx->GetViewportExtent(extentW, extentH);

                        // 鼠标的 ImGui 坐标(逻辑像素)→ 离屏纹理的实际像素(要乘 DisplayFramebufferScale)
                        const ImVec2 imgMin = ImGui::GetItemRectMin();
                        const ImVec2 mouse = ImGui::GetIO().MousePos;
                        const float fx = (mouse.x - imgMin.x) * scale.x;
                        const float fy = (mouse.y - imgMin.y) * scale.y;

                        if (extentW > 0 && extentH > 0 && fx >= 0.0f && fy >= 0.0f &&
                            fx < static_cast<float>(extentW) && fy < static_cast<float>(extentH)) {
                            const uint32_t px = static_cast<uint32_t>(fx);
                            const uint32_t py = static_cast<uint32_t>(fy);

                            // 拾取批次 = 可见、已排序的 Sprite;与 RenderLayer 的绘制顺序一致
                            Vulcanite::PickBatch batch = Vulcanite::BuildPickBatch(*scene);
                            const uint32_t id = m_GraphicsContext->PickPixel(px, py, batch);

                            entt::entity picked = entt::null;   // 0 = 点空 → 清空选择
                            if (id > 0 && id <= batch.Targets.size()) {
                                const entt::entity candidate = batch.Targets[id - 1];
                                if (scene->GetRegistry().valid(candidate)) {
                                    picked = candidate;
                                }
                            }
                            SelectedEntity = picked;
                        }
                    }
                }
            }
        }
    }
    ImGui::End();

    // ===== Hierarchy:列出场景里所有实体,点击选择(与 ViewPort 拾取共用 SelectedEntity)=====
    ImGui::Begin("Hierarchy");
    if (m_Scenes != nullptr) {
        if (Vulcanite::Scene* scene = m_Scenes->GetActiveScene()) {
            auto view = scene->GetRegistry().view<Vulcanite::TagComponent>();
            for (entt::entity e : view) {
                const std::string& tag = view.get<Vulcanite::TagComponent>(e).Tag;
                if (ImGui::Selectable(tag.c_str(), e == SelectedEntity)) {
                    SelectedEntity = e;
                }
            }
        }
    }
    ImGui::End();

    // ===== Inspector:显示/编辑当前选中的实体 =====
    ImGui::Begin("Inspector");
    if (m_Scenes != nullptr) {
        Vulcanite::Scene* scene = m_Scenes->GetActiveScene();
        if (scene != nullptr && SelectedEntity != entt::null && scene->GetRegistry().valid(SelectedEntity)) {
            auto& registry = scene->GetRegistry();

            if (registry.all_of<Vulcanite::TagComponent>(SelectedEntity)) {
                ImGui::Text("Name: %s", registry.get<Vulcanite::TagComponent>(SelectedEntity).Tag.c_str());
            }
            if (registry.all_of<Vulcanite::IDComponent>(SelectedEntity)) {
                ImGui::Text("UUID: %s", registry.get<Vulcanite::IDComponent>(SelectedEntity).ID.ToString().c_str());
            }
            if (registry.all_of<Vulcanite::TransformComponent>(SelectedEntity)) {
                auto& tr = registry.get<Vulcanite::TransformComponent>(SelectedEntity);
                ImGui::DragFloat3("Translation", &tr.Translation.x, 0.01f);
                ImGui::DragFloat3("Scale", &tr.Scale.x, 0.01f);
            }
            if (registry.all_of<Vulcanite::SpriteRendererComponent>(SelectedEntity)) {
                auto& sprite = registry.get<Vulcanite::SpriteRendererComponent>(SelectedEntity);
                ImGui::ColorEdit4("Color", &sprite.Color.x);
                ImGui::Checkbox("Visible", &sprite.Visible);
                ImGui::InputInt("Sorting Layer", &sprite.SortingLayer);
                ImGui::InputInt("Order In Layer", &sprite.OrderInLayer);
            }
        } else {
            ImGui::Text("No entity selected");
        }
    }
    ImGui::End();
}
