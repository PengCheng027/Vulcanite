#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include <glm/glm.hpp>

#include "Scene/Components.h"

// AnimationPlayer 的纯逻辑辅助:校验参数、推进播放时间、计算当前帧 UV / 纹理。
// 组件本身只存数据;渲染/Inspector/编辑窗口/序列化都复用这里的同一套计算,避免规则不一致。
//
// 两种播放模式:
//  1. 旧版精灵表网格:Frames 为空,UV/帧数由 Columns/Rows/StartFrame/FrameCount 决定;
//  2. 自定义帧序列:Frames 非空,每帧独立保存纹理路径与 UV 区域,帧数 = Frames.size()。
namespace Vulcanite::Animation {
	inline constexpr int kMaxColumns = 64;
	inline constexpr int kMaxRows = 64;
	inline constexpr float kMinFPS = 0.1f;
	inline constexpr float kMaxFPS = 120.0f;

	inline float ClampUV(float value) {
		if (!std::isfinite(value)) {
			return 0.0f;
		}
		return std::clamp(value, 0.0f, 1.0f);
	}

	// 归一化一帧的 UV 区域:限制在 [0,1],并保证 UVMin <= UVMax。
	inline void NormalizeUVRegion(glm::vec2& uvMin, glm::vec2& uvMax) {
		uvMin.x = ClampUV(uvMin.x);
		uvMin.y = ClampUV(uvMin.y);
		uvMax.x = ClampUV(uvMax.x);
		uvMax.y = ClampUV(uvMax.y);
		if (uvMin.x > uvMax.x) {
			std::swap(uvMin.x, uvMax.x);
		}
		if (uvMin.y > uvMax.y) {
			std::swap(uvMin.y, uvMax.y);
		}
	}

	// 把配置限制在合法范围:
	//  - Columns/Rows >= 1;
	//  - StartFrame 在整张精灵表内;
	//  - FrameCount 不超过 StartFrame 之后的剩余帧数;
	//  - FPS 在 [0.1, 120];
	//  - PlaybackTime 非负有限;
	//  - 自定义帧序列里每帧的 UV 区域合法。
	inline void Normalize(AnimationPlayerComponent& anim) {
		anim.Columns = std::clamp(anim.Columns, 1, kMaxColumns);
		anim.Rows = std::clamp(anim.Rows, 1, kMaxRows);
		const int total = anim.Columns * anim.Rows;
		anim.StartFrame = std::clamp(anim.StartFrame, 0, total - 1);
		anim.FrameCount = std::clamp(anim.FrameCount, 1, total - anim.StartFrame);
		anim.FramesPerSecond = std::clamp(anim.FramesPerSecond, kMinFPS, kMaxFPS);
		if (!std::isfinite(anim.PlaybackTime) || anim.PlaybackTime < 0.0f) {
			anim.PlaybackTime = 0.0f;
		}
		for (AnimationFrame& frame : anim.Frames) {
			NormalizeUVRegion(frame.UVMin, frame.UVMax);
		}
	}

	inline int TotalFrames(const AnimationPlayerComponent& anim) {
		return std::clamp(anim.Columns, 1, kMaxColumns) * std::clamp(anim.Rows, 1, kMaxRows);
	}

	// 是否处于自定义帧序列模式(Frames 非空时优先于精灵表网格)。
	inline bool UsesCustomFrames(const AnimationPlayerComponent& anim) {
		return !anim.Frames.empty();
	}

	// 实际参与播放的帧数:自定义帧序列取列表长度;网格模式取合法化后的 FrameCount。
	inline int PlaybackFrameCount(const AnimationPlayerComponent& anim) {
		if (UsesCustomFrames(anim)) {
			return static_cast<int>(anim.Frames.size());
		}
		const int total = TotalFrames(anim);
		const int start = std::clamp(anim.StartFrame, 0, total - 1);
		return std::clamp(anim.FrameCount, 1, total - start);
	}

	// 界面显示的总帧数:自定义帧序列为帧数;网格模式为整表总帧数(与原有「帧 X / 总帧数」显示一致)。
	inline int DisplayFrameCount(const AnimationPlayerComponent& anim) {
		return UsesCustomFrames(anim) ? static_cast<int>(anim.Frames.size()) : TotalFrames(anim);
	}

