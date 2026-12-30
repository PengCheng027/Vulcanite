#include <cmath>
#include <utility>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <imgui.h>
#include <ImGuizmo.h>

#include "Application.h"
#include "EditorLayer.h"            // ViewPortWidth / ViewPortHeight / ViewPortHovered / SelectedEntity / 编辑器相机矩阵
#include "Renderer/GraphicsContext.h"
#include "Renderer/Picking.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Window/EditorDragDrop.h"
#include "Window/ViewPort.h"

namespace {
	constexpr float kGizmoEpsilon = 1e-6f;
	constexpr float kSnapTranslate = 0.1f;
	constexpr float kSnapRotateDegrees = 15.0f;
	constexpr float kSnapScale = 0.1f;

	bool NearlyEqual(float a, float b) {
		return std::fabs(a - b) <= kGizmoEpsilon;
	}

	bool NearlyEqual(const glm::vec3& a, const glm::vec3& b) {
		return NearlyEqual(a.x, b.x) && NearlyEqual(a.y, b.y) && NearlyEqual(a.z, b.z);
	}

	bool IsFinite(const glm::vec3& v) {
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	ImGuizmo::OPERATION ToImGuizmoOperation(GizmoOperation op) {
		switch (op) {
		case GizmoOperation::Translate:
			// 俯视正交相机下 Z 轴自动隐藏:显示 X/Y 轴、XY 平面与中心自由移动。
			return ImGuizmo::TRANSLATE;
		case GizmoOperation::Rotate:
			// 2D 场景只允许绕 Z 轴(屏幕平面内)旋转,避免误把节点转出平面。
			return ImGuizmo::ROTATE_Z;
		case GizmoOperation::Scale:
			// Z 轴自动隐藏:保留 X/Y 单轴缩放与中心等比缩放。
			return ImGuizmo::SCALE;
		}
		return ImGuizmo::TRANSLATE;
	}

	// 把 ImGuizmo 修改后的模型矩阵写回 TransformComponent。
	// 引擎是 2D 正交场景:平移取矩阵位置;旋转取绕 Z 的欧拉角(弧度);缩放取 X/Y 列长度并保留原符号,
	// 缩放模式下保持不变 Rotation 与 Z 缩放,平移模式下保持不变 Rotation / Scale。
	bool ApplyGizmoMatrix(Vulcanite::TransformComponent& transform, const glm::mat4& edited, GizmoOperation operation) {
		const glm::vec3 oldTranslation = transform.Translation;
		const glm::vec3 oldRotation = transform.Rotation;
		const glm::vec3 oldScale = transform.Scale;

		glm::vec3 newTranslation = oldTranslation;
		glm::vec3 newRotation = oldRotation;
		glm::vec3 newScale = oldScale;

		switch (operation) {
		case GizmoOperation::Translate:
			newTranslation = { edited[3][0], edited[3][1], edited[3][2] };
			break;
		case GizmoOperation::Rotate: {
			float translation[3] = { 0.0f, 0.0f, 0.0f };
			float rotationDegrees[3] = { 0.0f, 0.0f, 0.0f };
			float scale[3] = { 1.0f, 1.0f, 1.0f };
			ImGuizmo::DecomposeMatrixToComponents(glm::value_ptr(edited), translation, rotationDegrees, scale);
			newTranslation = { translation[0], translation[1], translation[2] };
			newRotation = glm::radians(glm::vec3(rotationDegrees[0], rotationDegrees[1], rotationDegrees[2]));
			newScale = {
				std::copysign(std::fabs(scale[0]), oldScale.x),
				std::copysign(std::fabs(scale[1]), oldScale.y),
				std::copysign(std::fabs(scale[2]), oldScale.z),
			};
			break;
		}
		case GizmoOperation::Scale: {
			newTranslation = { edited[3][0], edited[3][1], edited[3][2] };
			const glm::vec3 columnX(edited[0][0], edited[0][1], edited[0][2]);
			const glm::vec3 columnY(edited[1][0], edited[1][1], edited[1][2]);
			// 2D 场景只应用 X/Y 缩放;中心等比缩放在这里同样映射为 XY 等比缩放,Z 缩放保持不变。
			newScale = {
				std::copysign(glm::length(columnX), oldScale.x),
				std::copysign(glm::length(columnY), oldScale.y),
				oldScale.z,
			};
			break;
		}
		}

		if (!IsFinite(newTranslation) || !IsFinite(newRotation) || !IsFinite(newScale)) {
			return false;
		}
		if (NearlyEqual(newTranslation, oldTranslation)
			&& NearlyEqual(newRotation, oldRotation)
			&& NearlyEqual(newScale, oldScale)) {
			return false;
		}

		transform.Translation = newTranslation;
		transform.Rotation = newRotation;
		transform.Scale = newScale;
		return true;
	}
}

ViewPortWindow::ViewPortWindow(Vulcanite::SceneManager& scenes, SceneFileDropCallback onSceneFileDropped,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes), m_OnSceneFileDropped(std::move(onSceneFileDropped)) {
}

ViewPortWindow::~ViewPortWindow() {

}

void ViewPortWindow::HandleGizmoShortcuts() {
	if (!ViewPortHovered) {
		return;
	}
	const ImGuiIO& io = ImGui::GetIO();
	const bool popupOpen = ImGui::IsPopupOpen("",
		ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
	if (io.WantTextInput || popupOpen || ImGuizmo::IsUsingAny()) {
		return;
	}
	if (io.KeyCtrl || io.KeyAlt || io.KeySuper) {
		return;
	}

	if (ImGui::IsKeyPressed(ImGuiKey_W, false)) {
		m_GizmoOperation = GizmoOperation::Translate;
	} else if (ImGui::IsKeyPressed(ImGuiKey_E, false)) {
		m_GizmoOperation = GizmoOperation::Rotate;
	} else if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {
		m_GizmoOperation = GizmoOperation::Scale;
	}
}

void ViewPortWindow::DrawGizmoToolbar() {
	const ImVec4 activeColor(0.20f, 0.44f, 0.78f, 1.0f);

	const auto modeButton = [this, &activeColor](const char* label, const char* tooltip, GizmoOperation operation) {
		const bool active = (m_GizmoOperation == operation);
		if (active) {
			ImGui::PushStyleColor(ImGuiCol_Button, activeColor);
		}
		const bool clicked = ImGui::Button(label);
		if (active) {
			ImGui::PopStyleColor();
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", tooltip);
		}
		if (clicked) {
			m_GizmoOperation = operation;
		}
		ImGui::SameLine();
	};

	modeButton("移动 (W)", "移动操作轴:拖动 X/Y 轴、XY 平面或中心圆点", GizmoOperation::Translate);
	modeButton("旋转 (E)", "旋转操作轴:拖动圆环绕 Z 轴旋转", GizmoOperation::Rotate);
	modeButton("缩放 (R)", "缩放操作轴:拖动 X/Y 轴或中心圆点等比缩放", GizmoOperation::Scale);

	ImGui::SameLine(0.0f, 12.0f);
	bool localSpace = (m_GizmoSpace == GizmoSpace::Local);
	if (ImGui::Checkbox("本地空间", &localSpace)) {
		m_GizmoSpace = localSpace ? GizmoSpace::Local : GizmoSpace::World;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("平移/旋转使用节点本地坐标轴(缩放始终按本地轴)");
	}
	ImGui::SameLine();
	ImGui::Checkbox("吸附", &m_GizmoSnap);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("吸附步进:平移 0.1 / 旋转 15° / 缩放 10%%");
	}

	bool hasGizmoTarget = false;
	if (m_Scenes != nullptr && SelectedEntity != entt::null) {
		Vulcanite::Scene* scene = m_Scenes->GetActiveScene();
		hasGizmoTarget = scene != nullptr && scene->GetRegistry().valid(SelectedEntity)
			&& scene->GetRegistry().all_of<Vulcanite::TransformComponent>(SelectedEntity);
	}
	if (!hasGizmoTarget) {
		ImGui::SameLine(0.0f, 12.0f);
		ImGui::TextDisabled("选中带 Transform 的节点后拖动操作轴");
	}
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

        // ===== 操作轴工具栏:移动 / 旋转 / 缩放 + 本地空间 / 吸附 =====
        HandleGizmoShortcuts();
        DrawGizmoToolbar();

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
                const ImVec2 mouse = ImGui::GetIO().MousePos;

                ImGui::Image(static_cast<ImTextureID>(tex),
                    avail, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f));

