#pragma once

#include <vector>
#include <optional>
#include <cstdint>
#include <memory>

#include <glm/glm.hpp>
// 必须在包含 glfw3.h 之前定义,glfw3.h 才会声明 Vulkan 相关函数(glfwCreateWindowSurface 等)
#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "Platform/Vulkan/VulkanCommon.h"

#include "Core/Base.h"

#include "Renderer/DrawCommand.h"
#include "Renderer/GraphicsContext.h"
#include "Renderer/Picking.h"

namespace Vulcanite {
	class VulkanPipeline;   // 具体实现,定义在 Platform/Vulkan/VulkanPipeline.h

	struct UniformBufferObject {
		alignas(16) glm::mat4 viewProj;
	};

	class VulkanContext : public GraphicsContext {
	public:
		VulkanContext(GLFWwindow* windowHandle = nullptr);
		virtual ~VulkanContext();

		void Init(int width = 0, int height = 0) override;
		void OnFrame() override;

		void* GetWindowHandle() const override;

		// ===== 动态批缓冲:追加写入 =====
		// 一次绘制一份几何,同一帧的多条绘制依次追加到同一份缓冲。
		// 顶点用**字节偏移**定位(不假设 stride),因此不同顶点布局可以共存;
		// outVertexByteOffset / outFirstIndex 供 vkCmdBindVertexBuffers 与 vkCmdDrawIndexed 使用。
		// 返回 false 表示容量不足(本次未写入)。
		bool AppendDynamicGeometry(const void* vertexData, vk::DeviceSize vertexBytes,
			const void* indexData, vk::DeviceSize indexBytes,
			uint32_t& outVertexByteOffset, uint32_t& outFirstIndex);

		void SetUniBufferObject(const UniformBufferObject& uniBufferObject);

		// ===== 绘制命令列表:上层填充,RecordCommandBuffer 逐条执行 =====
		void PushDrawCommand(const DrawCommand& command);
		void ClearDrawCommands();
		const std::vector<DrawCommand>& GetDrawCommands() const;

		// ===== 借用句柄:返回裸句柄,所有权仍在上下文 =====
		vk::Buffer GetDynamicVertexBuffer() const;
		vk::Buffer GetDynamicIndexBuffer() const;

		//vk::Device GetDevice() const;
		vk::CommandBuffer GetCurrentCommandBuffer() const;

		// ===== 拥有者引用:仅供 VulkanPipeline 用 RAII 创建构造创建自己的对象 =====
		// 注意返回的是引用:调用方不得保存,也不得据此销毁设备。
		const vk::raii::Device& GetDeviceRaii() const { return m_Device; }
		const vk::raii::PhysicalDevice& GetPhysicalDeviceRaii() const { return m_PhysicalDevice; }
		const vk::raii::CommandPool& GetCommandPoolRaii() const { return m_CommandPool; }
		vk::raii::Queue& GetGraphicsQueue() { return m_GraphicsQueue; }
		const vk::raii::RenderPass& GetRenderPass() const { return m_RenderPass; }
		static VulkanContext* Get();

		// 描述符布局:唯一真相,管线只引用不创建
		const vk::raii::DescriptorSetLayout& GetFrameDescriptorSetLayout() const { return m_FrameDescriptorSetLayout; }
		const vk::raii::DescriptorSetLayout& GetMaterialDescriptorSetLayout() const { return m_MaterialDescriptorSetLayout; }

		// 材质 set 分配(从共享池里取)
		vk::raii::DescriptorSet CreateMaterialDescriptorSet();

		// ===== 离屏渲染(ViewPort 场景纹理)=====
		// 实现 GraphicsContext 的平台无关接口;Vulkan 细节(VkImage / RenderPass /
		// ImGui 描述符集)全部封装在本类内部,上层(EditorLayer)不接触 Vulkan 类型。
		void WaitIdle() override {
			if (*m_Device) {
				m_Device.waitIdle();
			}
		}

		void SetOffscreenEnabled(bool enabled) override { m_OffscreenEnabled = enabled; }
		bool IsOffscreenEnabled() const { return m_OffscreenEnabled; }

		// UI 层每帧调用:告诉上下文 ViewPort 需要多少像素(0 会被忽略)。
		// 尺寸变化时在这里立即重建离屏目标(含重新注册 ImGui 纹理)。
		void SetViewportSize(uint32_t width, uint32_t height) override;

		// 离屏目标当前尺寸(场景的投影宽高比应基于它)
		void GetViewportExtent(uint32_t& outWidth, uint32_t& outHeight) const override {
			outWidth = m_ViewportExtent.width;
			outHeight = m_ViewportExtent.height;
		}

