#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>   // SetKeyOwner: 移动帧占用 ←/→ 时避免触发 ImGui 控件导航焦点跳动

#include "Application.h"
#include "Core/PathUtils.h"
#include "EditorLayer.h"
#include "Renderer/GraphicsContext.h"
#include "Scene/AnimationPlayer.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Window/EditorDragDrop.h"

#include "Window/AnimationEditor.h"
#include "Window/CropPixelFields.h"
#include "Window/UiImageSampler.h"

using Vulcanite::AnimationFrame;

namespace {
	// 资源路径尽量保存为相对工作目录的路径;不在工作目录内的图片保留原绝对路径。
	std::string MakeTexturePathRelativeToWorkingDir(const std::string& droppedPath) {
		std::error_code ec;
		const std::filesystem::path workingDir = std::filesystem::current_path(ec);
		if (ec) {
			return droppedPath;
		}
		const std::filesystem::path relative = std::filesystem::relative(
			Vulcanite::PathFromUtf8(droppedPath), workingDir, ec);
		if (ec || relative.empty()) {
			return droppedPath;
		}
		for (const std::filesystem::path& part : relative) {
			if (part == "..") {
				return droppedPath;
			}
		}
		return Vulcanite::PathToGenericUtf8(relative);
	}

	std::string Lowercase(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	bool IsSupportedImageExtension(const std::string& extension) {
		return extension == ".png" || extension == ".jpg" || extension == ".jpeg"
			|| extension == ".bmp" || extension == ".tga" || extension == ".gif";
	}

	std::string FileNameOf(const std::string& path) {
		return Vulcanite::PathToUtf8(Vulcanite::PathFromUtf8(path).filename());
	}

	// ===== 时间轴布局常量 =====
	constexpr float kTimelineTileSize = 64.0f;    // 每帧纹理固定显示尺寸(宽=高=64px),不随纹理/FPS 改变
	constexpr float kTimelineTopPad = 12.0f;      // 顶部留白:给指针三角头
	constexpr float kTimelineLeftPad = 28.0f;     // 左侧留白:给 0 时刻标签与指针头
	constexpr float kTimelineRightPad = 30.0f;    // 右侧留白:给总时长标签与指针头
	constexpr float kTimelineLabelGap = 9.0f;     // 刻度线到时间标签的距离
	constexpr float kTimelineBottomPad = 4.0f;    // 时间标签下方留白
	constexpr float kTimelineReorderThreshold = 6.0f;  // 水平拖动超过该像素才进入移动帧模式(避免点击选帧误触发)
	constexpr float kTimelineEdgeScrollZone = 26.0f;   // 拖动帧接近可视区左右边缘时开始自动横向滚动
	constexpr float kTimelineEdgeScrollStep = 10.0f;   // 拖动帧时每帧自动横向滚动的像素

	// ===== 帧裁剪弹窗(类似 Texture Region 窗口)布局常量 =====
	constexpr float kCropCanvasMargin = 12.0f;      // 画布内边距,纹理居中
	constexpr float kCropHandleRadius = 5.5f;       // 选区角点圆半径
	constexpr float kCropHandleHitRadius = 11.0f;   // 角点命中半径(比可视圆大,方便抓取)
	constexpr float kCropCheckerSize = 10.0f;       // 透明区域背景棋盘格大小

	// 角点顺序:0=左上(UV Min)、1=右上、2=左下、3=右下(UV Max)
	const char* const kCropCornerTips[4] = {
		"拖动左上角:修改 UV Min (U, V)",
		"拖动右上角:修改 UV Max.U 与 UV Min.V",
		"拖动左下角:修改 UV Min.U 与 UV Max.V",
		"拖动右下角:修改 UV Max (U, V)",
	};
}

AnimationEditorWindow::AnimationEditorWindow(Vulcanite::SceneManager& scenes,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height), m_Scenes(&scenes) {
	// 和 CreateNode / TextureRegion 一样默认隐藏:由 Inspector 按钮或「窗口」菜单打开。
	Close();
}

AnimationEditorWindow::~AnimationEditorWindow() {

}

const AnimationEditorWindow::PreviewEntry* AnimationEditorWindow::GetPreview(
	const std::string& path, Vulcanite::TextureFilterMode filterMode) {
	if (path.empty()) {
		return nullptr;
	}
	const std::string cacheKey = std::string(filterMode == Vulcanite::TextureFilterMode::Nearest ? "N" : "L") + path;
	auto existing = m_Previews.find(cacheKey);
	if (existing != m_Previews.end()) {
		return &existing->second;
	}

	PreviewEntry entry;
	entry.Texture = Vulcanite::Texture2D::Create(path, filterMode);
	if (entry.Texture != nullptr && entry.Texture->IsLoaded()) {
		if (Vulcanite::GraphicsContext* context = Vulcanite::Application::Get().GetWindow().GetGraphicsContext()) {
			entry.ImGuiTextureId = context->RegisterImGuiTexture(entry.Texture);
		}
	}
	if (entry.Texture == nullptr || !entry.Texture->IsLoaded() || entry.ImGuiTextureId == 0) {
		entry.Texture = nullptr;
		entry.ImGuiTextureId = 0;
	}
	auto inserted = m_Previews.emplace(cacheKey, std::move(entry));
	return &inserted.first->second;
}

void AnimationEditorWindow::RefreshTextureChoices() {
	m_TextureChoices.clear();
	std::error_code ec;
	const std::filesystem::path workingDir = std::filesystem::current_path(ec);
	if (ec) {
		return;
	}

	const std::filesystem::recursive_directory_iterator end;
	std::error_code iterateEc;
	for (std::filesystem::recursive_directory_iterator it(
			workingDir, std::filesystem::directory_options::skip_permission_denied, iterateEc);
		!iterateEc && it != end; it.increment(iterateEc)) {
		std::error_code entryEc;
		if (!it->is_regular_file(entryEc)) {
			continue;
		}
		const std::string extension = Lowercase(Vulcanite::PathToUtf8(it->path().extension()));
		if (!IsSupportedImageExtension(extension)) {
			continue;
		}
		std::error_code relativeEc;
		const std::filesystem::path relative = std::filesystem::relative(it->path(), workingDir, relativeEc);
		if (relativeEc || relative.empty()) {
			continue;
		}
		bool escapesWorkingDir = false;
		for (const std::filesystem::path& part : relative) {
			if (part == "..") {
				escapesWorkingDir = true;
				break;
			}
		}
		if (escapesWorkingDir) {
			continue;
		}
		m_TextureChoices.push_back(Vulcanite::PathToGenericUtf8(relative));
	}
	std::sort(m_TextureChoices.begin(), m_TextureChoices.end());
	m_TextureChoices.erase(std::unique(m_TextureChoices.begin(), m_TextureChoices.end()), m_TextureChoices.end());
}

void AnimationEditorWindow::DrawTimeline(Vulcanite::AnimationPlayerComponent& anim,
	std::vector<AnimationFrame>& frames,
	const std::string& nodeTexturePath,
	Vulcanite::TextureFilterMode nodeFilterMode,
	int& selectedFrame,
	bool& frameEdited) {
	if (frames.empty()) {
		m_TimelineDrag = TimelineDragState{};
		return;
	}
	const int frameCount = static_cast<int>(frames.size());
	const float fps = std::max(Vulcanite::Animation::kMinFPS, anim.FramesPerSecond);
	const float frameDuration = 1.0f / fps;
	const float totalDuration = static_cast<float>(frameCount) * frameDuration;
	const float maxScrubTime = anim.Loop ? std::max(0.0f, totalDuration - 0.0001f) : totalDuration;
	const float tileSize = kTimelineTileSize;
	const float timelineWidth = static_cast<float>(frameCount) * tileSize;
	const float contentWidth = kTimelineLeftPad + timelineWidth + kTimelineRightPad;

	// ===== 键盘移动帧:选中帧后按 ← / → 左右移动一格 =====
	// 只在窗口聚焦、没有编辑文本/弹窗/按住控件时响应;移动后暂停并把指针移到该帧中央。
	bool revealSelectedFrame = false;
	{
		const ImGuiIO& io = ImGui::GetIO();
		const bool editorFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		const bool blocked = io.WantTextInput || io.KeyCtrl || io.KeyAlt || ImGui::IsAnyItemActive()
			|| ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
		const bool arrowKeysAvailable = editorFocused && !blocked && !m_TimelineDrag.Pressed;
		// 把 ←/→ 的输入所有权临时归本窗口:方向键用于移动选中帧时,ImGui 键盘导航不会再把焦点
		// 移到 FPS/循环等控件上;开始编辑文本、打开弹窗、按住鼠标或焦点离开时立即归还所有权。
		if (arrowKeysAvailable) {
			const ImGuiID arrowKeyOwner = ImGui::GetID("##animation_editor_frame_move_keys");
			ImGui::SetKeyOwner(ImGuiKey_LeftArrow, arrowKeyOwner);
			ImGui::SetKeyOwner(ImGuiKey_RightArrow, arrowKeyOwner);
			int direction = 0;
			if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
				direction = -1;
			} else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
				direction = 1;
			}
			const int from = std::clamp(selectedFrame, 0, frameCount - 1);
			const int to = from + direction;
			if (direction != 0 && to >= 0 && to < frameCount) {
				AnimationFrame moved = std::move(frames[static_cast<std::size_t>(from)]);
				frames.erase(frames.begin() + from);
				frames.insert(frames.begin() + to, std::move(moved));
				selectedFrame = to;
				anim.Playing = false;
				anim.PlaybackTime = (static_cast<float>(to) + 0.5f) * frameDuration;
				frameEdited = true;
				revealSelectedFrame = true;
			}
		} else {
			ImGui::SetKeyOwner(ImGuiKey_LeftArrow, ImGuiKeyOwner_NoOwner);
			ImGui::SetKeyOwner(ImGuiKey_RightArrow, ImGuiKeyOwner_NoOwner);
		}
	}

	const int playingOffset = Vulcanite::Animation::CurrentOffset(anim);
	// 指针时间:循环模式在 [0, 总时长) 内回绕;不循环模式停在总时长(最后一帧)。
	float currentTime = std::isfinite(anim.PlaybackTime) ? std::max(0.0f, anim.PlaybackTime) : 0.0f;
	currentTime = anim.Loop ? std::fmod(currentTime, totalDuration) : std::min(currentTime, totalDuration);

	// 拖动重排中(状态来自上一帧;当前帧的按下/移动在画布内处理):标题读数显示移动目标。
	const bool reorderReadout = m_TimelineDrag.Pressed && m_TimelineDrag.Reordering && !m_TimelineDrag.Cancelled
		&& m_TimelineDrag.SourceFrame >= 0 && m_TimelineDrag.TargetFrame >= 0;

	// ===== 标题行:总时长/每帧时长 + 指针/移动读数(右对齐) =====
	ImGui::AlignTextToFramePadding();
	ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "时间轴");
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("每帧纹理固定为 64×64 像素,按起止时间排列在时间刻度上方\n"
			"纹理左下角/右下角分别对齐该帧的开始/结束播放时间\n"
			"金色指针/金色边框:当前播放帧;蓝色边框:当前选中编辑的帧\n"
			"点击帧选中;拖动帧或按 ←/→ 左右移动(移动时该帧画面浮起高亮)\n"
			"拖动下方刻度定位播放时间并暂停;松开确认移动,Esc 取消");
	}
	ImGui::SameLine(0.0f, 6.0f);
	ImGui::TextDisabled("总时长 %.3f 秒 · %d 帧 × %.3f 秒/帧", totalDuration, frameCount, frameDuration);

	char readout[128];
	if (reorderReadout) {
		std::snprintf(readout, sizeof(readout), "移动帧 %d → 第 %d 位 · 松开确认 · Esc 取消",
			m_TimelineDrag.SourceFrame + 1, m_TimelineDrag.TargetFrame + 1);
	} else {
		std::snprintf(readout, sizeof(readout), "指针 %.3f 秒 · 第 %d / %d 帧",
			static_cast<double>(currentTime), playingOffset + 1, frameCount);
	}
	const float readoutWidth = ImGui::CalcTextSize(readout).x;
	ImGui::SameLine();
	const float remainingWidth = ImGui::GetContentRegionAvail().x;
	if (remainingWidth > readoutWidth + 8.0f) {
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + remainingWidth - readoutWidth);
		ImGui::TextColored(
			reorderReadout ? ImVec4(1.0f, 0.80f, 0.36f, 1.0f) : ImVec4(1.0f, 0.86f, 0.55f, 1.0f), "%s", readout);
	}

	const auto resolveTexturePath = [&](const AnimationFrame& frame) -> const std::string& {
		return frame.TexturePath.empty() ? nodeTexturePath : frame.TexturePath;
	};

	// ===== 画布布局 =====
	// 每帧纹理固定 64×64 像素,横向连续平铺:第 i 帧占 [i*64, (i+1)*64] 像素,
	// 与时间轴 [i/FPS, (i+1)/FPS] 对齐 → 纹理左下角/右下角正好落在该帧的开始/结束时间刻度上。
	const float textLineHeight = ImGui::GetTextLineHeight();
	const float axisLocalY = kTimelineTopPad + tileSize;
	const float labelTopLocal = axisLocalY + kTimelineLabelGap;
	const float canvasHeight = labelTopLocal + textLineHeight + kTimelineBottomPad;
	const float scrollbarHeight = ImGui::GetStyle().ScrollbarSize;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::BeginChild("##animation_timeline", ImVec2(0.0f, canvasHeight + scrollbarHeight + 1.0f),
		ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
	ImGui::PopStyleVar();
	{
		const float visibleWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
		const float scrollX = ImGui::GetScrollX();
		const float maxScroll = std::max(0.0f, contentWidth - visibleWidth);
		const float playheadContentX = kTimelineLeftPad
			+ (totalDuration > 0.0f ? currentTime / totalDuration : 0.0f) * timelineWidth;

		// 播放时自动横向滚动,让指针始终留在可视区域内;循环回到开头时会自动滚回左侧。
		// 鼠标按下(拖动指针/帧或滚动条)时不强行滚动,避免和用户操作打架。
		if (anim.Playing && contentWidth > visibleWidth && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			const float margin = 20.0f;
			float targetScroll = scrollX;
			if (playheadContentX > scrollX + visibleWidth - margin) {
				targetScroll = playheadContentX - (visibleWidth - margin);
			} else if (playheadContentX < scrollX + margin) {
				targetScroll = playheadContentX - margin;
			}
			targetScroll = std::clamp(targetScroll, 0.0f, maxScroll);
			if (std::fabs(targetScroll - scrollX) > 0.5f) {
				ImGui::SetScrollX(targetScroll);
			}
		}

		const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
		const float timelineX0 = canvasMin.x + kTimelineLeftPad;
		const float timelineX1 = timelineX0 + timelineWidth;
		const float axisY = canvasMin.y + axisLocalY;
		const float tileTop = canvasMin.y + kTimelineTopPad;
		const float tileBottom = tileTop + tileSize;

		// 把某一帧滚入可视区(键盘移动/拖动松手后使用)。
		const auto ensureFrameVisible = [&](int index) {
			if (maxScroll <= 0.0f || index < 0 || index >= frameCount) {
				return;
			}
			const float slotX = kTimelineLeftPad + static_cast<float>(index) * tileSize;
			const float margin = 20.0f;
			float target = scrollX;
			if (slotX < scrollX + margin) {
				target = slotX - margin;
			} else if (slotX + tileSize > scrollX + visibleWidth - margin) {
				target = slotX + tileSize - (visibleWidth - margin);
			}
			target = std::clamp(target, 0.0f, maxScroll);
			if (std::fabs(target - scrollX) > 0.5f) {
				ImGui::SetScrollX(target);
			}
		};
		if (revealSelectedFrame) {
			ensureFrameVisible(selectedFrame);
		}

		ImGui::InvisibleButton("##animation_timeline_canvas",
			ImVec2(std::max(contentWidth, visibleWidth), canvasHeight), ImGuiButtonFlags_MouseButtonLeft);
		const bool canvasHovered = ImGui::IsItemHovered();
		const bool canvasActive = ImGui::IsItemActive();
		const bool canvasJustActivated = ImGui::IsItemActivated();

		const ImVec2 mousePos = ImGui::GetMousePos();
		const float mouseContentX = mousePos.x - canvasMin.x;
		const bool mouseInTileBand = mousePos.y >= tileTop && mousePos.y <= tileBottom;
		int hoverFrame = -1;
		if (mouseContentX >= kTimelineLeftPad && mouseContentX <= kTimelineLeftPad + timelineWidth) {
			hoverFrame = std::clamp(
				static_cast<int>((mouseContentX - kTimelineLeftPad) / tileSize), 0, frameCount - 1);
		}
		const bool hoverOnTile = canvasHovered && mouseInTileBand && hoverFrame >= 0;

		// ===== 按下:帧块上按下 → 选中该帧并准备左右移动;刻度区域按下 → 定位播放时间 =====
		if (canvasJustActivated) {
			m_TimelineDrag = TimelineDragState{};
			if (hoverOnTile) {
				m_TimelineDrag.Pressed = true;
				m_TimelineDrag.SourceFrame = hoverFrame;
				m_TimelineDrag.TargetFrame = hoverFrame;
				m_TimelineDrag.PressMouseX = mousePos.x;
				m_TimelineDrag.GrabOffsetX = mousePos.x - (timelineX0 + static_cast<float>(hoverFrame) * tileSize);
				// 点击帧:暂停并让指针落在点击位置,选中该帧。
				const float normalized = std::clamp((mousePos.x - timelineX0) / timelineWidth, 0.0f, 1.0f);
				anim.PlaybackTime = normalized * maxScrubTime;
				anim.Playing = false;
				selectedFrame = hoverFrame;
			}
		}

		// ===== 帧拖动/重排(鼠标仍按住时) =====
		if (m_TimelineDrag.Pressed && canvasActive) {
			if (m_TimelineDrag.Reordering) {
				if (!m_TimelineDrag.Cancelled && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
					// Esc 取消本次移动:帧顺序不变,松开前忽略移动。
					m_TimelineDrag.Cancelled = true;
					m_TimelineDrag.Reordering = false;
					m_TimelineDrag.TargetFrame = m_TimelineDrag.SourceFrame;
				}
			} else if (!m_TimelineDrag.Cancelled
				&& std::fabs(mousePos.x - m_TimelineDrag.PressMouseX) > kTimelineReorderThreshold) {
				m_TimelineDrag.Reordering = true;
			}

			if (m_TimelineDrag.Reordering && !m_TimelineDrag.Cancelled) {
				// 被拖动帧的左边跟随鼠标 → 四舍五入到最近槽位 = 松手后的目标下标。
				const float draggedLeft = mousePos.x - m_TimelineDrag.GrabOffsetX;
				m_TimelineDrag.TargetFrame = std::clamp(
					static_cast<int>(std::lround((draggedLeft - timelineX0) / tileSize)), 0, frameCount - 1);

				// 接近可视区左右边缘时自动横向滚动,便于把帧移动到当前窗口外的位置。
				if (maxScroll > 0.0f) {
					const float visibleLeft = canvasMin.x + scrollX;
					const float visibleRight = visibleLeft + visibleWidth;
					float targetScroll = scrollX;
					if (mousePos.x < visibleLeft + kTimelineEdgeScrollZone) {
						targetScroll = scrollX - kTimelineEdgeScrollStep;
					} else if (mousePos.x > visibleRight - kTimelineEdgeScrollZone) {
						targetScroll = scrollX + kTimelineEdgeScrollStep;
					}
					targetScroll = std::clamp(targetScroll, 0.0f, maxScroll);
					if (std::fabs(targetScroll - scrollX) > 0.5f) {
						ImGui::SetScrollX(targetScroll);
					}
				}
			}
		}

		// ===== 松开:提交左右移动(一次拖动在松开时提交为一次修改,只产生一步撤销) =====
		if (m_TimelineDrag.Pressed && !canvasActive) {
			// 只有鼠标真正松开才提交;拖动中按 Esc(ImGui 会先清掉 active 项)或窗口失焦等
			// 意外中止一律取消,避免把未确认的移动写进场景。
			const bool mouseReleased = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
			const bool cancelledByEsc = ImGui::IsKeyPressed(ImGuiKey_Escape);
			const bool commitMove = mouseReleased && !cancelledByEsc
				&& m_TimelineDrag.Reordering && !m_TimelineDrag.Cancelled
				&& m_TimelineDrag.SourceFrame >= 0 && m_TimelineDrag.TargetFrame >= 0
				&& m_TimelineDrag.SourceFrame < frameCount && m_TimelineDrag.TargetFrame < frameCount
				&& m_TimelineDrag.SourceFrame != m_TimelineDrag.TargetFrame;
			if (commitMove) {
				const int from = m_TimelineDrag.SourceFrame;
				const int to = m_TimelineDrag.TargetFrame;
				AnimationFrame moved = std::move(frames[static_cast<std::size_t>(from)]);
				frames.erase(frames.begin() + from);
				frames.insert(frames.begin() + to, std::move(moved));
				selectedFrame = to;
				anim.Playing = false;
				anim.PlaybackTime = (static_cast<float>(to) + 0.5f) * frameDuration;
				frameEdited = true;
				ensureFrameVisible(to);
			}
			m_TimelineDrag = TimelineDragState{};
		}

		// 不按在帧块上的拖动(下方刻度/留白):定位播放时间并暂停;选中帧跟随指针所在帧。
		// 只改运行时状态,不标脏、不写回场景。
		const bool scrubbing = canvasActive && !m_TimelineDrag.Pressed;
		if (scrubbing) {
			const float normalized = std::clamp((mousePos.x - timelineX0) / timelineWidth, 0.0f, 1.0f);
			anim.PlaybackTime = normalized * maxScrubTime;
			anim.Playing = false;
			selectedFrame = Vulcanite::Animation::CurrentOffset(anim);
		}

		// ===== 当前要显示的时间/帧(始终读取最新运行时状态) =====
		float viewTime = std::isfinite(anim.PlaybackTime) ? std::max(0.0f, anim.PlaybackTime) : 0.0f;
		viewTime = anim.Loop ? std::fmod(viewTime, totalDuration) : std::min(viewTime, totalDuration);
		const int viewOffset = Vulcanite::Animation::CurrentOffset(anim);
		const float normalizedTime = totalDuration > 0.0f ? viewTime / totalDuration : 0.0f;
		const float playheadX = timelineX0 + normalizedTime * timelineWidth;

		const bool reordering = m_TimelineDrag.Pressed && m_TimelineDrag.Reordering && !m_TimelineDrag.Cancelled;
		const int reorderSource = reordering ? std::clamp(m_TimelineDrag.SourceFrame, 0, frameCount - 1) : -1;
		const int reorderTarget = reordering ? std::clamp(m_TimelineDrag.TargetFrame, 0, frameCount - 1) : -1;
		const int highlightIndex = reordering ? reorderTarget : viewOffset;

		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ImU32 goldColor = IM_COL32(255, 196, 72, 255);

		const auto drawFrameImage = [&](int frameIndex, const ImVec2& rectMin, const ImVec2& rectMax) {
			const std::string& effectivePath = resolveTexturePath(frames[static_cast<std::size_t>(frameIndex)]);
			const PreviewEntry* preview = GetPreview(effectivePath, nodeFilterMode);
			if (preview != nullptr && preview->ImGuiTextureId != 0 && preview->Texture != nullptr) {
				const AnimationFrame& frame = frames[static_cast<std::size_t>(frameIndex)];
				UiImageSampler::AddImage(drawList, preview->ImGuiTextureId, rectMin, rectMax,
					ImVec2(frame.UVMin.x, frame.UVMin.y),
					ImVec2(frame.UVMax.x, frame.UVMax.y),
					nodeFilterMode);
			} else {
				const char* placeholder = effectivePath.empty() ? "无" : "!";
				const ImVec2 textSize = ImGui::CalcTextSize(placeholder);
				drawList->AddText(
					ImVec2(rectMin.x + (tileSize - textSize.x) * 0.5f, rectMin.y + (tileSize - textSize.y) * 0.5f),
					IM_COL32(150, 155, 165, 255), placeholder);
			}
		};
		const auto drawFrameBadge = [&](int frameIndex, const ImVec2& rectMin, bool highlighted) {
			char indexLabel[16];
			std::snprintf(indexLabel, sizeof(indexLabel), "%d", frameIndex + 1);
			const ImVec2 labelSize = ImGui::CalcTextSize(indexLabel);
			const ImVec2 badgeMin(rectMin.x + 4.0f, rectMin.y + 4.0f);
			const ImVec2 badgeMax(
				badgeMin.x + std::max(18.0f, labelSize.x + 8.0f),
				badgeMin.y + labelSize.y + 2.0f);
			drawList->AddRectFilled(badgeMin, badgeMax,
				highlighted ? goldColor : IM_COL32(12, 13, 16, 195), 3.0f);
			drawList->AddText(
				ImVec2(badgeMin.x + (badgeMax.x - badgeMin.x - labelSize.x) * 0.5f, badgeMin.y + 1.0f),
				highlighted ? IM_COL32(28, 24, 14, 255) : IM_COL32(228, 231, 238, 255), indexLabel);
		};

		// ===== 1) 每帧纹理:固定 64×64,连续平铺,底边与时间轴轴线重合 =====
		for (int i = 0; i < frameCount; ++i) {
			const float tileX0 = timelineX0 + static_cast<float>(i) * tileSize;
			const float tileX1 = tileX0 + tileSize;
			const ImVec2 tileMin(tileX0, tileTop);
			const ImVec2 tileMax(tileX1, tileBottom);

			if (reordering) {
				if (i == reorderSource) {
					// 被移动帧的原始槽位:画面已浮起到目标位置,这里留占位。
					drawList->AddRectFilled(tileMin, tileMax, IM_COL32(20, 21, 26, 255));
					drawList->AddRect(tileMin, tileMax, IM_COL32(92, 98, 112, 255), 0.0f, 0, 1.0f);
					const char* movingLabel = "移动";
					const ImVec2 textSize = ImGui::CalcTextSize(movingLabel);
					drawList->AddText(
						ImVec2(tileMin.x + (tileSize - textSize.x) * 0.5f, tileMin.y + (tileSize - textSize.y) * 0.5f),
						IM_COL32(128, 134, 148, 255), movingLabel);
					continue;
				}
				drawList->AddRectFilled(tileMin, tileMax, IM_COL32(26, 27, 32, 255));
				drawFrameImage(i, tileMin, tileMax);
				drawList->AddRect(tileMin, tileMax, IM_COL32(58, 62, 72, 255), 0.0f, 0, 1.0f);
				drawFrameBadge(i, tileMin, false);
				continue;
			}

			const bool isPlayingFrame = (i == viewOffset);
			drawList->AddRectFilled(tileMin, tileMax, IM_COL32(26, 27, 32, 255));
			drawFrameImage(i, tileMin, tileMax);
			drawList->AddRect(tileMin, tileMax, IM_COL32(58, 62, 72, 255), 0.0f, 0, 1.0f);

			// 当前播放帧:金色高亮 + 外框;否则选中帧蓝色边框、悬停帧浅色细框。
			if (isPlayingFrame) {
				drawList->AddRectFilled(tileMin, tileMax, IM_COL32(255, 196, 72, 26));
				drawList->AddRect(ImVec2(tileMin.x + 1.0f, tileMin.y + 1.0f),
					ImVec2(tileMax.x - 1.0f, tileMax.y - 1.0f), goldColor, 0.0f, 0, 2.0f);
			} else if (i == selectedFrame) {
				drawList->AddRect(ImVec2(tileMin.x + 1.0f, tileMin.y + 1.0f),
					ImVec2(tileMax.x - 1.0f, tileMax.y - 1.0f), IM_COL32(96, 170, 255, 255), 0.0f, 0, 2.0f);
			} else if (hoverOnTile && i == hoverFrame) {
				drawList->AddRect(tileMin, tileMax, IM_COL32(160, 178, 205, 190), 0.0f, 0, 1.0f);
			}
			drawFrameBadge(i, tileMin, isPlayingFrame);
		}

		// ===== 2) 时间刻度(位于纹理下方;轴线贴着纹理底边) =====
		drawList->AddLine(ImVec2(timelineX0, axisY), ImVec2(timelineX1, axisY), IM_COL32(125, 131, 145, 255), 1.0f);
		for (int i = 0; i <= frameCount; ++i) {
			const float tickX = timelineX0 + static_cast<float>(i) * tileSize;
			// 每帧起始刻度(第 frameCount 个刻度 = 总时长)。
			drawList->AddLine(ImVec2(tickX, axisY), ImVec2(tickX, axisY + 6.0f), IM_COL32(138, 144, 158, 255), 1.0f);
			if (i < frameCount) {
				// 半帧小刻度。
				drawList->AddLine(ImVec2(tickX + tileSize * 0.5f, axisY),
					ImVec2(tickX + tileSize * 0.5f, axisY + 3.0f), IM_COL32(96, 102, 115, 255), 1.0f);
			}
			char timeLabel[32];
			std::snprintf(timeLabel, sizeof(timeLabel), "%.3fs", static_cast<double>(i) * frameDuration);
			const ImVec2 textSize = ImGui::CalcTextSize(timeLabel);
			const ImU32 labelColor = (i == highlightIndex) ? goldColor : IM_COL32(172, 178, 190, 255);
			drawList->AddText(ImVec2(tickX - textSize.x * 0.5f, axisY + kTimelineLabelGap), labelColor, timeLabel);
		}

		// ===== 3) 正在移动的帧 / 播放指针 =====
		if (reordering) {
			// 被移动帧的画面浮起到目标槽位(仍为固定 64×64),阴影 + 金色描边/外发光 + 金色角标,
			// 顶部金色三角指向它,时间轴对应槽位底边也以金线标出 —— 移动期间该帧始终高亮。
			const float ghostX0 = timelineX0 + static_cast<float>(reorderTarget) * tileSize;
			const ImVec2 ghostMin(ghostX0, tileTop);
			const ImVec2 ghostMax(ghostX0 + tileSize, tileBottom);
			drawList->AddRectFilled(ImVec2(ghostMin.x + 2.0f, ghostMin.y + 3.0f),
				ImVec2(ghostMax.x + 2.0f, ghostMax.y + 3.0f), IM_COL32(0, 0, 0, 150), 2.0f);
			drawList->AddRectFilled(ghostMin, ghostMax, IM_COL32(26, 27, 32, 255));
			drawFrameImage(reorderSource, ghostMin, ghostMax);
			drawList->AddRectFilled(ghostMin, ghostMax, IM_COL32(255, 196, 72, 36));
			drawList->AddRect(ImVec2(ghostMin.x - 2.0f, ghostMin.y - 2.0f),
				ImVec2(ghostMax.x + 2.0f, ghostMax.y + 2.0f), IM_COL32(255, 196, 72, 90), 2.0f, 0, 4.0f);
			drawList->AddRect(ghostMin, ghostMax, goldColor, 0.0f, 0, 2.5f);
			drawFrameBadge(reorderSource, ghostMin, true);
			const float centerX = (ghostMin.x + ghostMax.x) * 0.5f;
			drawList->AddTriangleFilled(
				ImVec2(centerX - 6.5f, canvasMin.y + 1.0f),
				ImVec2(centerX + 6.5f, canvasMin.y + 1.0f),
				ImVec2(centerX, canvasMin.y + 10.0f),
				goldColor);
			drawList->AddLine(ImVec2(ghostMin.x, axisY), ImVec2(ghostMax.x, axisY), goldColor, 2.0f);
		} else {
			// 播放指针:金色竖线贯穿当前播放帧,顶部向下三角指向该帧,圆点落在时间轴上。
			drawList->AddLine(ImVec2(playheadX, tileTop - 3.0f), ImVec2(playheadX, axisY + 7.0f), IM_COL32(0, 0, 0, 140), 4.0f);
			drawList->AddLine(ImVec2(playheadX, tileTop - 3.0f), ImVec2(playheadX, axisY + 7.0f), goldColor, 2.0f);
			drawList->AddTriangleFilled(
				ImVec2(playheadX - 6.5f, canvasMin.y + 1.0f),
				ImVec2(playheadX + 6.5f, canvasMin.y + 1.0f),
				ImVec2(playheadX, canvasMin.y + 10.0f),
				goldColor);
			drawList->AddCircleFilled(ImVec2(playheadX, axisY), 3.2f, goldColor);
		}

		// 鼠标提示:帧块上显示左右拖动光标;暂停且未拖动时显示帧信息与操作提示。
		if (reordering || hoverOnTile) {
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		}
		if (!scrubbing && !reordering && !m_TimelineDrag.Pressed && !anim.Playing
			&& ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
			ImGui::BeginTooltip();
			if (hoverOnTile) {
				const float startTime = static_cast<float>(hoverFrame) * frameDuration;
				const float endTime = startTime + frameDuration;
				const std::string& hoverPath = resolveTexturePath(frames[static_cast<std::size_t>(hoverFrame)]);
				ImGui::Text("帧 %d · %.3f ~ %.3f 秒", hoverFrame + 1, startTime, endTime);
				ImGui::TextDisabled("%s", hoverPath.empty() ? "(无纹理)" : hoverPath.c_str());
				ImGui::Separator();
				ImGui::TextDisabled("点击:选中并暂停在此帧\n拖动或 ←/→:左右移动该帧(移动时高亮)\n拖动下方时间刻度:定位播放时间");
			} else {
				ImGui::Text("时间轴 · 总时长 %.3f 秒", totalDuration);
				ImGui::Separator();
				ImGui::TextDisabled("点击/拖动:定位播放时间并暂停(仅运行时,不改场景)");
			}
			ImGui::EndTooltip();
		}
	}
	ImGui::EndChild();
}

