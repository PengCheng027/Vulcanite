#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <glm/glm.hpp>
#include <imgui.h>

// Texture Region 窗口与帧裁剪弹窗共用的像素坐标/尺寸输入控件:
//  - 左上角 X / Y:裁剪区域左上角相对纹理左上角的像素坐标;
//  - 宽(X) / 高(Y):黄色裁剪框在 X / Y 方向上的长度(像素);
//  - 拖动四角时从当前草稿 UV 推导数值并实时回显;在输入框填写后按整数像素写回 UV;
//  - 修改 X / Y 时移动选框并保持宽 / 高;若靠到纹理右 / 下缘,宽 / 高自动收缩以留在纹理内;
//    修改宽 / 高时固定左上角、移动右 / 下边界;始终限制在纹理范围内(至少 1 像素);
//    因此四个数值可以按任意顺序填写,例如整张纹理时先填 X=64 会移动左侧并把宽收缩到 192;
//  - 输入框在失焦/回车时生效(ImGui InputInt 的标准行为),不直接写场景组件/帧列表。
namespace CropPixelFields {
	struct PixelRect {
		int X = 0;
		int Y = 0;
		int Width = 1;
		int Height = 1;
	};

	inline int TextureExtent(uint32_t size) {
		return std::max(1, static_cast<int>(size));
	}

	// 当前草稿 UV -> 整数像素矩形;与底部像素读数的四舍五入一致,至少 1x1 且不越界。
	inline PixelRect FromUV(const glm::vec2& uvMin, const glm::vec2& uvMax, uint32_t texW, uint32_t texH) {
		const int w = TextureExtent(texW);
		const int h = TextureExtent(texH);
		const auto toX = [w](float u) {
			return std::clamp(static_cast<int>(std::lround(u * static_cast<float>(w))), 0, w);
		};
		const auto toY = [h](float v) {
			return std::clamp(static_cast<int>(std::lround(v * static_cast<float>(h))), 0, h);
		};
		int x0 = toX(uvMin.x);
		int x1 = toX(uvMax.x);
		int y0 = toY(uvMin.y);
		int y1 = toY(uvMax.y);
		if (x1 <= x0) {
			x1 = std::min(w, x0 + 1);
			x0 = std::max(0, x1 - 1);
		}
		if (y1 <= y0) {
			y1 = std::min(h, y0 + 1);
			y0 = std::max(0, y1 - 1);
		}
		return PixelRect{ x0, y0, x1 - x0, y1 - y0 };
	}

	inline void ToUV(const PixelRect& rect, uint32_t texW, uint32_t texH, glm::vec2& uvMin, glm::vec2& uvMax) {
		const float w = static_cast<float>(TextureExtent(texW));
		const float h = static_cast<float>(TextureExtent(texH));
		uvMin = glm::vec2(static_cast<float>(rect.X) / w, static_cast<float>(rect.Y) / h);
		uvMax = glm::vec2(static_cast<float>(rect.X + rect.Width) / w, static_cast<float>(rect.Y + rect.Height) / h);
	}

