#include <utility>

#include <imgui.h>

#include "Application.h"
#include "EditorLayer.h"            // ViewPortWidth / ViewPortHeight / ViewPortHovered / SelectedEntity
#include "Renderer/GraphicsContext.h"
#include "Renderer/Picking.h"
#include "Scene/SceneManager.h"
#include "Window/EditorDragDrop.h"
#include "Window/ViewPort.h"

ViewPortWindow::ViewPortWindow(Vulcanite::SceneManager& scenes, SceneFileDropCallback onSceneFileDropped,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes), m_OnSceneFileDropped(std::move(onSceneFileDropped)) {
}

ViewPortWindow::~ViewPortWindow() {

}

void ViewPortWindow::DrawWindowList() {
    using namespace Vulcanite;

    // 右上角只保留 dock node 的关闭按钮 ×(BeginWindow 临时隐藏了标签上的小 ×)。
    if (!BeginWindow()) {
        ImGui::End();
        return;
    }
    {
        ViewPortHovered = ImGui::IsWindowHovered();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ViewPortWidth = avail.x;
        ViewPortHeight = avail.y;

        GraphicsContext* ctx = Application::Get().GetWindow().GetGraphicsContext();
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
                    Scene* scene = m_Scenes->GetActiveScene();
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
                            PickBatch batch = BuildPickBatch(*scene);
                            const uint32_t id = ctx->PickPixel(px, py, batch);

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

                // ===== 场景文件拖放:把 FileManager 里的 .vucs 拖到 ViewPort 图像上 =====
                // ImGui::AcceptDragDropPayload 默认只在鼠标释放(delivery)时返回 payload,
                // 所以正是在"拖拽到 Viewport 后松开鼠标"这一刻触发反序列化。
                // 拖放目标就是上面的 ImGui::Image item 的矩形区域。
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kSceneFilePayload)) {
                        if (payload->Data != nullptr && payload->DataSize > 0) {
                            const std::string droppedPath(static_cast<const char*>(payload->Data));
                            if (m_OnSceneFileDropped) {
                                m_OnSceneFileDropped(droppedPath);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
            }
        }
    }
    ImGui::End();
}