void AnimationEditorWindow::DrawFrameCropPopup(Vulcanite::AnimationPlayerComponent& anim,
	std::vector<AnimationFrame>& frames,
	Vulcanite::TextureFilterMode nodeFilterMode,
	int& selectedFrame,
	bool& frameEdited) {
	const char* const kCropPopupId = "裁剪纹理区域##frame_crop_modal";
	if (m_FrameCrop.OpenRequested) {
		ImGui::OpenPopup(kCropPopupId);
		m_FrameCrop.OpenRequested = false;
		// 裁剪期间暂停播放:时间轴与当前帧保持静止,关闭弹窗后由用户决定是否继续播放。
		anim.Playing = false;
	}

	// 居中显示裁剪窗口;小屏时收缩到工作区以内。
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const ImVec2 popupSize(
		std::min(700.0f, std::max(420.0f, viewport->WorkSize.x - 32.0f)),
		std::min(840.0f, std::max(420.0f, viewport->WorkSize.y - 32.0f)));
	const ImVec2 popupPos(
		viewport->WorkPos.x + std::max(0.0f, (viewport->WorkSize.x - popupSize.x) * 0.5f),
		viewport->WorkPos.y + std::max(0.0f, (viewport->WorkSize.y - popupSize.y) * 0.5f));
	ImGui::SetNextWindowPos(popupPos, ImGuiCond_Appearing);
	ImGui::SetNextWindowSize(popupSize, ImGuiCond_Appearing);

	if (!ImGui::BeginPopupModal(kCropPopupId, nullptr, ImGuiWindowFlags_NoSavedSettings)) {
		// 弹窗被 Esc 或外部关闭:丢弃尚未确认的草稿,不改帧列表。
		if (m_FrameCrop.ActiveMode != FrameCropState::Mode::None) {
			m_FrameCrop = FrameCropState{};
		}
		return;
	}

	const FrameCropState::Mode mode = m_FrameCrop.ActiveMode;
	const bool insertMode = (mode == FrameCropState::Mode::InsertBefore);
	const bool editMode = (mode == FrameCropState::Mode::EditSelected);
	if (!insertMode && !editMode) {
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}
	// 添加帧:确认时直接以当前选中的帧为插入目标(插到它前面),不复用可能失效的旧下标,
	// 避免任何情况下退化为插入到第 1 帧前面;弹窗打开期间选中帧不会变化。
	// 编辑裁剪:仍写回打开弹窗时记录的那一帧。
	const int targetIndex = insertMode
		? std::clamp(selectedFrame, 0, static_cast<int>(frames.size()))
		: m_FrameCrop.TargetFrame;

	const auto closeDialog = [&]() {
		ImGui::CloseCurrentPopup();
		m_FrameCrop = FrameCropState{};
	};
	const auto applyAndClose = [&]() {
		if (insertMode) {
			if (targetIndex >= 0 && targetIndex <= static_cast<int>(frames.size())) {
				AnimationFrame newFrame;
				newFrame.TexturePath.clear();   // 新帧使用节点的 Texture 2D 纹理
				newFrame.UVMin = m_FrameCrop.UVMin;
				newFrame.UVMax = m_FrameCrop.UVMax;
				// 插到当前选中帧前面:新帧占用选中帧原来的下标,原选中帧及后续帧依次后移一位。
				frames.insert(frames.begin() + targetIndex, newFrame);
				selectedFrame = targetIndex;
				const float frameDuration = 1.0f / std::max(Vulcanite::Animation::kMinFPS, anim.FramesPerSecond);
				anim.Playing = false;
				anim.PlaybackTime = (static_cast<float>(selectedFrame) + 0.5f) * frameDuration;
				frameEdited = true;
			}
		} else if (targetIndex >= 0 && targetIndex < static_cast<int>(frames.size())) {
			AnimationFrame& frame = frames[static_cast<std::size_t>(targetIndex)];
			frame.UVMin = m_FrameCrop.UVMin;
			frame.UVMax = m_FrameCrop.UVMax;
			frameEdited = true;
		}
		closeDialog();
	};

	// ===== 标题与模式说明 =====
	if (insertMode) {
		ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "添加帧");
		ImGui::SameLine(0.0f, 8.0f);
		ImGui::Text("将在当前第 %d 帧前面插入新帧:从节点 Texture 2D 纹理中裁剪区域",
			std::clamp(targetIndex, 0, static_cast<int>(frames.size()) - 1) + 1);
	} else {
		ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.32f, 1.0f), "编辑帧裁剪");
		ImGui::SameLine(0.0f, 8.0f);
		ImGui::Text("当前第 %d / %d 帧:拖动四角,选择该帧在纹理上的显示区域",
			std::clamp(targetIndex, 0, static_cast<int>(frames.size()) - 1) + 1,
			static_cast<int>(frames.size()));
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
		// Esc 取消:不写回任何改动。
		closeDialog();
		ImGui::EndPopup();
		return;
	}

	const PreviewEntry* preview = GetPreview(m_FrameCrop.TexturePath, nodeFilterMode);
	const bool textureReady = preview != nullptr && preview->Texture != nullptr && preview->ImGuiTextureId != 0;
	const std::string textureLabel = m_FrameCrop.TexturePath.empty()
		? std::string("(无纹理)") : FileNameOf(m_FrameCrop.TexturePath);
	const bool frameUsesCustomTexture = editMode && targetIndex >= 0
		&& targetIndex < static_cast<int>(frames.size())
		&& !frames[static_cast<std::size_t>(targetIndex)].TexturePath.empty();
	if (textureReady) {
		ImGui::TextDisabled("纹理: %s (%ux%u) · %s · %s", textureLabel.c_str(),
			preview->Texture->GetWidth(), preview->Texture->GetHeight(),
			frameUsesCustomTexture ? "当前帧的独立纹理" : "节点 Texture 2D",
			nodeFilterMode == Vulcanite::TextureFilterMode::Nearest ? "最近邻采样" : "线性采样");
	} else {
		ImGui::TextDisabled("纹理: %s", textureLabel.c_str());
	}
	if (ImGui::IsItemHovered() && !m_FrameCrop.TexturePath.empty()) {
		ImGui::SetTooltip("%s", m_FrameCrop.TexturePath.c_str());
	}
	ImGui::Separator();

	if (!textureReady) {
		ImGui::Spacing();
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "纹理未加载或不存在,无法裁剪区域。");
		ImGui::TextDisabled("请先在 Inspector → Texture 2D 中为节点设置可用的纹理。");
		ImGui::Spacing();
		if (ImGui::Button("取消", ImVec2(64.0f, 0.0f))) {
			closeDialog();
		}
		ImGui::EndPopup();
		return;
	}

	const uint32_t texW = preview->Texture->GetWidth();
	const uint32_t texH = preview->Texture->GetHeight();
	const float texWf = static_cast<float>(texW);
	const float texHf = static_cast<float>(texH);

	// ===== 画布:剩余高度留给底部操作行/坐标尺寸输入行/读数/取消确定 =====
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float canvasW = std::max(160.0f, avail.x);
	const float canvasH = std::max(180.0f, std::min(avail.y - 152.0f, 580.0f));
	const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
	const ImVec2 canvasMax(canvasMin.x + canvasW, canvasMin.y + canvasH);

	ImGui::InvisibleButton("##frame_crop_canvas", ImVec2(canvasW, canvasH), ImGuiButtonFlags_MouseButtonLeft);
	const bool canvasHovered = ImGui::IsItemHovered();
	const bool canvasActive = ImGui::IsItemActive();
	const bool canvasActivated = ImGui::IsItemActivated();

	// 纹理按整数倍放大(像素风保持清晰),放不下时按比例缩小;始终居中。
	const float innerW = std::max(1.0f, canvasW - 2.0f * kCropCanvasMargin);
	const float innerH = std::max(1.0f, canvasH - 2.0f * kCropCanvasMargin);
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

	// 四个角点:当前位置来自草稿 UV Min / UV Max (0=左上, 1=右上, 2=左下, 3=右下)。
	ImVec2 corners[4];
	corners[0] = ImVec2(imgMin.x + m_FrameCrop.UVMin.x * imgW, imgMin.y + m_FrameCrop.UVMin.y * imgH);
	corners[1] = ImVec2(imgMin.x + m_FrameCrop.UVMax.x * imgW, imgMin.y + m_FrameCrop.UVMin.y * imgH);
	corners[2] = ImVec2(imgMin.x + m_FrameCrop.UVMin.x * imgW, imgMin.y + m_FrameCrop.UVMax.y * imgH);
	corners[3] = ImVec2(imgMin.x + m_FrameCrop.UVMax.x * imgW, imgMin.y + m_FrameCrop.UVMax.y * imgH);

	const auto hitTestCorner = [&corners](const ImVec2& mousePos) -> int {
		int best = -1;
		float bestDistSq = kCropHandleHitRadius * kCropHandleHitRadius;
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
		m_FrameCrop.DragCorner = hitTestCorner(io.MousePos);
	}
	const bool dragging = canvasActive && m_FrameCrop.DragCorner >= 0;
	if (dragging) {
		const float rawU = std::clamp((io.MousePos.x - imgMin.x) / imgW, 0.0f, 1.0f);
		const float rawV = std::clamp((io.MousePos.y - imgMin.y) / imgH, 0.0f, 1.0f);
		const auto snapped = [this](float value, uint32_t size) -> float {
			if (!m_FrameCrop.SnapToPixel) {
				return value;
			}
			return static_cast<float>(std::lround(value * static_cast<float>(size))) / static_cast<float>(size);
		};
		const float u = std::clamp(snapped(rawU, texW), 0.0f, 1.0f);
		const float v = std::clamp(snapped(rawV, texH), 0.0f, 1.0f);
		// 最小尺寸:吸附时至少 1 像素;关闭吸附时至少 0.0001,避免翻转/零面积。
		const float gapU = m_FrameCrop.SnapToPixel ? 1.0f / texWf : 0.0001f;
		const float gapV = m_FrameCrop.SnapToPixel ? 1.0f / texHf : 0.0001f;

		glm::vec2 uvMin = m_FrameCrop.UVMin;
		glm::vec2 uvMax = m_FrameCrop.UVMax;
		// 水平方向:拖左边两个角改 Min.U,拖右边两个角改 Max.U;不允许越过另一边。
		if (m_FrameCrop.DragCorner == 0 || m_FrameCrop.DragCorner == 2) {
			uvMin.x = std::min(u, std::max(0.0f, uvMax.x - gapU));
		} else {
			uvMax.x = std::max(u, std::min(1.0f, uvMin.x + gapU));
		}
		// 垂直方向:拖上面两个角改 Min.V,拖下面两个角改 Max.V。
		if (m_FrameCrop.DragCorner == 0 || m_FrameCrop.DragCorner == 1) {
			uvMin.y = std::min(v, std::max(0.0f, uvMax.y - gapV));
		} else {
			uvMax.y = std::max(v, std::min(1.0f, uvMin.y + gapV));
		}
		m_FrameCrop.UVMin = uvMin;
		m_FrameCrop.UVMax = uvMax;
	}
	if (!canvasActive) {
		m_FrameCrop.DragCorner = -1;
	}
	const int hoverCorner = (canvasHovered && !canvasActive) ? hitTestCorner(io.MousePos) : -1;

	// ===== 绘制:画布底、棋盘格、纹理、区域外压暗、金色边框、四个拖点 =====
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(canvasMin, canvasMax, IM_COL32(22, 23, 27, 255), 5.0f);
	drawList->AddRect(canvasMin, canvasMax, IM_COL32(58, 62, 72, 255), 5.0f, 0, 1.0f);

	// 透明像素下方画棋盘格,方便看清纹理边界。
	drawList->PushClipRect(imgMin, imgMax, true);
	for (float y = imgMin.y; y < imgMax.y; y += kCropCheckerSize) {
		for (float x = imgMin.x; x < imgMax.x; x += kCropCheckerSize) {
			const int ix = static_cast<int>((x - imgMin.x) / kCropCheckerSize);
			const int iy = static_cast<int>((y - imgMin.y) / kCropCheckerSize);
			const ImU32 tileColor = ((ix + iy) & 1) != 0
				? IM_COL32(78, 82, 92, 255)
				: IM_COL32(56, 59, 67, 255);
			drawList->AddRectFilled(
				ImVec2(x, y),
				ImVec2(std::min(x + kCropCheckerSize, imgMax.x), std::min(y + kCropCheckerSize, imgMax.y)),
				tileColor);
		}
	}
	UiImageSampler::AddImage(drawList, preview->ImGuiTextureId, imgMin, imgMax,
		ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), nodeFilterMode);

	const ImVec2 regMin(imgMin.x + m_FrameCrop.UVMin.x * imgW, imgMin.y + m_FrameCrop.UVMin.y * imgH);
	const ImVec2 regMax(imgMin.x + m_FrameCrop.UVMax.x * imgW, imgMin.y + m_FrameCrop.UVMax.y * imgH);
	const ImU32 dimColor = IM_COL32(10, 11, 14, 150);
	if (regMin.y > imgMin.y) {
		drawList->AddRectFilled(imgMin, ImVec2(imgMax.x, regMin.y), dimColor);
	}
	if (regMax.y < imgMax.y) {
		drawList->AddRectFilled(ImVec2(imgMin.x, regMax.y), imgMax, dimColor);
	}
	if (regMin.x > imgMin.x) {
		drawList->AddRectFilled(ImVec2(imgMin.x, regMin.y), ImVec2(regMin.x, regMax.y), dimColor);
	}
	if (regMax.x < imgMax.x) {
		drawList->AddRectFilled(ImVec2(regMax.x, regMin.y), ImVec2(imgMax.x, regMax.y), dimColor);
	}
	drawList->PopClipRect();

	// 截取区域边框:区域外压暗后仍能清楚看到选中的内容。
	drawList->AddRect(regMin, regMax, IM_COL32(255, 196, 72, 255), 0.0f, 0, 2.0f);

	// 先画普通状态的拖点,再画悬停/拖动中的拖点(后画在上层,重叠时可见)。
	for (int pass = 0; pass < 2; ++pass) {
		for (int i = 0; i < 4; ++i) {
			const bool activeCorner = (dragging && m_FrameCrop.DragCorner == i);
			const bool highlighted = activeCorner || (hoverCorner == i);
			if ((pass == 0) == highlighted) {
				continue;
			}
			const float radius = activeCorner ? (kCropHandleRadius + 1.0f)
				: (hoverCorner == i ? (kCropHandleRadius + 0.5f) : kCropHandleRadius);
			drawList->AddCircleFilled(corners[i], radius + 2.0f, IM_COL32(18, 19, 23, 255), 20);
			drawList->AddCircleFilled(corners[i], radius, activeCorner
				? IM_COL32(255, 228, 150, 255)
				: IM_COL32(255, 196, 72, 255), 20);
			drawList->AddCircleFilled(corners[i], 2.0f, IM_COL32(255, 255, 255, 255), 12);
		}
	}

	// 光标提示 + 角点悬浮提示
	if (dragging || hoverCorner >= 0) {
		const int corner = dragging ? m_FrameCrop.DragCorner : hoverCorner;
		const bool diagonalNWSE = (corner == 0 || corner == 3);
		ImGui::SetMouseCursor(diagonalNWSE ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
		if (!dragging && hoverCorner >= 0) {
			ImGui::SetTooltip("%s", kCropCornerTips[hoverCorner]);
		}
	}

	// ===== 操作行:像素吸附 / 重置为整张纹理 =====
	ImGui::Checkbox("像素吸附", &m_FrameCrop.SnapToPixel);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("开启:拖动四角时吸附到整数像素边界(UV = 像素 / 纹理尺寸)\n关闭:拖动可自由选择任意浮点 UV\n下方坐标/尺寸输入框始终按整数像素设置");
	}
	ImGui::SameLine();
	if (ImGui::Button("重置为整张纹理")) {
		m_FrameCrop.UVMin = { 0.0f, 0.0f };
		m_FrameCrop.UVMax = { 1.0f, 1.0f };
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("把本次裁剪选区恢复为整张纹理(仍需点「确定」才生效)");
	}
	ImGui::SameLine();
	ImGui::TextDisabled("拖动四角选择区域");

	// ===== 精确像素输入:左上角 X / Y 与黄色裁剪框宽(X) / 高(Y) =====
	ImGui::Spacing();
	CropPixelFields::Draw("frame_crop_pixel_fields", texW, texH, m_FrameCrop.UVMin, m_FrameCrop.UVMax);
	ImGui::Spacing();

	// ===== UV / 像素读数 =====
	ImGui::Text("UV Min (%.4f, %.4f)  →  UV Max (%.4f, %.4f)",
		m_FrameCrop.UVMin.x, m_FrameCrop.UVMin.y, m_FrameCrop.UVMax.x, m_FrameCrop.UVMax.y);
	ImGui::SameLine();
	const int px0 = static_cast<int>(std::lround(m_FrameCrop.UVMin.x * texWf));
	const int py0 = static_cast<int>(std::lround(m_FrameCrop.UVMin.y * texHf));
	const int px1 = static_cast<int>(std::lround(m_FrameCrop.UVMax.x * texWf));
	const int py1 = static_cast<int>(std::lround(m_FrameCrop.UVMax.y * texHf));
	ImGui::TextDisabled("像素 X %d..%d, Y %d..%d  (%d×%d)", px0, px1, py0, py1, px1 - px0, py1 - py0);

	// ===== 底部:提示 + 取消 / 确定 =====
	const float hintStartX = ImGui::GetCursorPosX();
	const float rightEdgeX = hintStartX + ImGui::GetContentRegionAvail().x;
	constexpr float kDialogButtonWidth = 64.0f;
	constexpr float kDialogButtonSpacing = 6.0f;
	const float dialogButtonsWidth = kDialogButtonWidth * 2.0f + kDialogButtonSpacing;
	const float dialogButtonsX = rightEdgeX - dialogButtonsWidth;
	const char* hintText = insertMode
		? "确定后插入到选中帧之前;取消不插入"
		: "确定后写回当前帧 UV;取消不修改";
	if (dialogButtonsX - 10.0f - hintStartX >= ImGui::CalcTextSize(hintText).x) {
		ImGui::TextDisabled("%s", hintText);
		ImGui::SameLine();
	}
	ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), dialogButtonsX));
	if (ImGui::Button("取消", ImVec2(kDialogButtonWidth, 0.0f))) {
		closeDialog();
		ImGui::EndPopup();
		return;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip(insertMode ? "关闭裁剪窗口,不插入新帧" : "关闭裁剪窗口,不修改当前帧");
	}
	ImGui::SameLine(0.0f, kDialogButtonSpacing);
	if (ImGui::Button("确定", ImVec2(kDialogButtonWidth, 0.0f))) {
		applyAndClose();
		ImGui::EndPopup();
		return;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip(insertMode
			? "把裁剪区域作为新帧插入到当前选中帧前面(使用节点 Texture 2D)"
			: "把裁剪区域写回当前帧的 UV(可 Ctrl+Z 撤销)");
	}
	ImGui::EndPopup();
}