                // Image 之后立即记录悬停/点击状态和矩形:后面的拖放目标、操作轴绘制都会改变 ImGui 的 LastItemData。
                const bool imageHovered = ImGui::IsItemHovered();
                const bool imageLeftClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                const ImVec2 imageMin = ImGui::GetItemRectMin();
                const ImVec2 imageSize = ImGui::GetItemRectSize();

                // ===== 场景文件拖放:把 FileManager 里的 .vucs 拖到 ViewPort 图像上 =====
                // 拖放目标必须紧跟 Image(它针对最后一个 item 建立)。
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

                Scene* scene = m_Scenes != nullptr ? m_Scenes->GetActiveScene() : nullptr;
                bool gizmoOverOrUsing = false;

                // ===== ImGuizmo 变换操作轴:仅对选中且带 TransformComponent 的节点显示 =====
                if (scene != nullptr) {
                    auto& registry = scene->GetRegistry();
                    if (SelectedEntity != entt::null && registry.valid(SelectedEntity)
                        && registry.all_of<TransformComponent>(SelectedEntity)) {
                        auto& transform = registry.get<TransformComponent>(SelectedEntity);
                        glm::mat4 model = transform.GetTransform();

                        // 使用编辑器 ViewPort 相机(与 RenderLayer 渲染离屏纹理完全相同的视图/投影)。
                        const glm::mat4 view = ViewPortViewMatrix;
                        // 引擎使用 Vulkan 约定(投影已翻转 Y);ImGuizmo 的屏幕投影按 OpenGL NDC 约定计算,
                        // 这里先翻转投影矩阵的 Y 行,操作轴才会和离屏渲染画面严格对齐。
                        const glm::mat4 flipY = glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, -1.0f, 1.0f));
                        const glm::mat4 projection = flipY * ViewPortProjectionMatrix;

