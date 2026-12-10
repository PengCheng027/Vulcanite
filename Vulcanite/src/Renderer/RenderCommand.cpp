#include "Renderer/RenderCommand.h"

namespace Vulcanite {
	Scope<RendererAPI> RenderCommand::s_RendererAPI = RendererAPI::Create();

	void RenderCommand::Init() {
		s_RendererAPI->Init();
	}

	void RenderCommand::Begin(const glm::mat4& viewProj) {
		s_RendererAPI->Begin(viewProj);
	}

	void RenderCommand::DrawIndex(const Mesh& mesh, const Ref<Pipeline>& pipeline, const Ref<Material>& material) {
		s_RendererAPI->DrawIndex(mesh, pipeline, material);
	}

	void RenderCommand::DrawRaw(const void* vertexData, uint32_t vertexBytes, const uint32_t* indices, uint32_t indexCount,
		const Ref<Pipeline>& pipline, const Ref<Material>& material) {
		s_RendererAPI->DrawRaw(vertexData, vertexBytes, indices, indexCount, pipline, material);
	}
}
