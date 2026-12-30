#pragma once
#include <string>

#include "Core/Base.h"
#include "Core/TextureFilter.h"

namespace Vulcanite {
	enum class ImageFormat {
		None = 0,
		R8,
		RGB8,
		RGBA8,
		RGBA32F
	};

	struct TextureSpecification {
		uint32_t Width = 1;
		uint32_t Height = 1;
		ImageFormat Format = ImageFormat::RGBA8;
		bool GenerateMips = true;
		TextureFilterMode FilterMode = TextureFilterMode::Linear;
	};

	class Texture {
	public:
		virtual ~Texture() = default;

		virtual const TextureSpecification& GetSpecification() const = 0;

		virtual uint32_t GetWidth() const = 0;
		virtual uint32_t GetHeight() const = 0;
		virtual uint32_t GetRendererID() const = 0;
		
		virtual const std::string& GetPath() const = 0;

		virtual void SetData(void* data, uint32_t size) = 0;

		virtual void Bind(uint32_t slot = 0) const = 0;
		
		virtual bool IsLoaded() const = 0;

		virtual bool operator==(const Texture& other) const = 0;
	};

	class Texture2D :public Texture {
	public:
		// filterMode 默认 Linear,保持旧调用与旧资源的采样行为不变;
		// 像素风纹理可传入 Nearest 得到清晰的最近邻采样。
		static Ref<Texture2D> Create(const std::string& path, TextureFilterMode filterMode = TextureFilterMode::Linear);
	};
}