		// 给 ImGui::Image 用的纹理句柄(对上层是不透明的 64 位 id;
		// Vulkan 后端内部是 ImGui 分配的 sampled-image 描述符集)
		uint64_t GetViewportTextureId() const override {
			return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(m_ViewportTextureId));
		}

		// 把已经由 Texture2D::Create(path) 创建好的纹理注册成 ImGui 纹理:
		// 仅取它的 ImageView 调 ImGui_ImplVulkan_AddTexture,不重复加载或上传图像。
		// 返回不透明 64 位 id(ImTextureID);texture 本身由调用方持有。
		uint64_t RegisterImGuiTexture(const Ref<Texture2D>& texture) override;

		// ===== GPU 拾取:一次性 ID pass + 单像素读回 =====
		// 把 batch 的几何用当前 viewProj 画进 R32_UINT 目标(按 batch 顺序,后者覆盖前者),
		// 再把 (px,py) 像素的 uint 读回。0 = 没命中,1..N = batch.Targets[id-1]。
		// 阻塞式(提交后等队列空闲),只在鼠标点击时调用;不改变场景最终画面。
		uint32_t PickPixel(uint32_t px, uint32_t py, const PickBatch& batch) override;

	private:
		struct QueueFamilyIndices {
			std::optional<uint32_t> graphicsFamily;
			std::optional<uint32_t> presentFamily;
			bool IsComplete() {
				return graphicsFamily.has_value() && presentFamily.has_value();
			}
		};

		struct SwapChainSupportDetails {
			vk::SurfaceCapabilitiesKHR capabilities;
			std::vector<vk::SurfaceFormatKHR> formats;
			std::vector<vk::PresentModeKHR> presentModes;
		};

		void CreateInstance();
		bool CheckValidationLayerSupport() const;
		std::vector<const char*> GetRequiredExtensions() const;
		void SetupDebugMessenger();
		void PopulateDebugMessengerCreateInfo(vk::DebugUtilsMessengerCreateInfoEXT& createInfo);
		void CreateSurface();

		void PickPhysicalDevice();
		void CreateLogicalDevice();
		bool IsDeviceSuitable(const vk::raii::PhysicalDevice& device);
		bool CheckDeviceExtensionSupport(const vk::raii::PhysicalDevice& device);

		QueueFamilyIndices FindQueueFamilies(const vk::raii::PhysicalDevice& device);

		void CreateSwapChain();
		vk::SurfaceFormatKHR ChooseSwapSurfaceFormat(const std::vector<vk::SurfaceFormatKHR>& availableFormats);
		SwapChainSupportDetails QuerySwapChainSupport(const vk::raii::PhysicalDevice& physicalDevice);
		vk::PresentModeKHR ChooseSwapPresentMode(const std::vector<vk::PresentModeKHR>& availablePresentModes);
		vk::Extent2D ChooseSwapExtent(const vk::SurfaceCapabilitiesKHR& capabilities);
		void CleanupSwapChain();

		void CreateImageViews();
		void CreateRenderPass();

		// 帧级描述符布局(binding 0 = 相机 UBO):由上下文拥有,与管线解耦。
		// 必须与 PipelineSpe::DefaultFrameBindings() 定义一致,两者才能共用同一份描述符集。
		void CreateFrameDescriptorSetLayout();
		void CreateMaterialDescriptorSetLayout();

		void CreateCommandPool();

		void CreateFramebuffers();
		void CreateUniformBuffers();
		void CopyBuffer(vk::Buffer srcBuffer, vk::Buffer dstBuffer, vk::DeviceSize size);

		void CreateDescriptorPool();
		void CreateDescriptorSets();
		void CreateCommandBuffer();
		void CreateSynObjects();

		// 动态批缓冲:创建(含常驻映射)与销毁
		void CreateDynamicBuffers();
		void CreateImGuiContext();
		void ShutDownImGui();

		void RecreateSwapChain();
		void CreatePerImageSyncObjects();

		// ===== 离屏渲染目标 =====
		void CreateOffscreenTarget();
		void DestroyOffscreenTarget();
		void RecreateOffscreenTarget(vk::Extent2D extent);

		// ===== GPU 拾取目标(ID 缓冲)=====
		void CreatePickTarget();
		void DestroyPickTarget();
		// 录制场景绘制命令(把 m_DrawCommands 逐条画出来);
		// 离屏路径与直接路径共用,只是调用时所在的 renderPass / viewport 不同。
		void RecordSceneCommands(vk::CommandBuffer commandBuffer);

