#include <algorithm>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <string>

#include <imgui.h>

#include "Application.h"
#include "Core/PathUtils.h"
#include "EditorLayer.h"
#include "Renderer/GraphicsContext.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"

#include "Window/TextureRegion.h"
#include "Window/CropPixelFields.h"
#include "Window/UiImageSampler.h"

namespace {
	constexpr float kCanvasMargin = 12.0f;     // 图片四周留白:四角拖点不会贴到画布边缘被裁掉
	constexpr float kHandleRadius = 5.5f;      // 拖点圆半径
	constexpr float kHandleHitRadius = 11.0f;  // 命中半径(比可视圆大,方便抓取)
	constexpr float kCheckerSize = 10.0f;      // 透明区域背景棋盘格大小

	// 角点顺序:0=左上(UV Min)、1=右上、2=左下、3=右下(UV Max)
	const char* const kCornerTips[4] = {
		"拖动左上角:修改 UV Min (U, V)",
		"拖动右上角:修改 UV Max.U 与 UV Min.V",
		"拖动左下角:修改 UV Min.U 与 UV Max.V",
		"拖动右下角:修改 UV Max (U, V)",
	};
}

TextureRegionWindow::TextureRegionWindow(Vulcanite::SceneManager& scenes,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes) {
	// 和 CreateNode 一样默认隐藏:由 Inspector 按钮或「窗口」菜单打开。
	Close();
}

TextureRegionWindow::~TextureRegionWindow() {

}

void TextureRegionWindow::EnsurePreviewTexture(const std::string& path, Vulcanite::TextureFilterMode filterMode) {
	if (m_PreviewPath == path && m_PreviewFilter == filterMode) {
		return;
	}
	m_PreviewPath = path;
	m_PreviewFilter = filterMode;
	m_PreviewTexture = nullptr;
	m_PreviewTextureId = 0;
	m_DragCorner = -1;
	if (path.empty()) {
		return;
	}

	m_PreviewTexture = Vulcanite::Texture2D::Create(path, filterMode);
	if (m_PreviewTexture == nullptr || !m_PreviewTexture->IsLoaded()) {
		m_PreviewTexture = nullptr;
		return;
	}
	if (Vulcanite::GraphicsContext* context = Vulcanite::Application::Get().GetWindow().GetGraphicsContext()) {
		m_PreviewTextureId = context->RegisterImGuiTexture(m_PreviewTexture);
	}
}