	// 当前播放偏移(0 .. 实际播放帧数-1)。Loop 时循环;不循环时停在最后一帧。
	inline int CurrentOffset(const AnimationPlayerComponent& anim) {
		const int frameCount = PlaybackFrameCount(anim);
		const float fps = std::clamp(anim.FramesPerSecond, kMinFPS, kMaxFPS);
		float playbackTime = anim.PlaybackTime;
		if (!std::isfinite(playbackTime) || playbackTime < 0.0f) {
			playbackTime = 0.0f;
		}
		const float frameDuration = 1.0f / fps;
		int offset = static_cast<int>(std::floor(playbackTime / frameDuration));
		if (anim.Loop) {
			offset %= frameCount;
			if (offset < 0) {
				offset += frameCount;
			}
		} else {
			offset = std::clamp(offset, 0, frameCount - 1);
		}
		return offset;
	}

	// 当前帧索引:
	//  - 自定义帧序列:0 .. Frames.size()-1(直接作为 Frames 下标);
	//  - 网格模式:StartFrame + 播放偏移(整表绝对帧号)。
	inline int CurrentFrameIndex(const AnimationPlayerComponent& anim) {
		if (UsesCustomFrames(anim)) {
			return CurrentOffset(anim);
		}
		const int total = TotalFrames(anim);
		const int start = std::clamp(anim.StartFrame, 0, total - 1);
		return start + CurrentOffset(anim);
	}

	// 当前自定义帧(网格模式返回 nullptr)。
	inline const AnimationFrame* CurrentFrame(const AnimationPlayerComponent& anim) {
		if (anim.Frames.empty()) {
			return nullptr;
		}
		const int offset = CurrentOffset(anim);
		const int index = std::clamp(offset, 0, static_cast<int>(anim.Frames.size()) - 1);
		return &anim.Frames[static_cast<std::size_t>(index)];
	}

	// 帧索引 → 归一化 UV 区域(网格模式,帧按行优先排列)。
	inline void GetFrameUV(const AnimationPlayerComponent& anim, int frame, glm::vec2& uvMin, glm::vec2& uvMax) {
		AnimationPlayerComponent copy = anim;
		Normalize(copy);
		frame = std::clamp(frame, 0, copy.Columns * copy.Rows - 1);
		const int column = frame % copy.Columns;
		const int row = frame / copy.Columns;
		uvMin = {
			static_cast<float>(column) / static_cast<float>(copy.Columns),
			static_cast<float>(row) / static_cast<float>(copy.Rows),
		};
		uvMax = {
			static_cast<float>(column + 1) / static_cast<float>(copy.Columns),
			static_cast<float>(row + 1) / static_cast<float>(copy.Rows),
		};
	}

	// 当前帧的 UV 区域(渲染 / 编辑窗口共用):
	// 自定义帧序列直接使用当前帧保存的 UV;网格模式按网格计算。
	inline void GetCurrentUV(const AnimationPlayerComponent& anim, glm::vec2& uvMin, glm::vec2& uvMax) {
		if (const AnimationFrame* frame = CurrentFrame(anim)) {
			uvMin = frame->UVMin;
			uvMax = frame->UVMax;
			NormalizeUVRegion(uvMin, uvMax);
			return;
		}
		AnimationPlayerComponent copy = anim;
		Normalize(copy);
		GetFrameUV(copy, CurrentFrameIndex(copy), uvMin, uvMax);
	}

	// 推进播放:Loop 时循环回绕;不循环时到最后一帧自动暂停。
	inline void Update(AnimationPlayerComponent& anim, float deltaSeconds) {
		Normalize(anim);
		const int frameCount = PlaybackFrameCount(anim);
		if (!anim.Playing || frameCount <= 1 || deltaSeconds <= 0.0f) {
			return;
		}

		const float duration = static_cast<float>(frameCount) / anim.FramesPerSecond;
		anim.PlaybackTime += deltaSeconds;
		if (anim.Loop) {
			if (anim.PlaybackTime >= duration) {
				anim.PlaybackTime = std::fmod(anim.PlaybackTime, duration);
			}
		} else if (anim.PlaybackTime >= duration) {
			anim.PlaybackTime = duration;   // CurrentOffset 会钳制到最后一帧
			anim.Playing = false;
		}
	}

	inline void Restart(AnimationPlayerComponent& anim) {
		Normalize(anim);
		anim.PlaybackTime = 0.0f;
		anim.Playing = true;
	}

	inline void TogglePlay(AnimationPlayerComponent& anim) {
		Normalize(anim);
		if (anim.Playing) {
			anim.Playing = false;
			return;
		}
		// 不循环且已停在末尾时,再次播放从头开始。
		if (!anim.Loop) {
			const int frameCount = PlaybackFrameCount(anim);
			const float duration = static_cast<float>(frameCount) / anim.FramesPerSecond;
			if (anim.PlaybackTime >= duration) {
				anim.PlaybackTime = 0.0f;
			}
		}
		anim.Playing = true;
	}
}