		void DestroyDynamicBuffers();

		void UpdateUniformBuffer(uint32_t currentImage);
		void RecordCommandBuffer(vk::CommandBuffer commandBuffer, uint32_t imageIndex);
		void DrawFrame();

		// 调试回调:签名必须与 PFN_vkDebugUtilsMessengerCallbackEXT 完全一致
		static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
			VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
			VkDebugUtilsMessageTypeFlagsEXT messageType,
			const VkDebugUtilsMessengerCallbackDataEXT* pCallBackData,
			void* pUserData);

		// ============================================================================
		//  成员声明顺序 = 析构逆序(后声明的先销毁),依赖顺序已按下面顺序排好:
		//    m_Context(分发器,非资源)→ Instance → DebugMessenger → Surface →
		//    PhysicalDevice → Device → 各种 device 子资源;
		//    m_CommandPool 必须在 m_CommandBuffers 之前(command buffer 析构时
		//    vkFreeCommandBuffers 要用 pool);m_DescriptorPool 必须在 m_DescriptorSets 之前;
		//    顶点/索引缓冲必须在各自的 DeviceMemory 之后声明(buffer 要先于 memory 销毁)。
		// ============================================================================
		GLFWwindow* m_WindowHandle;

		// 函数指针分发器:DynamicLoader + 变体实例/设备分发器,本身不是 Vulkan 资源
		vk::raii::Context m_Context;

		vk::raii::Instance m_Instance{ nullptr };
		vk::raii::DebugUtilsMessengerEXT m_DebugMessenger{ nullptr };
		vk::raii::SurfaceKHR m_Surface{ nullptr };
		vk::raii::PhysicalDevice m_PhysicalDevice{ nullptr };
		vk::raii::Device m_Device{ nullptr };

		// 队列不拥有资源(clear() 只置空),仍用 RAII 包装以获得 submit/presentKHR 成员函数
		vk::raii::Queue m_GraphicsQueue{ nullptr };
		vk::raii::Queue m_PresentQueue{ nullptr };

		vk::raii::SwapchainKHR m_SwapChain{ nullptr };
		std::vector<vk::Image> m_SwapChainImage;              // 由交换链拥有,这里只是借用
		vk::Format m_SwapChainImageFormat = vk::Format::eUndefined;
		vk::Extent2D m_SwapChainExtent{};
		std::vector<vk::raii::ImageView> m_SwapChainImageViews;
		std::vector<vk::raii::Framebuffer> m_SwapChainFramebuffers;

		vk::raii::RenderPass m_RenderPass{ nullptr };

		// ===== 离屏渲染目标(ViewPort 场景纹理)=====
		// 声明顺序保证析构逆序正确:
		//   memory 在 image 之前 → image 先销毁再释放内存;
		//   framebuffer 在最后       → 先销毁 framebuffer(它引用 renderPass 和 view)。
		// 图像带 eColorAttachment | eSampled:既能当颜色附件,又能被 ImGui 采样。
		vk::raii::DeviceMemory m_ViewportMemory{ nullptr };
		vk::raii::Image m_ViewportImage{ nullptr };
		vk::raii::ImageView m_ViewportView{ nullptr };
		vk::raii::Sampler m_ViewportSampler{ nullptr };
		vk::raii::RenderPass m_ViewportRenderPass{ nullptr };   // finalLayout = SHADER_READ_ONLY_OPTIMAL
		vk::raii::Framebuffer m_ViewportFramebuffer{ nullptr };

		// ===== GPU 拾取目标(ID pass: R32_UINT)=====
		// 声明顺序保证析构逆序: staging buffer → staging memory → pipeline → framebuffer →
		// renderPass → view → image → memory,所有依赖都先于被依赖者销毁。
		vk::raii::DeviceMemory m_PickMemory{ nullptr };
		vk::raii::Image m_PickImage{ nullptr };
		vk::raii::ImageView m_PickView{ nullptr };
		vk::raii::RenderPass m_PickRenderPass{ nullptr };   // finalLayout = TRANSFER_SRC_OPTIMAL
		vk::raii::Framebuffer m_PickFramebuffer{ nullptr };
		Scope<VulkanPipeline> m_PickPipeline;               // 只与 m_PickRenderPass 兼容的管线
		vk::raii::DeviceMemory m_PickStagingMemory{ nullptr };
		vk::raii::Buffer m_PickStagingBuffer{ nullptr };
		void* m_PickStagingMapped = nullptr;

		vk::Extent2D m_ViewportExtent{ 1280, 720 };
		VkDescriptorSet m_ViewportTextureId = VK_NULL_HANDLE;   // 借用:ImGui 后端拥有的描述符集
		// 已通过 RegisterImGuiTexture 注册给 ImGui 的 Texture2D(持有 Ref)。
		// 这些图像可能仍被 GPU 采样:成员在 ~VulkanContext 的 waitIdle() 之后才析构,
		// 所以即使 CreateNodeWindow 先销毁,也不会提前释放正在使用的图像内存。
		std::vector<Ref<Texture2D>> m_ImGuiTextures;
		bool m_OffscreenEnabled = false;

		// 帧级描述符布局:管线只是"引用"同一定义的布局,这里由上下文拥有,
		// 因此管线可以从上下文里挪走(现在由 Renderer2D 创建并持有)。
		vk::raii::DescriptorSetLayout m_FrameDescriptorSetLayout{ nullptr };
		vk::raii::DescriptorSetLayout m_MaterialDescriptorSetLayout{ nullptr };

		vk::raii::CommandPool m_CommandPool{ nullptr };

		// memory 先声明、buffer 后声明 → 析构时 buffer 先销毁,再释放 memory
		std::vector<vk::raii::DeviceMemory> m_UniformBuffersMemory;
		std::vector<vk::raii::Buffer> m_UniformBuffers;
		std::vector<void*> m_UniformBuffersMapped;

		vk::raii::DescriptorPool m_DescriptorPool{ nullptr };
		std::vector<vk::raii::DescriptorSet> m_DescriptorSets;

		std::vector<vk::raii::CommandBuffer> m_CommandBuffers;
		vk::CommandBuffer m_CurrentCommandBuffer{ nullptr };   // 借用:指向 m_CommandBuffers 之一

		std::vector<vk::raii::Semaphore> m_ImageAvailableSemaphores;
		std::vector<vk::raii::Fence> m_InFlightFences;

		std::vector<vk::raii::Semaphore> m_RenderFinishedSemaphores;
		std::vector<vk::Fence> m_ImagesFlight;                 // 借用:m_InFlightFences 里的句柄

		// ===== 动态批缓冲(每帧一份, host-visible + 常驻映射, CPU 直接 memcpy) =====
		// 顶点缓冲按"字节竞技场"使用:不假设 stride,任何顶点布局的几何都能依次追加。
		std::vector<vk::raii::DeviceMemory> m_DynamicVertexMemory;
		std::vector<vk::raii::Buffer> m_DynamicVertexBuffers;
		std::vector<void*> m_DynamicVertexMapped;

		std::vector<vk::raii::DeviceMemory> m_DynamicIndexMemory;
		std::vector<vk::raii::Buffer> m_DynamicIndexBuffers;
		std::vector<void*> m_DynamicIndexMapped;

		std::vector<uint32_t> m_DynamicVertexBytesUsed;   // 每帧已写入的顶点字节数
		std::vector<uint32_t> m_DynamicIndexCounts;       // 每帧已写入的索引数

		vk::DeviceSize m_DynamicVertexCapacityBytes = 0;
		vk::DeviceSize m_DynamicIndexCapacityBytes = 0;

		// 本帧的绘制命令列表:Begin 时清空,RecordCommandBuffer 遍历执行
		std::vector<DrawCommand> m_DrawCommands;

		// 容量按字节计:4 MB 顶点足以容纳约 20 万个 20 字节顶点(远超当前需求)
		static constexpr uint32_t MAX_DYNAMIC_VERTEX_BYTES = 4 * 1024 * 1024;
		static constexpr uint32_t MAX_DYNAMIC_INDICES = 150000;

		int m_CurrentFrame = 0;
		uint32_t m_GraphicsQueueFamily = 0;
		uint32_t m_PresentQueueFamily = 0;

		UniformBufferObject m_UniBufferObject = {};

		static const int MAX_FRAMES_IN_FLIGHT = 2;
		static const uint32_t MAX_MATERIALS = 128;

		const std::vector<const char*> m_ValidationLayers = {
			"VK_LAYER_KHRONOS_validation"
		};

		const std::vector<const char*> m_DeviceExtensions = {
			VK_KHR_SWAPCHAIN_EXTENSION_NAME
		};

		const std::vector<const char*> m_RequiredDeviceExtension = {
			vk::KHRSwapchainExtensionName
		};

		static VulkanContext* s_Instance;
	};
}