	// 绘制 4 个整数像素输入框。返回 true 表示本次调用了 UV 写回(调用方据此同步 UI/草稿状态)。
	// idScope 用于区分不同窗口/弹窗中的同名控件。
	inline bool Draw(const char* idScope, uint32_t texW, uint32_t texH, glm::vec2& uvMin, glm::vec2& uvMax) {
		const int w = TextureExtent(texW);
		const int h = TextureExtent(texH);
		PixelRect rect = FromUV(uvMin, uvMax, texW, texH);
		bool changed = false;

		constexpr float kFieldWidth = 58.0f;   // 足够显示 0..纹理尺寸(及临时输入的负数)
		constexpr float kLabelGap = 4.0f;
		constexpr float kFieldGap = 4.0f;
		constexpr float kPairGap = 6.0f;
		constexpr float kGroupGap = 16.0f;
		const auto textW = [](const char* text) { return ImGui::CalcTextSize(text).x; };
		const float pxLabelW = textW("px");
		const float xLabelW = textW("X");
		const float yLabelW = textW("Y");
		const float widthLabelW = textW("宽(X)");
		const float heightLabelW = textW("高(Y)");
		const float group1W = textW("左上角") + kPairGap + xLabelW + kLabelGap + kFieldWidth
			+ kFieldGap + yLabelW + kLabelGap + kFieldWidth + kPairGap + pxLabelW;
		const float group2W = textW("裁剪框") + kPairGap + widthLabelW + kLabelGap + kFieldWidth
			+ kFieldGap + heightLabelW + kLabelGap + kFieldWidth + kPairGap + pxLabelW;
		const bool sameRow = (group1W + kGroupGap + group2W) <= ImGui::GetContentRegionAvail().x;

		const auto writeDraft = [&]() {
			ToUV(rect, texW, texH, uvMin, uvMax);
			changed = true;
		};
		const auto drawLabel = [](const char* text, float gap) {
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(text);
			ImGui::SameLine(0.0f, gap);
		};
		const auto drawIntField = [&](const char* id, int* value, const char* tooltip) -> bool {
			ImGui::SetNextItemWidth(kFieldWidth);
			const bool edited = ImGui::InputInt(id, value, 0, 0);
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s", tooltip);
			}
			return edited;
		};

		ImGui::PushID(idScope);

		// ===== 左上角 X / Y:移动选框并保持宽高;碰到纹理右/下缘时收缩宽高 =====
		drawLabel("左上角", kPairGap);
		drawLabel("X", kLabelGap);
		if (drawIntField("##pixel_x", &rect.X,
				"左上角 X:裁剪区域左边界的像素坐标(从纹理左边算起)\n修改 X 会移动选框并保持宽(X);若超出纹理右缘,宽(X)自动收缩使右边界停在纹理边缘")) {
			rect.X = std::clamp(rect.X, 0, w - 1);
			rect.Width = std::min(rect.Width, w - rect.X);
			writeDraft();
		}
		ImGui::SameLine(0.0f, kFieldGap);
		drawLabel("Y", kLabelGap);
		if (drawIntField("##pixel_y", &rect.Y,
				"左上角 Y:裁剪区域上边界的像素坐标(从纹理上边算起)\n修改 Y 会移动选框并保持高(Y);若超出纹理下缘,高(Y)自动收缩使下边界停在纹理边缘")) {
			rect.Y = std::clamp(rect.Y, 0, h - 1);
			rect.Height = std::min(rect.Height, h - rect.Y);
			writeDraft();
		}
		ImGui::SameLine(0.0f, kPairGap);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("px");

		if (sameRow) {
			ImGui::SameLine(0.0f, kGroupGap);
		}

		// ===== 裁剪框宽(X) / 高(Y):固定左上角,移动右/下边界 =====
		drawLabel("裁剪框", kPairGap);
		drawLabel("宽(X)", kLabelGap);
		if (drawIntField("##pixel_w", &rect.Width,
				"宽(X):黄色裁剪框在 X 方向上的长度(像素)\n范围 1 ~ (纹理宽 - 左上角 X)\n修改宽度时左上角保持不动")) {
			rect.Width = std::clamp(rect.Width, 1, w - rect.X);
			writeDraft();
		}
		ImGui::SameLine(0.0f, kFieldGap);
		drawLabel("高(Y)", kLabelGap);
		if (drawIntField("##pixel_h", &rect.Height,
				"高(Y):黄色裁剪框在 Y 方向上的长度(像素)\n范围 1 ~ (纹理高 - 左上角 Y)\n修改高度时左上角保持不动")) {
			rect.Height = std::clamp(rect.Height, 1, h - rect.Y);
			writeDraft();
		}
		ImGui::SameLine(0.0f, kPairGap);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("px");

		ImGui::PopID();
		return changed;
	}
}