void AnimationEditorWindow::DrawWindowList() {
	// 首次打开时出现在主视口中央;之后的尺寸/位置由 imgui.ini 记住,可以自由拖动/停靠/缩放。
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	// 时间轴需要横向空间(固定 64px 缩略图 + 可横向滚动),默认窗口比原先更大;小屏时自动收窄。
	const ImVec2 defaultSize(
		std::min(940.0f, std::max(320.0f, viewport->WorkSize.x - 20.0f)),
		std::min(780.0f, std::max(320.0f, viewport->WorkSize.y - 20.0f)));
	const ImVec2 defaultPos(
		viewport->WorkPos.x + std::max(0.0f, (viewport->WorkSize.x - defaultSize.x) * 0.5f),
		viewport->WorkPos.y + std::max(0.0f, (viewport->WorkSize.y - defaultSize.y) * 0.5f));
	ImGui::SetNextWindowPos(defaultPos, ImGuiCond_FirstUseEver);
	// 旧布局里保存的 660×670 尺寸装不下时间轴 + 帧属性:把最小尺寸抬到 720×720(仍可继续放大);
	// 视口更小时按视口尺寸收缩,避免窗口超出屏幕。
	ImGui::SetNextWindowSizeConstraints(
		ImVec2(std::min(720.0f, viewport->WorkSize.x), std::min(720.0f, viewport->WorkSize.y)),
		ImVec2(FLT_MAX, FLT_MAX));
	ImGui::SetNextWindowSize(defaultSize, ImGuiCond_FirstUseEver);

	// 时间轴占据窗口内大片区域:临时启用「只有标题栏可拖动窗口」,避免在时间轴上拖动/点击空白处时
	// 把整个窗口带着移动(标题栏拖动仍正常)。ImGui 在 Begin 时读取该开关,随后立即恢复,不影响其它窗口。
	ImGuiIO& io = ImGui::GetIO();
	const bool previousTitleBarOnlyMove = io.ConfigWindowsMoveFromTitleBarOnly;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	const bool windowOpen = BeginWindow();
	io.ConfigWindowsMoveFromTitleBarOnly = previousTitleBarOnlyMove;
	if (!windowOpen) {
		m_TimelineDrag = TimelineDragState{};
		m_FrameCrop = FrameCropState{};
		ImGui::End();
		return;
	}

	if (ImGui::IsWindowAppearing()) {
		RefreshTextureChoices();
		m_SelectedFrame = 0;
		m_TimelineDrag = TimelineDragState{};
		m_FrameCrop = FrameCropState{};
	}

	Vulcanite::Scene* scene = m_Scenes != nullptr ? m_Scenes->GetActiveScene() : nullptr;
	entt::entity target = entt::null;
	if (scene != nullptr && SelectedEntity != entt::null && scene->GetRegistry().valid(SelectedEntity)) {
		target = SelectedEntity;
	}
	if (target != m_LastTarget) {
		m_LastTarget = target;
		m_SelectedFrame = 0;
		m_TimelineDrag = TimelineDragState{};
		m_FrameCrop = FrameCropState{};
	}

	if (target == entt::null) {
		ImGui::TextDisabled("请先在 Hierarchy 中选择一个 AnimationPlayer 节点。");
		ImGui::End();
		return;
	}

	auto& registry = scene->GetRegistry();
	auto* anim = registry.try_get<Vulcanite::AnimationPlayerComponent>(target);
	if (anim == nullptr) {
		ImGui::TextDisabled("所选节点不是 AnimationPlayer。请选择 AnimationPlayer 节点后编辑帧序列。");
		ImGui::End();
		return;
	}
	Vulcanite::Animation::Normalize(*anim);

	const auto* nodeTexture = registry.try_get<Vulcanite::Texture2DComponent>(target);
	const std::string nodeTexturePath = nodeTexture != nullptr ? nodeTexture->TextureFilePath : std::string();
	// 运行时所有帧纹理都用节点 Texture 2D 的采样方式渲染;预览/缩略图保持同样的采样方式。
	const Vulcanite::TextureFilterMode nodeFilterMode = nodeTexture != nullptr
		? nodeTexture->FilterMode
		: Vulcanite::TextureFilterMode::Linear;

	// 显示/编辑用帧列表:网格模式按当前网格临时派生(不写场景);自定义模式直接复制保存的帧。
	const bool gridMode = anim->Frames.empty();
	std::vector<AnimationFrame> frames;
	if (gridMode) {
		const int count = anim->FrameCount;
		frames.reserve(static_cast<std::size_t>(std::max(1, count)));
		for (int i = 0; i < count; ++i) {
			AnimationFrame frame;
			Vulcanite::Animation::GetFrameUV(*anim, anim->StartFrame + i, frame.UVMin, frame.UVMax);
			frames.push_back(std::move(frame));
		}
	} else {
		frames = anim->Frames;
	}
	if (frames.empty()) {
		m_TimelineDrag = TimelineDragState{};
		m_FrameCrop = FrameCropState{};
		ImGui::TextDisabled("没有可播放的帧。");
		ImGui::End();
		return;
	}
	if (m_SelectedFrame < 0) {
		m_SelectedFrame = 0;
	}
	if (m_SelectedFrame >= static_cast<int>(frames.size())) {
		m_SelectedFrame = static_cast<int>(frames.size()) - 1;
	}
	int selected = m_SelectedFrame;

	// ===== 顶部:节点名 + 当前模式 =====
	const auto* tag = registry.try_get<Vulcanite::TagComponent>(target);
	const std::string displayName = tag != nullptr ? tag->Tag : std::string("AnimationPlayer");
	ImGui::TextColored(ImVec4(0.86f, 0.90f, 0.96f, 1.0f), "%s", displayName.c_str());
	ImGui::SameLine();
	if (gridMode) {
		ImGui::TextDisabled("· 精灵表网格 (%d×%d, 起始帧 %d, %d 帧)",
			anim->Columns, anim->Rows, anim->StartFrame, anim->FrameCount);
	} else {
		ImGui::TextDisabled("· 自定义帧序列 (%d 帧)", static_cast<int>(frames.size()));
	}
	ImGui::Separator();

	bool changed = false;
	bool frameEdited = false;

	// ===== 播放速度 / 循环 / 播放控制 =====
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("播放速度");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(84.0f);
		if (ImGui::DragFloat("##animation_editor_fps", &anim->FramesPerSecond, 0.1f,
				Vulcanite::Animation::kMinFPS, Vulcanite::Animation::kMaxFPS, "%.1f FPS")) {
			Vulcanite::Animation::Normalize(*anim);
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("每秒播放的帧数(播放速度);修改实时生效并标脏");
		}
		ImGui::SameLine(0.0f, 8.0f);
		ImGui::TextDisabled("%.3f 秒/帧", 1.0f / std::max(0.001f, anim->FramesPerSecond));
		ImGui::SameLine(0.0f, 14.0f);
		if (ImGui::Checkbox("循环", &anim->Loop)) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("播放到最后一帧后是否回到第一帧继续播放");
		}
		ImGui::SameLine(0.0f, 14.0f);
		if (ImGui::Button(anim->Playing ? "暂停" : "播放", ImVec2(54.0f, 0.0f))) {
			Vulcanite::Animation::TogglePlay(*anim);
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("运行时预览控制,不写入场景文件、不标脏");
		}
		ImGui::SameLine(0.0f, 6.0f);
		if (ImGui::Button("重新播放", ImVec2(74.0f, 0.0f))) {
			Vulcanite::Animation::Restart(*anim);
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("回到第 1 帧重新播放");
		}
		ImGui::SameLine(0.0f, 10.0f);
		ImGui::AlignTextToFramePadding();
		ImGui::Text("帧 %d / %d",
			Vulcanite::Animation::CurrentFrameIndex(*anim) + 1,
			Vulcanite::Animation::DisplayFrameCount(*anim));
	}
	ImGui::Separator();

	// ===== 时间轴:每帧纹理(固定大小)按起止时间排在刻度轴上方 + 播放指针 =====
	DrawTimeline(*anim, frames, nodeTexturePath, nodeFilterMode, selected, frameEdited);
	ImGui::Separator();

	// ===== 帧操作:添加帧(在选中帧前插入 + 裁剪) / 删除帧 / 编辑裁剪区域 =====
	{
		const std::string selectedEffectivePath = frames[static_cast<std::size_t>(selected)].TexturePath.empty()
			? nodeTexturePath
			: frames[static_cast<std::size_t>(selected)].TexturePath;
		const float frameDuration = 1.0f / std::max(Vulcanite::Animation::kMinFPS, anim->FramesPerSecond);

		ImGui::BeginDisabled(nodeTexturePath.empty());
		if (ImGui::Button("添加帧", ImVec2(68.0f, 0.0f))) {
			m_TimelineDrag = TimelineDragState{};
			m_FrameCrop = FrameCropState{};
			m_FrameCrop.ActiveMode = FrameCropState::Mode::InsertBefore;
			m_FrameCrop.TargetFrame = selected;
			m_FrameCrop.TexturePath = nodeTexturePath;
			const AnimationFrame& currentForInsert = frames[static_cast<std::size_t>(selected)];
			if (currentForInsert.TexturePath.empty()) {
				// 当前帧也用节点纹理:以它的选区作为新帧的初始选区,方便在此基础上调整。
				m_FrameCrop.UVMin = currentForInsert.UVMin;
				m_FrameCrop.UVMax = currentForInsert.UVMax;
			}
			m_FrameCrop.OpenRequested = true;
			anim->Playing = false;
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
			ImGui::SetTooltip(nodeTexturePath.empty()
				? "节点没有 Texture 2D 纹理:请先在 Inspector → Texture 2D 中设置纹理"
				: "在当前选中帧前面插入一帧\n打开类似 Texture Region 的裁剪窗口,从节点的 Texture 2D 纹理上选择区域\n点「确定」后插入并选中新帧;「取消」不插入");
		}
		ImGui::SameLine(0.0f, 6.0f);

		ImGui::BeginDisabled(frames.size() <= 1);
		if (ImGui::Button("删除帧", ImVec2(68.0f, 0.0f))) {
			m_TimelineDrag = TimelineDragState{};
			m_FrameCrop = FrameCropState{};
			frames.erase(frames.begin() + selected);
			if (selected >= static_cast<int>(frames.size())) {
				selected = static_cast<int>(frames.size()) - 1;
			}
			anim->Playing = false;
			anim->PlaybackTime = (static_cast<float>(selected) + 0.5f) * frameDuration;
			frameEdited = true;
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
			ImGui::SetTooltip(frames.size() <= 1
				? "至少保留 1 帧,无法继续删除"
				: "删除当前选中的帧(至少保留 1 帧)\n删除后选中相邻帧并暂停到该帧;可 Ctrl+Z 撤销\n网格模式下删除帧会自动转为自定义帧序列");
		}
		ImGui::SameLine(0.0f, 6.0f);

		ImGui::BeginDisabled(selectedEffectivePath.empty());
		if (ImGui::Button("编辑裁剪区域", ImVec2(100.0f, 0.0f))) {
			m_TimelineDrag = TimelineDragState{};
			m_FrameCrop = FrameCropState{};
			m_FrameCrop.ActiveMode = FrameCropState::Mode::EditSelected;
			m_FrameCrop.TargetFrame = selected;
			m_FrameCrop.TexturePath = selectedEffectivePath;
			m_FrameCrop.UVMin = frames[static_cast<std::size_t>(selected)].UVMin;
			m_FrameCrop.UVMax = frames[static_cast<std::size_t>(selected)].UVMax;
			m_FrameCrop.OpenRequested = true;
			anim->Playing = false;
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
			ImGui::SetTooltip(selectedEffectivePath.empty()
				? "当前帧没有纹理:请先在纹理中选择节点 Texture 2D 或指定图片"
				: "打开类似 Texture Region 的裁剪窗口,拖动四角选择当前帧的显示区域\n使用节点纹理的帧即在节点 Texture 2D 纹理上裁剪;确定后生效(可 Ctrl+Z 撤销)");
		}
		ImGui::SameLine(0.0f, 10.0f);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("· 添加/编辑:类似 Texture Region 的纹理裁剪");
	}
	ImGui::Separator();

	// ===== 当前选中帧:预览 + 纹理/UV 设置(帧的选中与左右移动都在上方时间轴上完成) =====
	const float footerReserve = 46.0f;
	const float bodyHeight = std::max(240.0f, ImGui::GetContentRegionAvail().y - footerReserve);

	ImGui::BeginChild("##animation_frame_properties", ImVec2(0.0f, bodyHeight), ImGuiChildFlags_Borders);
	{
		AnimationFrame& current = frames[static_cast<std::size_t>(selected)];
		ImGui::Text("当前帧 #%d / %d", selected + 1, static_cast<int>(frames.size()));
		ImGui::SameLine();
		ImGui::TextDisabled("· 点击时间轴上的帧选中;拖动帧或按 ←/→ 左右移动");
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("在时间轴上点击帧块即可选中并暂停在该帧\n拖动帧块(或按键盘 ← / →)可左右移动帧\n移动时被移动帧的画面会浮起高亮,松开鼠标确认");
		}
		ImGui::Separator();

		const std::string effectivePath = current.TexturePath.empty() ? nodeTexturePath : current.TexturePath;
		const float previewPaneWidth = 300.0f;

		// ===== 左侧:当前帧大预览 + 图片拖放目标 =====
		ImGui::BeginChild("##animation_frame_preview_pane", ImVec2(previewPaneWidth, 0.0f), ImGuiChildFlags_None);
		{
			const float previewWidth = std::max(160.0f, ImGui::GetContentRegionAvail().x);
			const float previewHeight = 260.0f;
			const ImVec2 previewMin = ImGui::GetCursorScreenPos();
			const ImVec2 previewMax(previewMin.x + previewWidth, previewMin.y + previewHeight);
			ImGui::InvisibleButton("##animation_frame_drop", ImVec2(previewWidth, previewHeight), ImGuiButtonFlags_MouseButtonLeft);
			const bool previewHovered = ImGui::IsItemHovered();
			const bool previewClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kImageFilePayload)) {
					if (payload->Data != nullptr && payload->DataSize > 0) {
						const std::string droppedPath(static_cast<const char*>(payload->Data));
						if (!droppedPath.empty()) {
							const std::string newPath = MakeTexturePathRelativeToWorkingDir(droppedPath);
							if (newPath != current.TexturePath) {
								current.TexturePath = newPath;
								current.UVMin = { 0.0f, 0.0f };
								current.UVMax = { 1.0f, 1.0f };
								frameEdited = true;
							}
						}
					}
				}
				ImGui::EndDragDropTarget();
			}
			// 点击预览 = 打开与「编辑裁剪区域」相同的 Texture Region 式裁剪窗口。
			if (previewClicked && !effectivePath.empty()) {
				m_TimelineDrag = TimelineDragState{};
				m_FrameCrop = FrameCropState{};
				m_FrameCrop.ActiveMode = FrameCropState::Mode::EditSelected;
				m_FrameCrop.TargetFrame = selected;
				m_FrameCrop.TexturePath = effectivePath;
				m_FrameCrop.UVMin = current.UVMin;
				m_FrameCrop.UVMax = current.UVMax;
				m_FrameCrop.OpenRequested = true;
				anim->Playing = false;
			}

			ImDrawList* propDrawList = ImGui::GetWindowDrawList();
			propDrawList->AddRectFilled(previewMin, previewMax, IM_COL32(22, 23, 27, 255), 4.0f);
			propDrawList->PushClipRect(previewMin, previewMax, true);
			const float checkerSize = 10.0f;
			for (float y = previewMin.y; y < previewMax.y; y += checkerSize) {
				for (float x = previewMin.x; x < previewMax.x; x += checkerSize) {
					const int ix = static_cast<int>((x - previewMin.x) / checkerSize);
					const int iy = static_cast<int>((y - previewMin.y) / checkerSize);
					propDrawList->AddRectFilled(
						ImVec2(x, y),
						ImVec2(std::min(x + checkerSize, previewMax.x), std::min(y + checkerSize, previewMax.y)),
						((ix + iy) & 1) != 0 ? IM_COL32(74, 78, 88, 255) : IM_COL32(54, 57, 65, 255));
				}
			}
			const PreviewEntry* preview = GetPreview(effectivePath, nodeFilterMode);
			if (preview != nullptr && preview->ImGuiTextureId != 0 && preview->Texture != nullptr) {
				const float uvW = std::max(1e-5f, current.UVMax.x - current.UVMin.x);
				const float uvH = std::max(1e-5f, current.UVMax.y - current.UVMin.y);
				const float sourceAspect = (static_cast<float>(preview->Texture->GetWidth()) * uvW)
					/ std::max(1e-5f, static_cast<float>(preview->Texture->GetHeight()) * uvH);
				const float innerW = previewWidth - 16.0f;
				const float innerH = previewHeight - 16.0f;
				ImVec2 drawMin(previewMin.x + 8.0f, previewMin.y + 8.0f);
				ImVec2 drawMax(previewMax.x - 8.0f, previewMax.y - 8.0f);
				if (sourceAspect > innerW / innerH) {
					const float height = innerW / sourceAspect;
					drawMin.y = previewMin.y + (previewHeight - height) * 0.5f;
					drawMax.y = drawMin.y + height;
				} else {
					const float width = innerH * sourceAspect;
					drawMin.x = previewMin.x + (previewWidth - width) * 0.5f;
					drawMax.x = drawMin.x + width;
				}
				UiImageSampler::AddImage(propDrawList, preview->ImGuiTextureId,
					drawMin, drawMax,
					ImVec2(current.UVMin.x, current.UVMin.y),
					ImVec2(current.UVMax.x, current.UVMax.y),
					nodeFilterMode);
			} else {
				const char* message = effectivePath.empty() ? "未指定纹理(无图像)" : "纹理加载失败";
				const ImVec2 textSize = ImGui::CalcTextSize(message);
				propDrawList->AddText(
					ImVec2(previewMin.x + (previewWidth - textSize.x) * 0.5f, previewMin.y + (previewHeight - textSize.y) * 0.5f),
					IM_COL32(160, 165, 175, 255), message);
			}
			propDrawList->PopClipRect();
			propDrawList->AddRect(previewMin, previewMax,
				previewHovered ? IM_COL32(107, 158, 242, 255) : IM_COL32(62, 66, 76, 255), 4.0f, 0, 1.0f);
			ImGui::TextDisabled("当前帧预览(点击裁剪;可拖入图片替换纹理)");
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("点击预览:打开类似 Texture Region 的裁剪窗口,编辑当前帧的显示区域\n"
					"也可以把 FileManager 中的图片拖到这里替换当前帧纹理");
			}
		}
		ImGui::EndChild();

		ImGui::SameLine();
		// ===== 右侧:该帧使用的纹理 + UV 裁剪区域 =====
		ImGui::BeginChild("##animation_frame_settings_pane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("纹理");
			ImGui::SameLine();
			if (ImGui::SmallButton("刷新列表")) {
				RefreshTextureChoices();
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("重新扫描工作目录中的图片文件");
			}
			std::vector<std::string> choices = m_TextureChoices;
			if (!current.TexturePath.empty()
				&& std::find(choices.begin(), choices.end(), current.TexturePath) == choices.end()) {
				choices.insert(choices.begin(), current.TexturePath);
			}
			const std::string currentTextureLabel = current.TexturePath.empty()
				? std::string("使用节点纹理 (Texture 2D)")
				: current.TexturePath;
			ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x));
			if (ImGui::BeginCombo("##animation_frame_texture", currentTextureLabel.c_str())) {
				if (ImGui::Selectable("使用节点纹理 (Texture 2D)", current.TexturePath.empty())) {
					if (!current.TexturePath.empty()) {
						current.TexturePath.clear();
						current.UVMin = { 0.0f, 0.0f };
						current.UVMax = { 1.0f, 1.0f };
						frameEdited = true;
					}
				}
				for (const std::string& choice : choices) {
					ImGui::PushID(choice.c_str());
					const bool isCurrent = (current.TexturePath == choice);
					const std::string label = choice == nodeTexturePath
						? choice + "  (节点纹理)"
						: choice;
					if (ImGui::Selectable(label.c_str(), isCurrent)) {
						if (current.TexturePath != choice) {
							current.TexturePath = choice;
							current.UVMin = { 0.0f, 0.0f };
							current.UVMax = { 1.0f, 1.0f };
							frameEdited = true;
						}
					}
					if (isCurrent) {
						ImGui::SetItemDefaultFocus();
					}
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("当前选中帧使用的纹理:节点自身的 Texture 2D 或任意图片\n也可以把 FileManager 中的图片拖到左侧预览区");
			}

			// ===== 该帧的 UV 裁剪区域 =====
			ImGui::Spacing();
			ImGui::TextUnformatted("裁剪区域 (UV)");
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("该帧在纹理上截取的区域;整张图片 = (0,0)-(1,1)\n例如精灵表的某个格子:UV = 格子在图片中的归一化区域");
			}
			const ImVec4 uColor(0.92f, 0.36f, 0.36f, 1.0f);
			const ImVec4 vColor(0.47f, 0.80f, 0.43f, 1.0f);
			const float uvFieldWidth = 74.0f;
			const auto drawUVRow = [&](const char* label, const char* id, float& u, float& v,
				float minU, float maxU, float minV, float maxV) {
				ImGui::PushID(id);
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(label);
				ImGui::SameLine(0.0f, 8.0f);
				ImGui::TextColored(uColor, "U");
				ImGui::SameLine();
				ImGui::SetNextItemWidth(uvFieldWidth);
				if (ImGui::DragFloat("##u", &u, 0.005f, minU, maxU, "%.4f")) {
					frameEdited = true;
				}
				ImGui::SameLine(0.0f, 8.0f);
				ImGui::TextColored(vColor, "V");
				ImGui::SameLine();
				ImGui::SetNextItemWidth(uvFieldWidth);
				if (ImGui::DragFloat("##v", &v, 0.005f, minV, maxV, "%.4f")) {
					frameEdited = true;
				}
				ImGui::PopID();
			};
			drawUVRow("UV Min", "uv_min", current.UVMin.x, current.UVMin.y,
				0.0f, current.UVMax.x, 0.0f, current.UVMax.y);
			drawUVRow("UV Max", "uv_max", current.UVMax.x, current.UVMax.y,
				current.UVMin.x, 1.0f, current.UVMin.y, 1.0f);
			if (ImGui::SmallButton("整张纹理 (UV 0..1)")) {
				if (current.UVMin != glm::vec2(0.0f, 0.0f) || current.UVMax != glm::vec2(1.0f, 1.0f)) {
					current.UVMin = { 0.0f, 0.0f };
					current.UVMax = { 1.0f, 1.0f };
					frameEdited = true;
				}
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("把当前帧的裁剪区域重置为整张纹理");
			}
			ImGui::TextDisabled("纹理: %s", effectivePath.empty() ? "(无)" : effectivePath.c_str());

			ImGui::Spacing();
			ImGui::Separator();
			ImGui::TextDisabled("操作提示");
			ImGui::BulletText("添加帧:插入到选中帧前面,从节点 Texture 2D 裁剪");
			ImGui::BulletText("删除帧:删除选中帧(至少保留 1 帧)");
			ImGui::BulletText("编辑裁剪:四角拖动选区(类似 Texture Region)");
			ImGui::BulletText("拖帧块或 ←/→:左右移动;拖刻度:定位播放");
			if (gridMode) {
				ImGui::BulletText("网格模式:改动帧会转自定义序列(可撤销)");
			}
		}
		ImGui::EndChild();
	}
	ImGui::EndChild();

	ImGui::Spacing();
	if (gridMode) {
		ImGui::TextDisabled("网格模式:添加/删除/移动帧会自动转为自定义帧序列(可撤销);FPS/循环直接生效。");
	} else {
		ImGui::TextDisabled("时间轴:点击选帧;拖帧或 ←/→ 移动;添加/删除/裁剪用上方按钮;修改可 Ctrl+Z 撤销。");
	}

	// ===== 帧裁剪弹窗(添加帧 / 编辑裁剪区域共用;只有点「确定」才写回帧列表) =====
	DrawFrameCropPopup(*anim, frames, nodeFilterMode, selected, frameEdited);

	if (frameEdited) {
		// 帧顺序/纹理/UV 有改动:写入组件。若原来是网格模式,这里会物化为自定义帧序列。
		anim->Frames = frames;
		changed = true;
	}
	m_SelectedFrame = selected;
	if (changed) {
		scene->MarkDirty();
	}

	ImGui::End();
}