void TextureRegionWindow::DrawWindowList() {
	// 首次打开时出现在主视口中央;之后的尺寸/位置由 imgui.ini 记住,用户可以自由拖动/停靠/缩放。
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	// 底部在操作行与读数之间增加了左上角/裁剪尺寸输入行,窗口默认高度相应抬高以保证纹理仍按 2x 显示。
	// 只改默认高度还不够:旧布局里保存的 620x670 需通过最小高度约束自动扩展到 710,避免新增行挤压画布。
	const float minWindowHeight = std::min(710.0f, std::max(320.0f, viewport->WorkSize.y));
	const ImVec2 defaultSize(620.0f, 710.0f);
	const ImVec2 defaultPos(
		viewport->WorkPos.x + (viewport->WorkSize.x - defaultSize.x) * 0.5f,
		viewport->WorkPos.y + std::max(0.0f, (viewport->WorkSize.y - defaultSize.y) * 0.5f));
	ImGui::SetNextWindowPos(defaultPos, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, minWindowHeight), ImVec2(FLT_MAX, FLT_MAX));
	ImGui::SetNextWindowSize(defaultSize, ImGuiCond_FirstUseEver);

	if (!BeginWindow()) {
		ImGui::End();
		return;
	}
	// 每次重新打开窗口都是一个新的草稿会话:上次未确认的草稿不会带入下一次打开。
	if (ImGui::IsWindowAppearing()) {
		m_DraftValid = false;
		m_DragCorner = -1;
	}

	Vulcanite::Scene* scene = m_Scenes != nullptr ? m_Scenes->GetActiveScene() : nullptr;
	entt::entity target = entt::null;
	if (scene != nullptr && SelectedEntity != entt::null && scene->GetRegistry().valid(SelectedEntity)) {
		target = SelectedEntity;
	}
	// 切换选中目标(包括切到 AnimationPlayer / 空选中)时丢弃上一目标的未确认草稿。
	if (target != m_DraftTarget) {
		m_DraftValid = false;
		m_DragCorner = -1;
		m_DraftTarget = target;
		m_DraftTexturePath.clear();
	}

	if (target == entt::null) {
		ImGui::TextDisabled("请先在 Hierarchy 中选择一个 Sprite2D 节点(带 Texture 2D)。");
		ImGui::End();
		return;
	}

	auto& registry = scene->GetRegistry();
	if (registry.all_of<Vulcanite::AnimationPlayerComponent>(target)) {
		ImGui::TextDisabled("当前选中的是 AnimationPlayer:它的 UV 由帧网格驱动。");
		ImGui::TextDisabled("请选择 Sprite2D 节点来编辑 Texture 2D 的截取区域。");
		ImGui::End();
		return;
	}

	auto* texture = registry.try_get<Vulcanite::Texture2DComponent>(target);
	if (texture == nullptr) {
		ImGui::TextDisabled("所选实体没有 Texture 2D 组件。");
		ImGui::End();
		return;
	}

	const std::string& texturePath = texture->TextureFilePath;
	if (m_PreviewPath != texturePath || m_PreviewFilter != texture->FilterMode) {
		EnsurePreviewTexture(texturePath, texture->FilterMode);
	}
	if (texturePath.empty()) {
		ImGui::TextDisabled("所选节点还没有纹理。请在 Inspector → Texture 2D 中拖入一张图片。");
		ImGui::End();
		return;
	}
	if (m_PreviewTexture == nullptr || m_PreviewTextureId == 0 || !m_PreviewTexture->IsLoaded()) {
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "纹理加载失败: %s", texturePath.c_str());
		ImGui::End();
		return;
	}

	// ===== 草稿初始化:打开窗口 / 切换目标 / 换纹理时从组件的当前 UV 读取 =====
	// 之后所有拖动/重置只改草稿;只有点「确定」才写回 Texture2DComponent。
	if (!m_DraftValid || m_DraftTarget != target || m_DraftTexturePath != texturePath) {
		m_DraftUVMin = texture->UVMin;
		m_DraftUVMax = texture->UVMax;
		m_LastComponentUVMin = texture->UVMin;
		m_LastComponentUVMax = texture->UVMax;
		m_DraftTarget = target;
		m_DraftTexturePath = texturePath;
		m_DraftValid = true;
	} else if (texture->UVMin != m_LastComponentUVMin || texture->UVMax != m_LastComponentUVMax) {
		// 窗口打开期间组件被外部修改(Inspector 数值框 / 撤销重做等):以组件当前值为准。
		m_DraftUVMin = texture->UVMin;
		m_DraftUVMax = texture->UVMax;
		m_LastComponentUVMin = texture->UVMin;
		m_LastComponentUVMax = texture->UVMax;
	}

	const uint32_t texW = m_PreviewTexture->GetWidth();
	const uint32_t texH = m_PreviewTexture->GetHeight();
	const float texWf = static_cast<float>(texW);
	const float texHf = static_cast<float>(texH);

	// ===== 顶部信息:节点名 + 纹理文件名/尺寸 =====
	const auto* tag = registry.try_get<Vulcanite::TagComponent>(target);
	const std::string displayName = tag != nullptr ? tag->Tag : std::string("Entity");
	const std::string fileName = Vulcanite::PathToUtf8(Vulcanite::PathFromUtf8(texturePath).filename());
	ImGui::TextColored(ImVec4(0.86f, 0.90f, 0.96f, 1.0f), "%s", displayName.c_str());
	ImGui::SameLine();
	ImGui::TextDisabled("· %s  (%ux%u)", fileName.c_str(), texW, texH);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("%s", texturePath.c_str());
	}
	ImGui::Separator();

	// ===== 预览画布:占据剩余空间,底部给操作行/坐标尺寸输入行/读数留位置 =====
	const float footerReserve = 92.0f;
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float canvasW = std::max(200.0f, avail.x);
	const float canvasH = std::max(200.0f, avail.y - footerReserve);
	const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
	const ImVec2 canvasMax(canvasMin.x + canvasW, canvasMin.y + canvasH);

	ImGui::InvisibleButton("##texture_region_canvas", ImVec2(canvasW, canvasH), ImGuiButtonFlags_MouseButtonLeft);
	// 注意:InvisibleButton 让整个画布成为"活动控件",拖动期间能持续捕获鼠标;
	// 但拖动只更新窗口草稿、不写场景组件,所以不会标脏、不会进入撤销历史。
	const bool canvasHovered = ImGui::IsItemHovered();
	const bool canvasActive = ImGui::IsItemActive();
	const bool canvasActivated = ImGui::IsItemActivated();

	// 图片按整数倍放大(像素风保持清晰),放不下时按比例缩小;始终居中。
	const float innerW = std::max(1.0f, canvasW - 2.0f * kCanvasMargin);
	const float innerH = std::max(1.0f, canvasH - 2.0f * kCanvasMargin);
	const float fit = std::min(innerW / texWf, innerH / texHf);
	float scale = fit >= 1.0f ? std::floor(std::min(fit, 32.0f)) : fit;
	if (!(scale > 0.0f)) {
		scale = 0.0001f;
	}
	const float imgW = std::max(1.0f, texWf * scale);
	const float imgH = std::max(1.0f, texHf * scale);
	const ImVec2 imgMin(
		canvasMin.x + (canvasW - imgW) * 0.5f,
		canvasMin.y + (canvasH - imgH) * 0.5f);
	const ImVec2 imgMax(imgMin.x + imgW, imgMin.y + imgH);

	// ===== 四个角点:当前位置来自 UV Min / UV Max =====
	ImVec2 corners[4];
	corners[0] = ImVec2(imgMin.x + m_DraftUVMin.x * imgW, imgMin.y + m_DraftUVMin.y * imgH);   // 左上
	corners[1] = ImVec2(imgMin.x + m_DraftUVMax.x * imgW, imgMin.y + m_DraftUVMin.y * imgH);   // 右上
	corners[2] = ImVec2(imgMin.x + m_DraftUVMin.x * imgW, imgMin.y + m_DraftUVMax.y * imgH);   // 左下
	corners[3] = ImVec2(imgMin.x + m_DraftUVMax.x * imgW, imgMin.y + m_DraftUVMax.y * imgH);   // 右下

	const auto hitTestCorner = [&corners](const ImVec2& mousePos) -> int {
		int best = -1;
		float bestDistSq = kHandleHitRadius * kHandleHitRadius;
		for (int i = 0; i < 4; ++i) {
			const float dx = mousePos.x - corners[i].x;
			const float dy = mousePos.y - corners[i].y;
			const float distSq = dx * dx + dy * dy;
			if (distSq <= bestDistSq) {
				bestDistSq = distSq;
				best = i;
			}
		}
		return best;
	};

	const ImGuiIO& io = ImGui::GetIO();
	if (canvasActivated) {
		// 按下鼠标的那一帧决定抓的是哪个角;之后拖动过程中即使鼠标离开圆点也继续控制它。
		m_DragCorner = hitTestCorner(io.MousePos);
	}
	const bool dragging = canvasActive && m_DragCorner >= 0;
	if (dragging) {
		const float rawU = std::clamp((io.MousePos.x - imgMin.x) / imgW, 0.0f, 1.0f);
		const float rawV = std::clamp((io.MousePos.y - imgMin.y) / imgH, 0.0f, 1.0f);
		const auto snapped = [this](float value, uint32_t size) -> float {
			if (!m_SnapToPixel) {
				return value;
			}
			return static_cast<float>(std::lround(value * static_cast<float>(size))) / static_cast<float>(size);
		};
		const float u = std::clamp(snapped(rawU, texW), 0.0f, 1.0f);
		const float v = std::clamp(snapped(rawV, texH), 0.0f, 1.0f);
		// 最小尺寸:吸附时至少 1 像素;关闭吸附时至少 0.0001,避免翻转/零面积。
		const float gapU = m_SnapToPixel ? 1.0f / texWf : 0.0001f;
		const float gapV = m_SnapToPixel ? 1.0f / texHf : 0.0001f;

		glm::vec2 uvMin = m_DraftUVMin;
		glm::vec2 uvMax = m_DraftUVMax;
		// 水平方向:拖左边两个角改 Min.U,拖右边两个角改 Max.U;不允许越过另一边。
		if (m_DragCorner == 0 || m_DragCorner == 2) {
			uvMin.x = std::min(u, std::max(0.0f, uvMax.x - gapU));
		} else {
			uvMax.x = std::max(u, std::min(1.0f, uvMin.x + gapU));
		}
		// 垂直方向:拖上面两个角改 Min.V,拖下面两个角改 Max.V。
		if (m_DragCorner == 0 || m_DragCorner == 1) {
			uvMin.y = std::min(v, std::max(0.0f, uvMax.y - gapV));
		} else {
			uvMax.y = std::max(v, std::min(1.0f, uvMin.y + gapV));
		}
		if (uvMin != m_DraftUVMin || uvMax != m_DraftUVMax) {
			// 只更新窗口草稿:不改 Texture2DComponent、不标脏;点「确定」时才写回组件。
			m_DraftUVMin = uvMin;
			m_DraftUVMax = uvMax;
		}
	}
	if (!canvasActive) {
		m_DragCorner = -1;
	}
	const int hoverCorner = (canvasHovered && !canvasActive) ? hitTestCorner(io.MousePos) : -1;

	// ===== 绘制:画布底、棋盘格、纹理、区域外压暗、区域边框、四个拖点 =====
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(canvasMin, canvasMax, IM_COL32(22, 23, 27, 255), 5.0f);
	drawList->AddRect(canvasMin, canvasMax, IM_COL32(58, 62, 72, 255), 5.0f, 0, 1.0f);

	// 透明像素下方画棋盘格,方便看清纹理边界(例如透明底的精灵表)。
	drawList->PushClipRect(imgMin, imgMax, true);
	for (float y = imgMin.y; y < imgMax.y; y += kCheckerSize) {
		for (float x = imgMin.x; x < imgMax.x; x += kCheckerSize) {
			const int ix = static_cast<int>((x - imgMin.x) / kCheckerSize);
			const int iy = static_cast<int>((y - imgMin.y) / kCheckerSize);
			const ImU32 tileColor = ((ix + iy) & 1) != 0
				? IM_COL32(78, 82, 92, 255)
				: IM_COL32(56, 59, 67, 255);
			drawList->AddRectFilled(
				ImVec2(x, y),
				ImVec2(std::min(x + kCheckerSize, imgMax.x), std::min(y + kCheckerSize, imgMax.y)),
				tileColor);
		}
	}
	// 用和 Texture2D 相同的过滤模式显示预览:最近邻纹理在预览里也保持清晰像素块。
	UiImageSampler::AddImage(drawList, m_PreviewTextureId, imgMin, imgMax,
		ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), texture->FilterMode);

	const ImVec2 regMin(imgMin.x + m_DraftUVMin.x * imgW, imgMin.y + m_DraftUVMin.y * imgH);
	const ImVec2 regMax(imgMin.x + m_DraftUVMax.x * imgW, imgMin.y + m_DraftUVMax.y * imgH);
	const ImU32 dimColor = IM_COL32(10, 11, 14, 150);
	if (regMin.y > imgMin.y) {
		drawList->AddRectFilled(imgMin, ImVec2(imgMax.x, regMin.y), dimColor);        // 上
	}
	if (regMax.y < imgMax.y) {
		drawList->AddRectFilled(ImVec2(imgMin.x, regMax.y), imgMax, dimColor);        // 下
	}
	if (regMin.x > imgMin.x) {
		drawList->AddRectFilled(ImVec2(imgMin.x, regMin.y), ImVec2(regMin.x, regMax.y), dimColor);   // 左
	}
	if (regMax.x < imgMax.x) {
		drawList->AddRectFilled(ImVec2(regMax.x, regMin.y), ImVec2(imgMax.x, regMax.y), dimColor);   // 右
	}
	drawList->PopClipRect();

	// 截取区域边框(与选中高亮同色系的金色),区域外压暗后仍能清楚看到选中的内容。
	drawList->AddRect(regMin, regMax, IM_COL32(255, 196, 72, 255), 0.0f, 0, 2.0f);

	// 先画普通状态的拖点,再画悬停/拖动中的拖点(后画在上层,重叠时可见)。
	for (int pass = 0; pass < 2; ++pass) {
		for (int i = 0; i < 4; ++i) {
			const bool active = (dragging && m_DragCorner == i);
			const bool highlighted = active || (hoverCorner == i);
			if ((pass == 0) == highlighted) {
				continue;
			}
			const float radius = active ? (kHandleRadius + 1.0f) : (hoverCorner == i ? (kHandleRadius + 0.5f) : kHandleRadius);
			drawList->AddCircleFilled(corners[i], radius + 2.0f, IM_COL32(18, 19, 23, 255), 20);
			drawList->AddCircleFilled(corners[i], radius, active
				? IM_COL32(255, 228, 150, 255)
				: IM_COL32(255, 196, 72, 255), 20);
			drawList->AddCircleFilled(corners[i], 2.0f, IM_COL32(255, 255, 255, 255), 12);
		}
	}

	// 光标提示 + 悬浮提示
	if (dragging || hoverCorner >= 0) {
		const int corner = dragging ? m_DragCorner : hoverCorner;
		const bool diagonalNWSE = (corner == 0 || corner == 3);
		ImGui::SetMouseCursor(diagonalNWSE ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
		if (!dragging && hoverCorner >= 0) {
			ImGui::SetTooltip("%s", kCornerTips[hoverCorner]);
		}
	}

	// ===== 底部操作行 + 读数 =====
	ImGui::Checkbox("像素吸附", &m_SnapToPixel);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("开启:拖动四角时吸附到整数像素边界(UV = 像素 / 纹理尺寸)\n关闭:拖动可自由选择任意浮点 UV\n下方坐标/尺寸输入框始终按整数像素设置");
	}
	ImGui::SameLine();
	if (ImGui::Button("重置为整张纹理")) {
		if (m_DraftUVMin != glm::vec2(0.0f, 0.0f) || m_DraftUVMax != glm::vec2(1.0f, 1.0f)) {
			// 重置也只改草稿,不直接写组件。
			m_DraftUVMin = { 0.0f, 0.0f };
			m_DraftUVMax = { 1.0f, 1.0f };
		}
	}
	ImGui::SameLine();
	// 操作行右侧放「取消 / 确定」;窗口较窄放不下提示文字时只省略提示,按钮仍右对齐。
	const float hintStartX = ImGui::GetCursorPosX();
	const float rightEdgeX = hintStartX + ImGui::GetContentRegionAvail().x;
	constexpr float kDialogButtonWidth = 64.0f;
	constexpr float kDialogButtonSpacing = 6.0f;
	const float dialogButtonsWidth = kDialogButtonWidth * 2.0f + kDialogButtonSpacing;
	const float dialogButtonsX = rightEdgeX - dialogButtonsWidth;
	const bool draftModified = (m_DraftUVMin != texture->UVMin || m_DraftUVMax != texture->UVMax);
	const char* const hintText = draftModified
		? "草稿未应用,点确定生效"
		: "拖动四角选择区域,点确定生效";
	if (dialogButtonsX - 10.0f - hintStartX >= ImGui::CalcTextSize(hintText).x) {
		if (draftModified) {
			ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f), "%s", hintText);
		} else {
			ImGui::TextDisabled("%s", hintText);
		}
		ImGui::SameLine();
	}
	ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), dialogButtonsX));
	if (ImGui::Button("取消", ImVec2(kDialogButtonWidth, 0.0f))) {
		// 草稿从未写入场景:直接丢弃并关闭,不需要回滚/标脏/入撤销历史。
		m_DraftValid = false;
		m_DragCorner = -1;
		Close();
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("丢弃未确认的草稿并关闭窗口(Texture 2D 不会被修改)");
	}
	ImGui::SameLine(0.0f, kDialogButtonSpacing);
	if (ImGui::Button("确定", ImVec2(kDialogButtonWidth, 0.0f))) {
		// 只有这里才把草稿写回 Texture2DComponent;整次窗口编辑合并为一步修改。
		if (m_DraftValid && (texture->UVMin != m_DraftUVMin || texture->UVMax != m_DraftUVMax)) {
			texture->UVMin = m_DraftUVMin;
			texture->UVMax = m_DraftUVMax;
			scene->MarkDirty();
		}
		m_DraftValid = false;
		m_DragCorner = -1;
		Close();
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("把当前草稿写入 Texture 2D 的 UV 并关闭窗口");
	}

	// ===== 精确像素输入:左上角 X / Y 与黄色裁剪框宽(X) / 高(Y) =====
	ImGui::Spacing();
	CropPixelFields::Draw("texture_region_pixel_fields", texW, texH, m_DraftUVMin, m_DraftUVMax);
	ImGui::Spacing();

	ImGui::Text("UV Min (%.4f, %.4f)  →  UV Max (%.4f, %.4f)",
		m_DraftUVMin.x, m_DraftUVMin.y, m_DraftUVMax.x, m_DraftUVMax.y);
	ImGui::SameLine();
	const int px0 = static_cast<int>(std::lround(m_DraftUVMin.x * texWf));
	const int py0 = static_cast<int>(std::lround(m_DraftUVMin.y * texHf));
	const int px1 = static_cast<int>(std::lround(m_DraftUVMax.x * texWf));
	const int py1 = static_cast<int>(std::lround(m_DraftUVMax.y * texHf));
	ImGui::TextDisabled("像素 X %d..%d, Y %d..%d  (%d×%d)", px0, px1, py0, py1, px1 - px0, py1 - py0);

	ImGui::End();
}