                        ImGuizmo::SetOrthographic(true);
                        ImGuizmo::SetDrawlist();
                        ImGuizmo::SetRect(imageMin.x, imageMin.y, imageSize.x, imageSize.y);
                        ImGuizmo::SetGizmoSizeClipSpace(0.18f);   // 2D 视口里默认 0.1 偏小,适当放大便于拖拽
                        ImGuizmo::PushID("VulcaniteViewPortGizmo");

                        const ImGuizmo::OPERATION operation = ToImGuizmoOperation(m_GizmoOperation);
                        const ImGuizmo::MODE mode = (m_GizmoSpace == GizmoSpace::Local)
                            ? ImGuizmo::LOCAL
                            : ImGuizmo::WORLD;
                        float snapValues[3] = { kSnapTranslate, kSnapTranslate, kSnapTranslate };
                        if (m_GizmoOperation == GizmoOperation::Rotate) {
                            snapValues[0] = kSnapRotateDegrees;
                        } else if (m_GizmoOperation == GizmoOperation::Scale) {
                            snapValues[0] = kSnapScale;
                        }

                        ImGuizmo::Manipulate(
                            glm::value_ptr(view), glm::value_ptr(projection),
                            operation, mode, glm::value_ptr(model),
                            nullptr, m_GizmoSnap ? snapValues : nullptr);
                        ImGuizmo::PopID();

                        // 每帧都尝试回写:没有拖动时矩阵保持不变,ApplyGizmoMatrix 会判定为未修改。
                        if (ApplyGizmoMatrix(transform, model, m_GizmoOperation)) {
                            scene->MarkDirty();   // 历史层会在本次操作结束后合并为一步撤销
                        }
                        // 注意要在 Manipulate 之后查询:点击操作轴当帧就能识别为"操作轴占用"。
                        gizmoOverOrUsing = ImGuizmo::IsOver() || ImGuizmo::IsUsingAny();
                    }
                }

                // ===== GPU 拾取:左键点击 ViewPort(操作轴区域除外) =====
                // 仅当点击落在图像上且没有被 ImGuizmo 操作轴捕获时才执行拾取,
                // 否则点击/拖动操作轴会误改变选中对象(甚至清空选择)。
                if (imageHovered && imageLeftClicked && !gizmoOverOrUsing && scene != nullptr) {
                    uint32_t extentW = 0, extentH = 0;
                    ctx->GetViewportExtent(extentW, extentH);

                    // 鼠标的 ImGui 坐标(逻辑像素)→ 离屏纹理的实际像素(要乘 DisplayFramebufferScale)
                    const float fx = (mouse.x - imageMin.x) * scale.x;
                    const float fy = (mouse.y - imageMin.y) * scale.y;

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
        }
    }
    ImGui::End();
}
