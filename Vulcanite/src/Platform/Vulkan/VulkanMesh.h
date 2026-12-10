#pragma once
#include <vector>

#include "Renderer/Mesh.h"

namespace Vulcanite {
	// Vulkan 后端的具体网格。
	// 说明:网格只保存 CPU 侧的顶点/索引数据(批处理的"存储"),本身不持有任何
	// Vulkan 对象 —— 数据每帧由 VulkanContext 追加进动态缓冲,所以这里无需 RAII 化。
	class VulkanMesh :public Mesh {
	public:
		VulkanMesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);
		~VulkanMesh() override;

		const std::vector<Vertex>& GetVertices() const override;
		const std::vector<uint32_t>& GetIndices() const override;
		uint32_t GetVertexCount() const override;
		uint32_t GetIndexCount() const override;

		void SetVertexCount(uint32_t vertexCount) override;
		void SetIndexCount(uint32_t indexCount) override;

		void SetIndexDatas(uint32_t* ipIndexes, uint32_t indexCount) override;
		void SetVertexDatas(Vertex* ipVertexes, uint32_t vertexCount) override;

		// ===== 批处理写入(直接写进 m_Vertices / m_Indices)=====
		uint32_t GetVertexCapacity() const override;
		uint32_t GetIndexCapacity() const override;
		uint32_t AppendVertex(const Vertex& vertex) override;
		bool AppendIndices(const uint32_t* indices, uint32_t indexCount) override;
		void ResetGeometry() override;

	private:

		std::vector<Vertex> m_Vertices;
		std::vector<uint32_t> m_Indices;

		uint32_t m_VertexCount = 0;
		uint32_t m_IndexCount = 0;
	};
}
