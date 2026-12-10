#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Core/Base.h"
#include "Renderer/Texture.h"
#include "Renderer/Pipeline.h"

namespace Vulcanite {
	class Material {
	public:
		~Material() = default;

		virtual void SetColor(const glm::vec4& color) = 0;
		virtual const glm::vec4& GetColor() const = 0;
		virtual const std::string& GetName() const = 0;

		virtual void SetTexture(uint32_t slot, const Ref<Texture2D>& texture) = 0;
		virtual Ref<Texture2D> GetTexture(uint32_t slot) const = 0;
		virtual bool HasTexture(uint32_t slot) const = 0;

		static constexpr uint32_t MaxTextureSlots = MaxMaterialTextures;

		static Ref<Material> Create(const std::string& name);
	};
}