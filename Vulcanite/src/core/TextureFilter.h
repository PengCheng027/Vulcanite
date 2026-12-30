#pragma once

#include <cstdint>
#include <string>

namespace Vulcanite {
	// 纹理过滤模式(每个纹理独立选择):
	//  - Linear : 线性过滤,适合照片/平滑插画,放大时边缘平滑但会混合像素;
	//  - Nearest: 最近邻过滤,适合像素风图片,放大时保留清晰像素块。
	enum class TextureFilterMode : std::uint8_t {
		Linear = 0,
		Nearest = 1,
	};

	inline const char* TextureFilterModeToString(TextureFilterMode mode) {
		return mode == TextureFilterMode::Nearest ? "nearest" : "linear";
	}

	// 解析场景 JSON 中的过滤模式字符串;只接受 "linear" / "nearest"。
	inline bool TextureFilterModeFromString(const std::string& text, TextureFilterMode& outMode) {
		if (text == "linear") {
			outMode = TextureFilterMode::Linear;
			return true;
		}
		if (text == "nearest") {
			outMode = TextureFilterMode::Nearest;
			return true;
		}
		return false;
	}
}
