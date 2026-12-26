#include <algorithm>
#include <limits>
#include <string>
#include <set>
#include <array>
#include <chrono>
#include <cstring>
#include <utility>
#include <ranges>
#include <filesystem>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

#include "Application.h"

#include "Core/Assert.h"
#include "Core/VulLog.h"

#include "ImGui/ImGuiLayer.h"

#include "Platform/Vulkan/VulkanContext.h"
#include "Platform/Vulkan/VulkanPipeline.h"
#include "Platform/Vulkan/VulkanMaterial.h"
#include "Platform/Vulkan/VulkanTexture2D.h"

namespace Vulcanite {
	// 注:静态四边形数据已移除。几何数据由应用层(Renderer2D)每帧通过
	// UploadDynamicGeometry 提交到动态批缓冲;管线(含顶点布局/着色器)由 VulkanPipeline 拥有。

	VulkanContext* VulkanContext::s_Instance = nullptr;

	VulkanContext::VulkanContext(GLFWwindow* windowHandle)
		: m_WindowHandle(windowHandle) {
		s_Instance = this;
	}

	VulkanContext::~VulkanContext() {
		ShutDownImGui();

		s_Instance = nullptr;
		// 先等 GPU 完成所有已提交的命令,再让 RAII 成员按"声明逆序"自动销毁。
		// (否则可能销毁仍在被命令缓冲使用的 framebuffer 等,触发 VUID-vkDestroyFramebuffer-framebuffer-00892)
		// 注意:这里不再有任何 vkDestroy* / vkFree* —— 全部交给 vk::raii::* 的析构函数。
		if (*m_Device) {
			m_Device.waitIdle();
		}
	}

	void VulkanContext::Init(int width, int height) {
		glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
		glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

		if (!m_WindowHandle) {
			m_WindowHandle = glfwCreateWindow(width, height, "", nullptr, nullptr);
		}

		// RAII 的创建构造失败会抛 vk::SystemError。这里统一兜住:
		// 记录完整错误(含 VkResult 与是哪一步),然后断言 —— 与原来"校验返回值 + 断言"等价,
		// 但不会让异常一路冒到 main 之外导致 terminate。
		try {
			CreateInstance();

		#ifdef VULCANITE_DEBUG
			SetupDebugMessenger();
		#endif
			CreateSurface();
			PickPhysicalDevice();
			CreateLogicalDevice();
			CreateSwapChain();
			CreateImageViews();
			CreateRenderPass();
			CreateFrameDescriptorSetLayout();   // 帧级布局必须在描述符池/集之前
			CreateMaterialDescriptorSetLayout();
			CreateFramebuffers();
			CreateCommandPool();
			CreateUniformBuffers();
			CreateDescriptorPool();
			CreateDescriptorSets();
			CreateCommandBuffer();
			CreateSynObjects();
			CreateDynamicBuffers();
			CreateOffscreenTarget();   // 离屏目标必须在 ImGui 初始化之前(ImGui 要采样它)
			CreateImGuiContext();
		}
		catch (const vk::SystemError& error) {
			VULCANITE_CORE_ERROR("Vulkan 初始化失败:{0}", error.what());
			VULCANITE_CORE_ASSERT(false, "Vulkan 初始化失败(见上一条日志)!");
			return;
		}

		VULCANITE_CORE_INFO("Vulkan context initialized successfully (swapchain {0}x{1})",
			m_SwapChainExtent.width, m_SwapChainExtent.height);
	}

	void VulkanContext::CreateInstance() {
	#ifdef VULCANITE_DEBUG
		bool suppValidatLayer = CheckValidationLayerSupport();
		VULCANITE_CORE_ASSERT(suppValidatLayer, "Vulkan validation layer non't support");
	#endif

		vk::ApplicationInfo appInfo{};
		appInfo.pApplicationName = "Vulcanite";
		appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
		appInfo.pEngineName = "No Engine";
		appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);

		// 请求的 Vulkan 版本:优先 1.4,退化到 1.3(引擎用到的 dynamicRendering /
		// synchronization2 都是 1.3 特性,再低就没有意义了)。
		// 注意:之前这里写死 1.0,却在 IsDeviceSuitable() 里查询
		// vk::PhysicalDeviceVulkan13Features —— 1.0 实例下这些结构体不会被填充,
		// 导致 dynamicRendering / synchronization2 恒为 false,最终把所有 GPU 判成"不合适"。
		const uint32_t loaderApiVersion = vk::enumerateInstanceVersion();
		VULCANITE_CORE_ASSERT(loaderApiVersion >= VK_API_VERSION_1_3,
			"Vulkan loader 版本过低:需要 >= 1.3(请更新显卡驱动 / Vulkan Runtime)");

		appInfo.apiVersion = (loaderApiVersion >= VK_API_VERSION_1_4) ? VK_API_VERSION_1_4 : VK_API_VERSION_1_3;

		VULCANITE_CORE_INFO("Vulkan instance version: {0}.{1} (loader {2}.{3}.{4})",
			VK_API_VERSION_MAJOR(appInfo.apiVersion), VK_API_VERSION_MINOR(appInfo.apiVersion),
			VK_API_VERSION_MAJOR(loaderApiVersion), VK_API_VERSION_MINOR(loaderApiVersion),
			VK_API_VERSION_PATCH(loaderApiVersion));

		vk::InstanceCreateInfo createInfo{};
		createInfo.pApplicationInfo = &appInfo;

		std::vector<const char*> extension = GetRequiredExtensions();
		createInfo.setPEnabledExtensionNames(extension);

	#ifdef VULCANITE_DEBUG
		vk::DebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
		createInfo.setPEnabledLayerNames(m_ValidationLayers);

		PopulateDebugMessengerCreateInfo(debugCreateInfo);

		createInfo.pNext = &debugCreateInfo;
	#else
		createInfo.pNext = nullptr;
	#endif

		// RAII 创建构造:失败抛 vk::SystemError(等价于原来 vkCreateInstance 失败后的断言)
		m_Instance = vk::raii::Instance{ m_Context, createInfo };
		VULCANITE_CORE_ASSERT(*m_Instance, "vulkan create instance failed!");
	}

	bool VulkanContext::CheckValidationLayerSupport() const {
		const std::vector<vk::LayerProperties> availableLayers = m_Context.enumerateInstanceLayerProperties();

		for (const char* layerName : m_ValidationLayers) {
			auto itLayer = std::find_if(availableLayers.begin(), availableLayers.end(), [layerName](const vk::LayerProperties& comAvaLayre) {
				return strcmp(layerName, comAvaLayre.layerName.data()) == 0;
			});

			if (itLayer != availableLayers.end()) {
				return true;
			}
		}

		return false;
	}

	std::vector<const char*> VulkanContext::GetRequiredExtensions() const {
		uint32_t glfwExtensionCount = 0;
		const char** glfwExtensions;

		glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

		std::vector<const char*> extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);

	#ifdef VULCANITE_DEBUG
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	#endif // VULCANITE_DEBUG

		return extensions;
	}

	void VulkanContext::SetupDebugMessenger() {
		vk::DebugUtilsMessengerCreateInfoEXT createInfo{};
		PopulateDebugMessengerCreateInfo(createInfo);

		// Instance 的扩展函数由 Context 里的 InstanceDispatcher 解析,
		// 所以不再需要手写 vkGetInstanceProcAddr 包装
		m_DebugMessenger = vk::raii::DebugUtilsMessengerEXT{ m_Instance, createInfo };
		VULCANITE_CORE_ASSERT(*m_DebugMessenger, "failed to set up debug messenger!");
	}

	void VulkanContext::PopulateDebugMessengerCreateInfo(vk::DebugUtilsMessengerCreateInfoEXT& createInfo) {
		createInfo = vk::DebugUtilsMessengerCreateInfoEXT{};
		createInfo.setMessageSeverity(
			vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose |
			vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
			vk::DebugUtilsMessageSeverityFlagBitsEXT::eError);
		createInfo.setMessageType(
			vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
			vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
			vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance);
		// DebugCallback 保持 C 签名(日志文案与原来完全一致),
		// 这里按 Vulkan-Hpp 的惯例把函数指针转成 vk 命名空间的 PFN 类型(布局/ABI 相同)
		createInfo.pfnUserCallback = reinterpret_cast<vk::PFN_DebugUtilsMessengerCallbackEXT>(DebugCallback);
		createInfo.pUserData = nullptr;
	}

	void VulkanContext::CreateSurface() {
		// GLFW 只认裸句柄,这里先拿到 VkSurfaceKHR,再立刻交给 RAII 接管(创建构造析构会 vkDestroySurfaceKHR)
		VkSurfaceKHR surface = VK_NULL_HANDLE;
		VkResult result = glfwCreateWindowSurface(static_cast<VkInstance>(*m_Instance), m_WindowHandle, nullptr, &surface);
		VULCANITE_CORE_ASSERT(result == VK_SUCCESS, "failed to create window surface!");

		m_Surface = vk::raii::SurfaceKHR{ m_Instance, surface };
	}

	void VulkanContext::PickPhysicalDevice() {
		std::vector<vk::raii::PhysicalDevice> pyhDevices = m_Instance.enumeratePhysicalDevices();

		VULCANITE_CORE_ASSERT(!pyhDevices.empty(), "Physical devices count is 0!");

		auto const devIt = std::ranges::find_if(pyhDevices, [&](auto const& phyDevice) {
			return IsDeviceSuitable(phyDevice);
		});

		if (devIt == pyhDevices.end()) {
			VULCANITE_CORE_ASSERT(false, "failed to find a suitable GPU!");
		}

		m_PhysicalDevice = *devIt;
		// 打印选中 GPU 的设备名,方便确认连接到了哪块显卡
		vk::PhysicalDeviceProperties deviceProperties = m_PhysicalDevice.getProperties();
		VULCANITE_CORE_INFO("Pick physical device: {0}", deviceProperties.deviceName.data());
	}

	void VulkanContext::CreateLogicalDevice() {
		QueueFamilyIndices indices = FindQueueFamilies(m_PhysicalDevice);

		float queuePriority = 1.0f;
		std::vector<vk::DeviceQueueCreateInfo> queueCreateInfos;
		std::set<uint32_t> uniqueQueueFamilies = { indices.graphicsFamily.value(),indices.presentFamily.value() };
		for (uint32_t queueFamily : uniqueQueueFamilies) {
			vk::DeviceQueueCreateInfo queueCreateInfo{};
			queueCreateInfo.queueFamilyIndex = queueFamily;
			queueCreateInfo.queueCount = 1;
			queueCreateInfo.pQueuePriorities = &queuePriority;
			queueCreateInfos.push_back(queueCreateInfo);
		}

		// query for Vulkan 1.3 features
		vk::PhysicalDeviceFeatures phyDevFeatur;
		phyDevFeatur.samplerAnisotropy = true;
		vk::PhysicalDeviceFeatures2 phyDevFeatur2;
		phyDevFeatur2.features = phyDevFeatur;
		vk::PhysicalDeviceVulkan13Features phyDevVul3Feature;
		phyDevVul3Feature.synchronization2 = true;
		phyDevVul3Feature.dynamicRendering = true;
		vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT phyDevExtDynFeature;
		phyDevExtDynFeature.extendedDynamicState = true;
		vk::StructureChain<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan13Features, vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT> featureChain = {
			phyDevFeatur2,
			phyDevVul3Feature,
			phyDevExtDynFeature
		};

		vk::DeviceCreateInfo createInfo{};
		// 特性已经通过 pNext 里的 VkPhysicalDeviceFeatures2 链指定,
		// 此时 pEnabledFeatures 必须为 nullptr(VUID-VkDeviceCreateInfo-pNext-00373)。
		createInfo.pNext = &featureChain.get<vk::PhysicalDeviceFeatures2>();
		createInfo.pEnabledFeatures = nullptr;

		createInfo.queueCreateInfoCount = 1,
		createInfo.setQueueCreateInfos(queueCreateInfos);

		createInfo.enabledExtensionCount = static_cast<uint32_t>(m_RequiredDeviceExtension.size());
		createInfo.setPEnabledExtensionNames(m_DeviceExtensions);

		// vk::raii::Device 的创建构造需要 vk::raii::PhysicalDevice
		m_Device = vk::raii::Device{ m_PhysicalDevice, createInfo };
		VULCANITE_CORE_ASSERT(*m_Device, "failed to create logical device!");

		m_GraphicsQueueFamily = indices.graphicsFamily.value();
		m_PresentQueueFamily = indices.presentFamily.value();

		m_GraphicsQueue = m_Device.getQueue(m_GraphicsQueueFamily, 0);
		m_PresentQueue = m_Device.getQueue(m_PresentQueueFamily, 0);
	}

	bool VulkanContext::IsDeviceSuitable(const vk::raii::PhysicalDevice& physicalDevice) {
		// Check if the physicalDevice supports the Vulkan 1.3 API version
		bool supportsVulkan1_3 = physicalDevice.getProperties().apiVersion >= VK_API_VERSION_1_3;

		// Check if any of the queue families support both graphics and presentation to our surface
		auto     queueFamilies = physicalDevice.getQueueFamilyProperties();
		uint32_t qfpIndex = 0;
		bool     supportsGraphicsAndPresent =
			std::ranges::any_of(queueFamilies,
				[&physicalDevice, &surface = this->m_Surface, &qfpIndex](auto const& qfp) {
					bool const suitable = (qfp.queueFlags & vk::QueueFlagBits::eGraphics) && physicalDevice.getSurfaceSupportKHR(qfpIndex, *surface);
					qfpIndex++;
					return suitable;
				});

		// Check if all required physicalDevice extensions are available
		auto availableDeviceExtensions = physicalDevice.enumerateDeviceExtensionProperties();
		bool supportsAllRequiredExtensions =
			std::ranges::all_of(m_RequiredDeviceExtension,
				[&availableDeviceExtensions](auto const& requiredDeviceExtension) {
					return std::ranges::any_of(availableDeviceExtensions,
						[requiredDeviceExtension](auto const& availableDeviceExtension) { return strcmp(availableDeviceExtension.extensionName, requiredDeviceExtension) == 0; });
				});

		// Check if the physicalDevice supports the required features
		auto features = physicalDevice.template getFeatures2<vk::PhysicalDeviceFeatures2,
			vk::PhysicalDeviceVulkan13Features,
			vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>();
		bool supportsRequiredFeatures = features.template get<vk::PhysicalDeviceFeatures2>().features.samplerAnisotropy &&
			features.template get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering &&
			features.template get<vk::PhysicalDeviceVulkan13Features>().synchronization2 &&
			features.template get<vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>().extendedDynamicState;

		// Return true if the physicalDevice meets all the criteria
		return supportsVulkan1_3 && supportsGraphicsAndPresent && supportsAllRequiredExtensions && supportsRequiredFeatures;
	}

	bool VulkanContext::CheckDeviceExtensionSupport(const vk::raii::PhysicalDevice& device) {
		const std::vector<vk::ExtensionProperties> availableExtensions = device.enumerateDeviceExtensionProperties();

		std::set<std::string> requireExtensions(m_DeviceExtensions.begin(), m_DeviceExtensions.end());

		for (const vk::ExtensionProperties& extension : availableExtensions) {
			requireExtensions.erase(extension.extensionName.data());
		}

		//如果m_DeviceExtensions当中的扩展都被支持的话，那么
		//requireExtensions当中的成员会被清空
		return requireExtensions.empty();
	}

	VulkanContext::QueueFamilyIndices VulkanContext::FindQueueFamilies(const vk::raii::PhysicalDevice& device) {
		QueueFamilyIndices indices;

		const std::vector<vk::QueueFamilyProperties> queueFamilies = device.getQueueFamilyProperties();

		int i = 0;
		for (const vk::QueueFamilyProperties& queueFamily : queueFamilies) {
			if (queueFamily.queueFlags & vk::QueueFlagBits::eGraphics) {
				indices.graphicsFamily = i;
			}

			// 只需要"存在某个支持呈现的队列族"这个布尔结果,异常即失败
			vk::Bool32 presentSupport = device.getSurfaceSupportKHR(static_cast<uint32_t>(i), *m_Surface);

			if (presentSupport) {
				indices.presentFamily = i;
			}

			if (indices.IsComplete()) {
				break;
			}

			i += 1;
		}

		return indices;
	}

	void VulkanContext::CreateSwapChain() {
		SwapChainSupportDetails swapChainSupport = QuerySwapChainSupport(m_PhysicalDevice);

		vk::SurfaceFormatKHR surfaceFormat = ChooseSwapSurfaceFormat(swapChainSupport.formats);
		vk::PresentModeKHR presentMode = ChooseSwapPresentMode(swapChainSupport.presentModes);
		vk::Extent2D extent = ChooseSwapExtent(swapChainSupport.capabilities);

		uint32_t imageCount = swapChainSupport.capabilities.minImageCount + 1;
		if (swapChainSupport.capabilities.maxImageCount > 0 && imageCount > swapChainSupport.capabilities.maxImageCount) {
			imageCount = swapChainSupport.capabilities.maxImageCount;
		}

		vk::SwapchainCreateInfoKHR createInfo{};
		createInfo.surface = *m_Surface;

		createInfo.minImageCount = imageCount;
		createInfo.imageFormat = surfaceFormat.format;
		createInfo.imageColorSpace = surfaceFormat.colorSpace;
		createInfo.imageExtent = extent;
		createInfo.imageArrayLayers = 1;
		createInfo.imageUsage = vk::ImageUsageFlagBits::eColorAttachment;

		QueueFamilyIndices indices = FindQueueFamilies(m_PhysicalDevice);
		uint32_t queueFamilyIndices[] = { indices.graphicsFamily.value(),indices.presentFamily.value() };

		if (indices.graphicsFamily != indices.presentFamily) {
			createInfo.imageSharingMode = vk::SharingMode::eConcurrent;
			createInfo.setQueueFamilyIndices(queueFamilyIndices);
		}
		else {
			createInfo.imageSharingMode = vk::SharingMode::eExclusive;
		}

		createInfo.preTransform = swapChainSupport.capabilities.currentTransform;
		createInfo.compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
		createInfo.presentMode = presentMode;
		createInfo.clipped = VK_TRUE;

		createInfo.oldSwapchain = nullptr;

		m_SwapChain = vk::raii::SwapchainKHR{ m_Device, createInfo };
		VULCANITE_CORE_ASSERT(*m_SwapChain, "failed to create swap chain!");

		m_SwapChainImage = m_SwapChain.getImages();

		m_SwapChainImageFormat = surfaceFormat.format;
		m_SwapChainExtent = extent;
	}

	vk::SurfaceFormatKHR VulkanContext::ChooseSwapSurfaceFormat(const std::vector<vk::SurfaceFormatKHR>& availableFormats) {
		for (const vk::SurfaceFormatKHR& availableFormat : availableFormats) {
			if (availableFormat.format == vk::Format::eB8G8R8A8Srgb && availableFormat.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
				return availableFormat;
			}
		}

		return availableFormats[0];
	}

	VulkanContext::SwapChainSupportDetails  VulkanContext::QuerySwapChainSupport(const vk::raii::PhysicalDevice& physicalDevice) {
		SwapChainSupportDetails details;

		details.capabilities = physicalDevice.getSurfaceCapabilitiesKHR(*m_Surface);

		details.formats = physicalDevice.getSurfaceFormatsKHR(*m_Surface);

		details.presentModes = physicalDevice.getSurfacePresentModesKHR(*m_Surface);

		return details;
	}

	vk::PresentModeKHR VulkanContext::ChooseSwapPresentMode(const std::vector<vk::PresentModeKHR>& availablePresentModes) {
		for (const vk::PresentModeKHR& availablePresentMode : availablePresentModes) {
			if (availablePresentMode == vk::PresentModeKHR::eMailbox) {
				return availablePresentMode;
			}
		}
		return vk::PresentModeKHR::eFifo;
	}

	vk::Extent2D VulkanContext::ChooseSwapExtent(const vk::SurfaceCapabilitiesKHR& capabilities) {
		if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
			return capabilities.currentExtent;
		}
		else {
			int width, height;
			glfwGetFramebufferSize(m_WindowHandle, &width, &height);

			vk::Extent2D actualExtent = {
				static_cast<uint32_t>(width),
				static_cast<uint32_t>(height)
			};

			actualExtent.width = std::clamp(actualExtent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
			actualExtent.height = std::clamp(actualExtent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);

			return actualExtent;
		}
	}

	void VulkanContext::CleanupSwapChain() {
		// 交换链相关资源全部是 RAII 成员/容器:清空即销毁,顺序为
		// framebuffer → image view → swapchain(与声明顺序相反)
		m_SwapChainFramebuffers.clear();
		m_SwapChainImageViews.clear();
		m_SwapChain.clear();
		m_SwapChainImage.clear();
	}

	void VulkanContext::CreateImageViews() {
		// RAII 元素不可拷贝/无默认构造,按 reserve + emplace_back 填充
		m_SwapChainImageViews.reserve(m_SwapChainImage.size());

		for (size_t i = 0; i < m_SwapChainImage.size(); i++) {
			vk::ImageViewCreateInfo createInfo{};
			createInfo.image = m_SwapChainImage[i];
			createInfo.viewType = vk::ImageViewType::e2D;
			createInfo.format = m_SwapChainImageFormat;
			createInfo.components.r = vk::ComponentSwizzle::eIdentity;
			createInfo.components.g = vk::ComponentSwizzle::eIdentity;
			createInfo.components.b = vk::ComponentSwizzle::eIdentity;
			createInfo.components.a = vk::ComponentSwizzle::eIdentity;
			createInfo.subresourceRange.aspectMask = vk::ImageAspectFlagBits::eColor;
			createInfo.subresourceRange.baseMipLevel = 0;
			createInfo.subresourceRange.levelCount = 1;
			createInfo.subresourceRange.baseArrayLayer = 0;
			createInfo.subresourceRange.layerCount = 1;

			m_SwapChainImageViews.emplace_back(m_Device, createInfo);
			VULCANITE_CORE_ASSERT(*m_SwapChainImageViews.back(), "failed to create image views!");
		}
	}

	void VulkanContext::CreateRenderPass() {
		vk::AttachmentDescription colorAttachment{};
		colorAttachment.format = m_SwapChainImageFormat;
		colorAttachment.samples = vk::SampleCountFlagBits::e1;
		colorAttachment.loadOp = vk::AttachmentLoadOp::eClear;
		colorAttachment.storeOp = vk::AttachmentStoreOp::eStore;
		colorAttachment.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		colorAttachment.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		colorAttachment.initialLayout = vk::ImageLayout::eUndefined;
		colorAttachment.finalLayout = vk::ImageLayout::ePresentSrcKHR;

		vk::AttachmentReference colorAttachmentRef{};
		colorAttachmentRef.attachment = 0;
		colorAttachmentRef.layout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::SubpassDescription subpass{};
		subpass.pipelineBindPoint = vk::PipelineBindPoint::eGraphics;
		subpass.setColorAttachments(colorAttachmentRef);

		// 与离屏 renderPass 保持完全一致的依赖列表:
		// renderPass 兼容性(VUID-vkCmdDrawIndexed-renderPass-02684)要求依赖数量/内容也相同,
		// 否则用交换链 renderPass 创建的管线不能在离屏 renderPass 里使用。
		// 依赖 1:外部 → 本 pass(颜色附件写前的可用性)
		// 依赖 2:本 pass → 外部(把颜色附件的写释放给后续采样)
		std::array<vk::SubpassDependency, 2> dependencies{};
		dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[0].dstSubpass = 0;
		dependencies[0].srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[0].srcAccessMask = {};
		dependencies[0].dstStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[0].dstAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;

		dependencies[1].srcSubpass = 0;
		dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[1].srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[1].srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;
		dependencies[1].dstStageMask = vk::PipelineStageFlagBits::eFragmentShader;
		dependencies[1].dstAccessMask = vk::AccessFlagBits::eShaderRead;

		vk::RenderPassCreateInfo renderPassInfo{};
		renderPassInfo.setAttachments(colorAttachment);
		renderPassInfo.setSubpasses(subpass);
		renderPassInfo.setDependencies(dependencies);

		m_RenderPass = vk::raii::RenderPass{ m_Device, renderPassInfo };
		VULCANITE_CORE_ASSERT(*m_RenderPass, "failed to create render pass!");
	}

	void VulkanContext::CreateFrameDescriptorSetLayout() {
		// 单一真相:布局内容来自 PipelineSpe::DefaultFrameBindings()
		const auto bindings = PipelineSpe::DefaultFrameBindings();
		const auto vkBindings = ToVkBindings(bindings);

		vk::DescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.setBindings(vkBindings);

		m_FrameDescriptorSetLayout = vk::raii::DescriptorSetLayout{ m_Device, layoutInfo };
		VULCANITE_CORE_ASSERT(*m_FrameDescriptorSetLayout, "failed to create frame descriptor set layout!");
	}

	void VulkanContext::CreateMaterialDescriptorSetLayout() {
		std::vector<vk::DescriptorSetLayoutBinding> vkBindings;
		for (uint32_t i = 0; i < MaxMaterialTextures; i++) {
			vk::DescriptorSetLayoutBinding bind{};
			bind.binding = i;
			bind.descriptorCount = 1;
			bind.descriptorType = vk::DescriptorType::eCombinedImageSampler;
			bind.stageFlags = vk::ShaderStageFlagBits::eFragment;
			vkBindings.push_back(bind);
		}

		vk::DescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.setBindings(vkBindings);
		m_MaterialDescriptorSetLayout = vk::raii::DescriptorSetLayout{ m_Device,layoutInfo };
		VULCANITE_CORE_ASSERT(*m_MaterialDescriptorSetLayout, "failed to create material descriptor set layout");
	}

	void VulkanContext::CreateCommandPool() {
		QueueFamilyIndices queueFamilyIndices = FindQueueFamilies(m_PhysicalDevice);

		vk::CommandPoolCreateInfo poolInfo{};
		poolInfo.flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer;
		poolInfo.queueFamilyIndex = queueFamilyIndices.graphicsFamily.value();

		m_CommandPool = vk::raii::CommandPool{ m_Device, poolInfo };
		VULCANITE_CORE_ASSERT(*m_CommandPool, "failed to create command pool!");
	}

	void VulkanContext::CreateFramebuffers() {
		m_SwapChainFramebuffers.reserve(m_SwapChainImageViews.size());

		for (size_t i = 0; i < m_SwapChainImageViews.size(); i++) {
			std::array<vk::ImageView, 1> attachments = {
				*m_SwapChainImageViews[i]
			};

			vk::FramebufferCreateInfo framebufferInfo{};
			framebufferInfo.renderPass = *m_RenderPass;
			framebufferInfo.setAttachments(attachments);
			framebufferInfo.width = m_SwapChainExtent.width;
			framebufferInfo.height = m_SwapChainExtent.height;
			framebufferInfo.layers = 1;

			m_SwapChainFramebuffers.emplace_back(m_Device, framebufferInfo);
			VULCANITE_CORE_ASSERT(*m_SwapChainFramebuffers.back(), "failed to create framebuffer");
		}
	}

	// 注:静态顶点/索引缓冲(CreateVertexBuffer / CreateIndexBuffer)已移除。
	// 几何数据改由应用层(Renderer2D)每帧通过 UploadDynamicGeometry 提交到动态批缓冲,
	// 由 RecordCommandBuffer 绑定动态缓冲完成绘制。CopyBuffer 保留,供后续加载模型/纹理使用。

	void VulkanContext::CreateUniformBuffers() {
		const vk::DeviceSize bufferSize = sizeof(UniformBufferObject);

		m_UniformBuffersMemory.reserve(MAX_FRAMES_IN_FLIGHT);
		m_UniformBuffers.reserve(MAX_FRAMES_IN_FLIGHT);
		m_UniformBuffersMapped.reserve(MAX_FRAMES_IN_FLIGHT);

		for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
			vk::raii::Buffer buffer{ nullptr };
			vk::raii::DeviceMemory memory{ nullptr };
			CreateBuffer(m_Device, m_PhysicalDevice, bufferSize, vk::BufferUsageFlagBits::eUniformBuffer, 
				vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent,
				buffer, memory);

			// 常驻映射:RAII DeviceMemory 析构时自动 unmap,这里只保存裸指针
			m_UniformBuffersMapped.push_back(memory.mapMemory(0, bufferSize));
			m_UniformBuffersMemory.push_back(std::move(memory));
			m_UniformBuffers.push_back(std::move(buffer));
		}
	}

	void VulkanContext::CopyBuffer(vk::Buffer srcBuffer, vk::Buffer dstBuffer, vk::DeviceSize size) {
		// 临时命令缓冲:离开作用域由 RAII 自动 vkFreeCommandBuffers
		vk::raii::CommandBuffer commandBuffer = BeginSingleTimeCommands(m_Device, m_CommandPool);

		vk::CommandBufferBeginInfo beginInfo{};
		beginInfo.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit;

		commandBuffer.begin(beginInfo);

		vk::BufferCopy copyRegion{};
		copyRegion.size = size;
		commandBuffer.copyBuffer(srcBuffer, dstBuffer, copyRegion);

		EndSingleTimeCommands(m_GraphicsQueue, std::move(commandBuffer));
	}

	void VulkanContext::CreateDescriptorPool() {
		std::array<vk::DescriptorPoolSize, 2> poolSize = {
			vk::DescriptorPoolSize{vk::DescriptorType::eUniformBuffer,static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT)},
			vk::DescriptorPoolSize{vk::DescriptorType::eCombinedImageSampler,MAX_MATERIALS * MaxMaterialTextures}
		};

		vk::DescriptorPoolCreateInfo poolInfo;
		poolInfo.setFlags(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet);
		poolInfo.setPoolSizes(poolSize);
		poolInfo.maxSets = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT) + MAX_MATERIALS;

		m_DescriptorPool = vk::raii::DescriptorPool{ m_Device, poolInfo };
		VULCANITE_CORE_ASSERT(*m_DescriptorPool, "failed to create descriptor pool!");
	}

	void VulkanContext::CreateDescriptorSets() {
		// 帧级布局由上下文自己拥有(不再向管线要):管线只是"引用"同一定义的布局。
		VULCANITE_CORE_ASSERT(*m_FrameDescriptorSetLayout, "帧描述符布局尚未创建!");
		if (!*m_FrameDescriptorSetLayout) {
			return;
		}
		std::vector<vk::DescriptorSetLayout> layouts(MAX_FRAMES_IN_FLIGHT, *m_FrameDescriptorSetLayout);
		vk::DescriptorSetAllocateInfo allocInfo{};
		allocInfo.descriptorPool = *m_DescriptorPool;
		allocInfo.setSetLayouts(layouts);

		// 返回的是 std::vector<vk::raii::DescriptorSet>:析构时逐个 vkFreeDescriptorSets
		m_DescriptorSets = m_Device.allocateDescriptorSets(allocInfo);
		VULCANITE_CORE_ASSERT(m_DescriptorSets.size() == static_cast<size_t>(MAX_FRAMES_IN_FLIGHT),
			"failed to allocate descriptor sets!");

		for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
			vk::DescriptorBufferInfo bufferInfo{};
			bufferInfo.buffer = *m_UniformBuffers[i];
			bufferInfo.offset = 0;
			bufferInfo.range = sizeof(UniformBufferObject);

			vk::WriteDescriptorSet descriptorWrite{};
			descriptorWrite.dstSet = *m_DescriptorSets[i];
			descriptorWrite.dstBinding = 0;
			descriptorWrite.dstArrayElement = 0;
			descriptorWrite.descriptorType = vk::DescriptorType::eUniformBuffer;
			descriptorWrite.descriptorCount = 1;
			descriptorWrite.pBufferInfo = &bufferInfo;

			m_Device.updateDescriptorSets(descriptorWrite, {});
		}
	}

	void VulkanContext::CreateCommandBuffer() {
		vk::CommandBufferAllocateInfo allocInfo{};
		allocInfo.commandPool = *m_CommandPool;
		allocInfo.level = vk::CommandBufferLevel::ePrimary;
		allocInfo.commandBufferCount = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT);

		// RAII 命令缓冲析构时 vkFreeCommandBuffers(所以 m_CommandPool 必须比它更晚销毁)
		m_CommandBuffers = m_Device.allocateCommandBuffers(allocInfo);
		VULCANITE_CORE_ASSERT(m_CommandBuffers.size() == static_cast<size_t>(MAX_FRAMES_IN_FLIGHT),
			"failed to allocate command buffers");
	}

	void VulkanContext::CreateSynObjects() {
		const size_t imageCount = m_SwapChainImageViews.size();
		m_ImagesFlight.assign(imageCount, vk::Fence{});

		m_ImageAvailableSemaphores.reserve(MAX_FRAMES_IN_FLIGHT);
		m_InFlightFences.reserve(MAX_FRAMES_IN_FLIGHT);
		m_RenderFinishedSemaphores.reserve(imageCount);

		vk::SemaphoreCreateInfo semaphoreInfo{};

		vk::FenceCreateInfo fenceInfo{};
		fenceInfo.flags = vk::FenceCreateFlagBits::eSignaled;

		for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
			m_ImageAvailableSemaphores.emplace_back(m_Device, semaphoreInfo);
			m_InFlightFences.emplace_back(m_Device, fenceInfo);
			VULCANITE_CORE_ASSERT(*m_ImageAvailableSemaphores.back(), "failed to create frame sync objects!");
			VULCANITE_CORE_ASSERT(*m_InFlightFences.back(), "failed to create frame sync objects!");
		}

		// ===== 每交换链图像的同步对象(数量随 imageCount 变化)=====
		CreatePerImageSyncObjects();
	}

	void VulkanContext::CreateDynamicBuffers() {
		// 顶点缓冲按**字节竞技场**使用:不再假设单一 stride,
		// 因此可以同时容纳不同顶点布局(位置+颜色、只有位置、带 UV……)的几何。
		const vk::DeviceSize vertexBytes = static_cast<vk::DeviceSize>(MAX_DYNAMIC_VERTEX_BYTES);
		const vk::DeviceSize indexBytes = static_cast<vk::DeviceSize>(MAX_DYNAMIC_INDICES) * sizeof(uint32_t);

		m_DynamicVertexCapacityBytes = vertexBytes;
		m_DynamicIndexCapacityBytes = indexBytes;

		const size_t frameCount = MAX_FRAMES_IN_FLIGHT;

		// RAII 元素无默认构造且不可拷贝:先 reserve,再逐个 push_back 移动进去
		m_DynamicVertexMemory.reserve(frameCount);
		m_DynamicVertexBuffers.reserve(frameCount);
		m_DynamicVertexMapped.reserve(frameCount);
		m_DynamicIndexMemory.reserve(frameCount);
		m_DynamicIndexBuffers.reserve(frameCount);
		m_DynamicIndexMapped.reserve(frameCount);
		m_DynamicVertexBytesUsed.assign(frameCount, 0);
		m_DynamicIndexCounts.assign(frameCount, 0);
		m_DrawCommands.clear();

		// CPU 可直接写入的内存类型;HOST_COHERENT 保证 memcpy 后 GPU 立即可见(无需手动 flush)
		const vk::MemoryPropertyFlags hostFlags =
			vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent;

		for (size_t i = 0; i < frameCount; i++) {
			// 动态顶点缓冲:创建 + 常驻映射(后面每帧直接 memcpy 写入)
			vk::raii::Buffer vertexBuffer{ nullptr };
			vk::raii::DeviceMemory vertexMemory{ nullptr };
			CreateBuffer(m_Device, m_PhysicalDevice, vertexBytes, vk::BufferUsageFlagBits::eVertexBuffer, hostFlags, vertexBuffer, vertexMemory);
			m_DynamicVertexMapped.push_back(vertexMemory.mapMemory(0, vertexBytes));
			m_DynamicVertexMemory.push_back(std::move(vertexMemory));
			m_DynamicVertexBuffers.push_back(std::move(vertexBuffer));

			// 动态索引缓冲:批处理合并后顶点数可能超过 65535,故统一使用 uint32 索引
			vk::raii::Buffer indexBuffer{ nullptr };
			vk::raii::DeviceMemory indexMemory{ nullptr };
			CreateBuffer(m_Device, m_PhysicalDevice, indexBytes, vk::BufferUsageFlagBits::eIndexBuffer, hostFlags, indexBuffer, indexMemory);
			m_DynamicIndexMapped.push_back(indexMemory.mapMemory(0, indexBytes));
			m_DynamicIndexMemory.push_back(std::move(indexMemory));
			m_DynamicIndexBuffers.push_back(std::move(indexBuffer));
		}

		VULCANITE_CORE_INFO("Dynamic batch buffers ready: {0} KiB vertex bytes / {1} indices per frame, {2} frames",
			MAX_DYNAMIC_VERTEX_BYTES / 1024, MAX_DYNAMIC_INDICES, frameCount);
	}

	void VulkanContext::CreateImGuiContext() {
		if (ImGui::GetCurrentContext() == nullptr) {
			ImGui::CreateContext();
		}

		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
#ifdef IMGUI_HAS_DOCK
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#endif 

		if (std::filesystem::exists("C:/Windows/Fonts/msyh.ttc")) {
			io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/msyh.ttc", 18.0f, nullptr,
				io.Fonts->GetGlyphRangesChineseFull());
		}
		else if (std::filesystem::exists("C:/Windows/Fonts/simhei.ttf")) {
			io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/simhei.ttf", 18.0f, nullptr,
				io.Fonts->GetGlyphRangesChineseFull());
		}

		if (!ImGui_ImplGlfw_InitForVulkan(static_cast<GLFWwindow*>(m_WindowHandle), true)) {
			VULCANITE_CORE_ERROR("ImGui GLFW 后端初始化失败!");
			return;
		}

		if (m_GraphicsQueueFamily == UINT32_MAX) {
			VULCANITE_CORE_ERROR("图形队列族索引未初始化!");
			return;
		}

		ImGui_ImplVulkan_InitInfo info{};
		info.ApiVersion = VK_API_VERSION_1_4;
		info.Instance = *m_Instance;
		info.PhysicalDevice = *m_PhysicalDevice;
		info.Device = *m_Device;
		info.QueueFamily = m_GraphicsQueueFamily;
		info.Queue = *m_GraphicsQueue;
		info.DescriptorPoolSize = 32;   // 字体图集 + ViewPort 纹理 + 以后可能的其它 ImGui 纹理
		info.MinImageCount = static_cast<uint32_t>(m_SwapChainImage.size());
		info.ImageCount = static_cast<uint32_t>(m_SwapChainImage.size());
		info.PipelineInfoMain.RenderPass = *m_RenderPass;
		info.PipelineInfoMain.Subpass = 0;
		info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
		info.UseDynamicRendering = false;

		if (!ImGui_ImplVulkan_Init(&info)) {
			VULCANITE_CORE_ERROR("ImGui Vulkan 后端初始化失败!");
			return;
		}

		// 把离屏目标注册给 ImGui(ViewPort 窗口里 ImGui::Image 用它显示场景纹理)
		if (*m_ViewportView) {
			m_ViewportTextureId = ImGui_ImplVulkan_AddTexture(
				static_cast<VkImageView>(*m_ViewportView),
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}

		VULCANITE_CORE_INFO("ImGui initialized (ImageCount={0}, QueueFamily={1})", info.ImageCount, info.QueueFamily);
	}

	void VulkanContext::ShutDownImGui() {
		ImGui_ImplVulkan_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
		// 描述符集/池已随 ImGui 后端关闭一起销毁,这里只是把借用句柄置空
		m_ViewportTextureId = VK_NULL_HANDLE;
	}

	// ============================================================================
	//  离屏渲染目标(ViewPort 场景纹理)
	// ============================================================================
	void VulkanContext::CreateOffscreenTarget() {
		if (m_ViewportExtent.width == 0 || m_ViewportExtent.height == 0) {
			m_ViewportExtent = vk::Extent2D{ 1280, 720 };
		}

		// 格式必须与交换链一致:
		// 现有的图形管线都是针对交换链 renderPass 创建的,renderPass 兼容性要求
		// 附件的格式/采样数相同(VUID-vkCmdDrawIndexed-renderPass-02684)。
		const vk::Format colorFormat = m_SwapChainImageFormat;

		// 1) 图像:颜色附件 + 可采样(交换链图像没有 eSampled,所以不能直接复用它)
		Create2DImage(m_Device, m_PhysicalDevice,
			m_ViewportExtent.width, m_ViewportExtent.height,
			colorFormat, vk::ImageTiling::eOptimal,
			vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
			vk::MemoryPropertyFlagBits::eDeviceLocal,
			m_ViewportImage, m_ViewportMemory);

		// 2) 视图
		vk::ImageViewCreateInfo viewInfo{};
		viewInfo.image = *m_ViewportImage;
		viewInfo.viewType = vk::ImageViewType::e2D;
		viewInfo.format = colorFormat;
		viewInfo.subresourceRange = { vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1 };
		m_ViewportView = vk::raii::ImageView{ m_Device, viewInfo };

		// 3) 采样器:ImGui 采样用线性过滤 + 边缘钳制
		vk::SamplerCreateInfo samplerInfo{};
		samplerInfo.magFilter = vk::Filter::eLinear;
		samplerInfo.minFilter = vk::Filter::eLinear;
		samplerInfo.mipmapMode = vk::SamplerMipmapMode::eLinear;
		samplerInfo.addressModeU = vk::SamplerAddressMode::eClampToEdge;
		samplerInfo.addressModeV = vk::SamplerAddressMode::eClampToEdge;
		samplerInfo.addressModeW = vk::SamplerAddressMode::eClampToEdge;
		samplerInfo.minLod = 0.0f;
		samplerInfo.maxLod = 0.0f;
		m_ViewportSampler = vk::raii::Sampler{ m_Device, samplerInfo };

		// 4) 专用 RenderPass:
		//    - loadOp = clear、finalLayout = SHADER_READ_ONLY_OPTIMAL(供 ImGui 采样)
		vk::AttachmentDescription colorAttachment{};
		colorAttachment.format = colorFormat;
		colorAttachment.samples = vk::SampleCountFlagBits::e1;
		colorAttachment.loadOp = vk::AttachmentLoadOp::eClear;
		colorAttachment.storeOp = vk::AttachmentStoreOp::eStore;
		colorAttachment.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		colorAttachment.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		colorAttachment.initialLayout = vk::ImageLayout::eUndefined;
		colorAttachment.finalLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

		vk::AttachmentReference colorAttachmentRef{};
		colorAttachmentRef.attachment = 0;
		colorAttachmentRef.layout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::SubpassDescription subpass{};
		subpass.pipelineBindPoint = vk::PipelineBindPoint::eGraphics;
		subpass.setColorAttachments(colorAttachmentRef);

		// 依赖 1:外部 → 本 pass,确保颜色附件的写操作对后续可见
		// 依赖 2:本 pass → 外部,把颜色附件的写释放给后面的 ImGui pass 采样
		std::array<vk::SubpassDependency, 2> dependencies{};
		dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[0].dstSubpass = 0;
		dependencies[0].srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[0].srcAccessMask = {};
		dependencies[0].dstStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[0].dstAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;

		dependencies[1].srcSubpass = 0;
		dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[1].srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[1].srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;
		dependencies[1].dstStageMask = vk::PipelineStageFlagBits::eFragmentShader;
		dependencies[1].dstAccessMask = vk::AccessFlagBits::eShaderRead;

		vk::RenderPassCreateInfo renderPassInfo{};
		renderPassInfo.setAttachments(colorAttachment);
		renderPassInfo.setSubpasses(subpass);
		renderPassInfo.setDependencies(dependencies);
		m_ViewportRenderPass = vk::raii::RenderPass{ m_Device, renderPassInfo };

		// 5) Framebuffer
		vk::FramebufferCreateInfo framebufferInfo{};
		framebufferInfo.renderPass = *m_ViewportRenderPass;
		framebufferInfo.setAttachments(*m_ViewportView);
		framebufferInfo.width = m_ViewportExtent.width;
		framebufferInfo.height = m_ViewportExtent.height;
		framebufferInfo.layers = 1;
		m_ViewportFramebuffer = vk::raii::Framebuffer{ m_Device, framebufferInfo };

		// ID 拾取目标与 ViewPort 同尺寸,随离屏目标一起创建/重建/销毁
		CreatePickTarget();

		VULCANITE_CORE_INFO("Offscreen target created: {0}x{1}", m_ViewportExtent.width, m_ViewportExtent.height);
	}

	void VulkanContext::DestroyOffscreenTarget() {
		// 先注销 ImGui 纹理(释放描述符集),再销毁 imageView
		if (m_ViewportTextureId != VK_NULL_HANDLE && ImGui::GetCurrentContext() != nullptr) {
			ImGui_ImplVulkan_RemoveTexture(m_ViewportTextureId);
		}
		m_ViewportTextureId = VK_NULL_HANDLE;

		// 拾取目标也属于离屏 ViewPort 的一部分,一起销毁
		DestroyPickTarget();

		// RAII:整体赋值空句柄 = 销毁旧对象
		m_ViewportFramebuffer = vk::raii::Framebuffer{ nullptr };
		m_ViewportRenderPass = vk::raii::RenderPass{ nullptr };
		m_ViewportSampler = vk::raii::Sampler{ nullptr };
		m_ViewportView = vk::raii::ImageView{ nullptr };
		m_ViewportImage = vk::raii::Image{ nullptr };
		m_ViewportMemory = vk::raii::DeviceMemory{ nullptr };
	}

	// ===== GPU 拾取目标(ID 缓冲: R32_UINT)=====
	void VulkanContext::CreatePickTarget() {
		DestroyPickTarget();

		if (m_ViewportExtent.width == 0 || m_ViewportExtent.height == 0) {
			return;
		}

		const vk::Format idFormat = vk::Format::eR32Uint;
		const vk::FormatFeatureFlags features = m_PhysicalDevice.getFormatProperties(idFormat).optimalTilingFeatures;
		if (!(features & vk::FormatFeatureFlagBits::eColorAttachment)) {
			VULCANITE_CORE_ERROR("GPU 拾取不可用: 设备不支持 R32_UINT 颜色附件");
			return;
		}

		// 1) ID 图像: color attachment + transfer src(读回用)
		Create2DImage(m_Device, m_PhysicalDevice,
			m_ViewportExtent.width, m_ViewportExtent.height,
			idFormat, vk::ImageTiling::eOptimal,
			vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc,
			vk::MemoryPropertyFlagBits::eDeviceLocal,
			m_PickImage, m_PickMemory);

		vk::ImageViewCreateInfo viewInfo{};
		viewInfo.image = *m_PickImage;
		viewInfo.viewType = vk::ImageViewType::e2D;
		viewInfo.format = idFormat;
		viewInfo.subresourceRange = { vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1 };
		m_PickView = vk::raii::ImageView{ m_Device, viewInfo };

		// 2) 专用 RenderPass:清成 0;结束后自动转到 TRANSFER_SRC_OPTIMAL 供 copy
		vk::AttachmentDescription colorAttachment{};
		colorAttachment.format = idFormat;
		colorAttachment.samples = vk::SampleCountFlagBits::e1;
		colorAttachment.loadOp = vk::AttachmentLoadOp::eClear;
		colorAttachment.storeOp = vk::AttachmentStoreOp::eStore;
		colorAttachment.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		colorAttachment.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		colorAttachment.initialLayout = vk::ImageLayout::eUndefined;
		colorAttachment.finalLayout = vk::ImageLayout::eTransferSrcOptimal;

		vk::AttachmentReference colorAttachmentRef{};
		colorAttachmentRef.attachment = 0;
		colorAttachmentRef.layout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::SubpassDescription subpass{};
		subpass.pipelineBindPoint = vk::PipelineBindPoint::eGraphics;
		subpass.setColorAttachments(colorAttachmentRef);

		std::array<vk::SubpassDependency, 2> dependencies{};
		dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[0].dstSubpass = 0;
		dependencies[0].srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[0].srcAccessMask = {};
		dependencies[0].dstStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[0].dstAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;

		dependencies[1].srcSubpass = 0;
		dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[1].srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput;
		dependencies[1].srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;
		dependencies[1].dstStageMask = vk::PipelineStageFlagBits::eTransfer;
		dependencies[1].dstAccessMask = vk::AccessFlagBits::eTransferRead;

		vk::RenderPassCreateInfo renderPassInfo{};
		renderPassInfo.setAttachments(colorAttachment);
		renderPassInfo.setSubpasses(subpass);
		renderPassInfo.setDependencies(dependencies);
		m_PickRenderPass = vk::raii::RenderPass{ m_Device, renderPassInfo };

		// 3) Framebuffer
		vk::FramebufferCreateInfo framebufferInfo{};
		framebufferInfo.renderPass = *m_PickRenderPass;
		framebufferInfo.setAttachments(*m_PickView);
		framebufferInfo.width = m_ViewportExtent.width;
		framebufferInfo.height = m_ViewportExtent.height;
		framebufferInfo.layers = 1;
		m_PickFramebuffer = vk::raii::Framebuffer{ m_Device, framebufferInfo };

		// 4) 读回用的 staging buffer(4 字节,host-visible + host-coherent,常驻映射)
		CreateBuffer(m_Device, m_PhysicalDevice, sizeof(uint32_t), vk::BufferUsageFlagBits::eTransferDst,
			vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent,
			m_PickStagingBuffer, m_PickStagingMemory);
		m_PickStagingMapped = m_PickStagingMemory.mapMemory(0, sizeof(uint32_t));

		// 5) 拾取管线:只属于 m_PickRenderPass(附件格式/合并规则与其他 pass 不兼容)
		PipelineSpe pickSpec;
		pickSpec.VertexShaderPath = "assets/spir_v/shader_pick.vert.spv";
		pickSpec.FragmentShaderPath = "assets/spir_v/shader_pick.frag.spv";
		pickSpec.Layout = BufferLayout{
			VertexAttribute(ShaderDataType::Float2, "m_Pos"),
			VertexAttribute(ShaderDataType::Float2, "m_UV"),
			VertexAttribute(ShaderDataType::Int, "m_EntityId"),
		};
		pickSpec.Cull = CullMode::None;          // 镜像缩放等也不应被裁掉
		pickSpec.SampleCount = 1;
		pickSpec.Blend = BlendMode::None;        // R32_UINT 颜色附件不支持混合
		pickSpec.DepthTest = false;
		pickSpec.DepthWrite = false;
		// Bindings 留空 → 默认绑定:只有 set 0 的相机 UBO(与场景共用同一份 viewProj)

		m_PickPipeline = CreateScope<VulkanPipeline>(pickSpec, *m_PickRenderPass);
		if (!m_PickPipeline->IsValid()) {
			VULCANITE_CORE_ERROR("GPU 拾取管线创建失败");
			m_PickPipeline.reset();
			return;
		}

		VULCANITE_CORE_INFO("Pick target created: {0}x{1} (R32_UINT)", m_ViewportExtent.width, m_ViewportExtent.height);
	}

	void VulkanContext::DestroyPickTarget() {
		m_PickStagingMapped = nullptr;
		m_PickStagingBuffer = vk::raii::Buffer{ nullptr };
		m_PickStagingMemory = vk::raii::DeviceMemory{ nullptr };
		m_PickPipeline.reset();
		m_PickFramebuffer = vk::raii::Framebuffer{ nullptr };
		m_PickRenderPass = vk::raii::RenderPass{ nullptr };
		m_PickView = vk::raii::ImageView{ nullptr };
		m_PickImage = vk::raii::Image{ nullptr };
		m_PickMemory = vk::raii::DeviceMemory{ nullptr };
	}

	uint32_t VulkanContext::PickPixel(uint32_t px, uint32_t py, const PickBatch& batch) {
		if (!m_PickPipeline || !m_PickPipeline->IsValid() || !*m_PickFramebuffer || m_PickStagingMapped == nullptr) {
			return 0;
		}
		if (batch.Vertices.empty() || batch.Indices.empty()) {
			return 0;
		}
		if (px >= m_ViewportExtent.width || py >= m_ViewportExtent.height) {
			return 0;
		}

		// 一次性提交:先等 GPU 空闲(上一帧可能还在用动态缓冲;也保证可安全覆写 staging)
		m_Device.waitIdle();

		// 把当前 viewProj(Renderer2D::BeginSence 经 SetUniBufferObject 设置的)写进本帧 UBO
		memcpy(m_UniformBuffersMapped[m_CurrentFrame], &m_UniBufferObject, sizeof(m_UniBufferObject));

		// 拾取几何追加到本帧动态缓冲的 arena(场景命令用的偏移都在它之前,不受影响;
		// DrawFrame 末尾会把本帧的 bytesUsed 归零)
		uint32_t vertexByteOffset = 0;
		uint32_t firstIndex = 0;
		if (!AppendDynamicGeometry(batch.Vertices.data(),
				static_cast<vk::DeviceSize>(batch.Vertices.size()) * sizeof(PickVertex),
				batch.Indices.data(),
				static_cast<vk::DeviceSize>(batch.Indices.size()) * sizeof(uint32_t),
				vertexByteOffset, firstIndex)) {
			VULCANITE_CORE_ERROR("GPU 拾取失败: 动态几何缓冲容量不足");
			return 0;
		}

		vk::raii::CommandBuffer cmd = BeginSingleTimeCommands(m_Device, m_CommandPool);

		// ---- ID pass ----
		vk::ClearValue pickClear = vk::ClearColorValue(std::array<uint32_t, 4>{ 0, 0, 0, 0 });
		vk::RenderPassBeginInfo rp{};
		rp.renderPass = *m_PickRenderPass;
		rp.framebuffer = *m_PickFramebuffer;
		rp.renderArea = vk::Rect2D{ vk::Offset2D{ 0, 0 }, m_ViewportExtent };
		rp.clearValueCount = 1;
		rp.pClearValues = &pickClear;
		cmd.beginRenderPass(rp, vk::SubpassContents::eInline);

		vk::Viewport viewport{ 0.0f, 0.0f,
			static_cast<float>(m_ViewportExtent.width), static_cast<float>(m_ViewportExtent.height), 0.0f, 1.0f };
		cmd.setViewport(0, viewport);
		cmd.setScissor(0, vk::Rect2D{ vk::Offset2D{ 0, 0 }, m_ViewportExtent });

		// 注意:VulkanPipeline::Bind() 用的是上下文“主命令缓冲”,这里直接绑我们的一次性 cmd
		cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, m_PickPipeline->GetPipelineHandle());
		m_PickPipeline->BindDescriptorSet(cmd, *m_DescriptorSets[m_CurrentFrame], 0);
		cmd.bindVertexBuffers(0, GetDynamicVertexBuffer(), static_cast<vk::DeviceSize>(vertexByteOffset));
		cmd.bindIndexBuffer(GetDynamicIndexBuffer(), 0, vk::IndexType::eUint32);
		cmd.drawIndexed(static_cast<uint32_t>(batch.Indices.size()), 1, firstIndex, 0, 0);

		cmd.endRenderPass();

		// ---- 让颜色附件写入对 transfer read 可见 ----
		vk::ImageMemoryBarrier barrier{};
		barrier.srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite;
		barrier.dstAccessMask = vk::AccessFlagBits::eTransferRead;
		barrier.oldLayout = vk::ImageLayout::eTransferSrcOptimal;
		barrier.newLayout = vk::ImageLayout::eTransferSrcOptimal;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = *m_PickImage;
		barrier.subresourceRange = { vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1 };
		cmd.pipelineBarrier(vk::PipelineStageFlagBits::eColorAttachmentOutput,
			vk::PipelineStageFlagBits::eTransfer, {}, {}, {}, barrier);

		// ---- 拷贝 1×1 像素 → staging ----
		vk::BufferImageCopy region{};
		region.bufferOffset = 0;
		region.bufferRowLength = 0;
		region.bufferImageHeight = 0;
		region.imageSubresource = { vk::ImageAspectFlagBits::eColor, 0, 0, 1 };
		region.imageOffset = vk::Offset3D{ static_cast<int32_t>(px), static_cast<int32_t>(py), 0 };
		region.imageExtent = vk::Extent3D{ 1, 1, 1 };
		cmd.copyImageToBuffer(*m_PickImage, vk::ImageLayout::eTransferSrcOptimal, *m_PickStagingBuffer, region);

		// ---- end + submit + waitIdle ----
		EndSingleTimeCommands(m_GraphicsQueue, std::move(cmd));

		// staging 是 host-coherent,直接读即可;0 = 没命中
		return *static_cast<const uint32_t*>(m_PickStagingMapped);
	}

	uint64_t VulkanContext::RegisterImGuiTexture(const Ref<Texture2D>& texture) {
		if (!texture || !texture->IsLoaded()) {
			VULCANITE_CORE_ERROR("RegisterImGuiTexture: texture is null or not loaded");
			return 0;
		}
		if (ImGui::GetCurrentContext() == nullptr) {
			VULCANITE_CORE_ERROR("RegisterImGuiTexture called before ImGui context exists: {0}", texture->GetPath());
			return 0;
		}

		// 图像的解码、上传、Vulkan image/view 的生命周期已经由 Texture2D::Create(path)
		// (实际类型 VulkanTexture2D)负责。这里只把它的 ImageView 注册成 ImGui 的
		// sampled-image 描述符集 —— 不再重复创建 image / staging buffer。
		const auto* vulkanTexture = dynamic_cast<const VulkanTexture2D*>(texture.get());
		if (vulkanTexture == nullptr) {
			VULCANITE_CORE_ERROR("RegisterImGuiTexture: texture is not a VulkanTexture2D: {0}", texture->GetPath());
			return 0;
		}

		VkDescriptorSet descriptorSet = ImGui_ImplVulkan_AddTexture(
			static_cast<VkImageView>(*vulkanTexture->GetImageView()),
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		if (descriptorSet == VK_NULL_HANDLE) {
			VULCANITE_CORE_ERROR("ImGui_ImplVulkan_AddTexture failed: {0}", texture->GetPath());
			return 0;
		}

		const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(descriptorSet));
		// 延长纹理生命周期到上下文析构之后(见 m_ImGuiTextures 声明处注释)
		m_ImGuiTextures.push_back(texture);
		VULCANITE_CORE_INFO("ImGui texture registered: {0} ({1}x{2}, id=0x{3:x})",
			texture->GetPath(), texture->GetWidth(), texture->GetHeight(), id);
		return id;
	}

	void VulkanContext::RecreateOffscreenTarget(vk::Extent2D extent) {
		// 销毁前必须等 GPU 空闲(上一帧可能还在用这张图像)
		if (*m_Device) {
			m_Device.waitIdle();
		}

		DestroyOffscreenTarget();
		m_ViewportExtent = extent;
		CreateOffscreenTarget();

		// 重新注册给 ImGui
		if (ImGui::GetCurrentContext() != nullptr && *m_ViewportView) {
			m_ViewportTextureId = ImGui_ImplVulkan_AddTexture(
				static_cast<VkImageView>(*m_ViewportView),
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}

		VULCANITE_CORE_INFO("Offscreen target recreated: {0}x{1}", extent.width, extent.height);
	}

	void VulkanContext::SetViewportSize(uint32_t width, uint32_t height) {
		if (!m_OffscreenEnabled || width == 0 || height == 0) {
			return;
		}

		width = std::clamp(width, 1u, 8192u);
		height = std::clamp(height, 1u, 8192u);

		if (width == m_ViewportExtent.width && height == m_ViewportExtent.height) {
			return;
		}

		RecreateOffscreenTarget(vk::Extent2D{ width, height });
	}

	void VulkanContext::RecreateSwapChain() {
		int width = 0, height = 0;
		glfwGetFramebufferSize(m_WindowHandle, &width, &height);
		while (width == 0 || height == 0) {
			glfwGetFramebufferSize(m_WindowHandle, &width, &height);
			glfwWaitEvents();
		}

		m_Device.waitIdle();

		CleanupSwapChain();
		CreateSwapChain();
		CreateImageViews();
		CreateFramebuffers();

		CreatePerImageSyncObjects();

		// 交换链图像数可能变化,ImGui 后端要同步(1.93 的接口)
		ImGui_ImplVulkan_SetMinImageCount(static_cast<uint32_t>(m_SwapChainImage.size()));

		VULCANITE_CORE_INFO("Swapchain recreated: {0}x{1}, images={2}", 
			m_SwapChainExtent.width, m_SwapChainExtent.height, m_SwapChainImage.size());
	}

	void VulkanContext::CreatePerImageSyncObjects() {
		m_RenderFinishedSemaphores.clear();
		m_ImagesFlight.clear();

		const size_t imageCount = m_SwapChainImage.size();

		// 每张交换链图像一个"渲染完成"信号量 + 一个"该图像是否还在用"的 fence 记录
		m_ImagesFlight.assign(imageCount, vk::Fence{});
		m_RenderFinishedSemaphores.reserve(imageCount);

		const vk::SemaphoreCreateInfo semaphoreInfo{};

		for (size_t i = 0; i < imageCount; i++) {
			m_RenderFinishedSemaphores.emplace_back(m_Device, semaphoreInfo);
			VULCANITE_CORE_ASSERT(*m_RenderFinishedSemaphores.back(), "failed to create image render finish semaphore!");
		}

		VULCANITE_CORE_INFO("Per-image sync objects recreated: {0} images", imageCount);
	}

	void VulkanContext::DestroyDynamicBuffers() {
		// 全部是 RAII 容器:清空即销毁(mapped 指针随 DeviceMemory 析构自动 unmap)
		m_DynamicVertexBuffers.clear();
		m_DynamicVertexMemory.clear();
		m_DynamicVertexMapped.clear();
		m_DynamicIndexBuffers.clear();
		m_DynamicIndexMemory.clear();
		m_DynamicIndexMapped.clear();
		m_DynamicIndexCounts.clear();
	}

	bool VulkanContext::AppendDynamicGeometry(const void* vertexData, vk::DeviceSize vertexBytes,
		const void* indexData, vk::DeviceSize indexBytes,
		uint32_t& outVertexByteOffset, uint32_t& outFirstIndex) {

		outVertexByteOffset = 0;
		outFirstIndex = 0;

		const size_t frame = static_cast<size_t>(m_CurrentFrame);
		if (frame >= m_DynamicVertexBytesUsed.size() || frame >= m_DynamicIndexCounts.size()) {
			return false;
		}

		// 追加位置 = 本帧已经写入的量(同一份缓冲被本帧所有绘制共用)
		const vk::DeviceSize usedVertexBytes = static_cast<vk::DeviceSize>(m_DynamicVertexBytesUsed[frame]);
		const vk::DeviceSize usedIndexBytes =
			static_cast<vk::DeviceSize>(m_DynamicIndexCounts[frame]) * sizeof(uint32_t);

		// 容量校验:超出则拒绝写入,避免越界覆写映射内存
		if (usedVertexBytes + vertexBytes > m_DynamicVertexCapacityBytes ||
			usedIndexBytes + indexBytes > m_DynamicIndexCapacityBytes) {
			VULCANITE_CORE_ERROR("Dynamic geometry exceeds capacity: vertex {0}+{1}/{2} bytes, index {3}+{4}/{5} bytes",
				usedVertexBytes, vertexBytes, m_DynamicVertexCapacityBytes,
				usedIndexBytes, indexBytes, m_DynamicIndexCapacityBytes);
			return false;
		}

		// host-coherent 内存:memcpy 后 GPU 立即可见,无需 vkFlushMappedMemoryRanges
		if (vertexData != nullptr && vertexBytes > 0) {
			memcpy(static_cast<char*>(m_DynamicVertexMapped[frame]) + usedVertexBytes,
				vertexData, static_cast<size_t>(vertexBytes));
		}
		if (indexData != nullptr && indexBytes > 0) {
			memcpy(static_cast<char*>(m_DynamicIndexMapped[frame]) + usedIndexBytes,
				indexData, static_cast<size_t>(indexBytes));
		}

		// 本批的起点:顶点缓冲的**字节**偏移 + 索引起点。
		// 用字节偏移而不是顶点序号,是因为不同布局的 stride 不同,顶点序号无法跨布局通用。
		outVertexByteOffset = m_DynamicVertexBytesUsed[frame];
		outFirstIndex = m_DynamicIndexCounts[frame];

		m_DynamicVertexBytesUsed[frame] += static_cast<uint32_t>(vertexBytes);
		m_DynamicIndexCounts[frame] += static_cast<uint32_t>(indexBytes / sizeof(uint32_t));
		return true;
	}

	void VulkanContext::PushDrawCommand(const DrawCommand& command) {
		m_DrawCommands.push_back(command);
	}

	void VulkanContext::ClearDrawCommands() {
		m_DrawCommands.clear();
	}

	const std::vector<DrawCommand>& VulkanContext::GetDrawCommands() const {
		return m_DrawCommands;
	}

	void VulkanContext::SetUniBufferObject(const UniformBufferObject& uniBufferObject) {
		m_UniBufferObject = uniBufferObject;
	}

	vk::Buffer VulkanContext::GetDynamicVertexBuffer() const {
		if (m_DynamicVertexBuffers.empty())
			return nullptr;
		return *m_DynamicVertexBuffers[static_cast<size_t>(m_CurrentFrame)];
	}

	vk::Buffer VulkanContext::GetDynamicIndexBuffer() const {
		if (m_DynamicIndexBuffers.empty())
			return nullptr;
		return *m_DynamicIndexBuffers[static_cast<size_t>(m_CurrentFrame)];
	}

	vk::CommandBuffer VulkanContext::GetCurrentCommandBuffer() const {
		return m_CurrentCommandBuffer;
	}

	// 材质 set 分配(从共享池里取)
	vk::raii::DescriptorSet VulkanContext::CreateMaterialDescriptorSet() {
		vk::DescriptorSetAllocateInfo info{};
		info.descriptorPool = *m_DescriptorPool;
		info.setSetLayouts(*m_MaterialDescriptorSetLayout);
		return std::move(m_Device.allocateDescriptorSets(info).front());
	}

	VKAPI_ATTR VkBool32 VKAPI_CALL VulkanContext::DebugCallback(
		VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
		VkDebugUtilsMessageTypeFlagsEXT messageType,
		const VkDebugUtilsMessengerCallbackDataEXT* pCallBackData,
		void* pUserData) {

		// 消息类型可能是多个标志的组合,逐个判断拼接成字符串
		std::string type;
		if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT)
			type += "General ";
		if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT)
			type += "Validation ";
		if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT)
			type += "Performance ";
		if (type.empty())
			type = "Unknown";

		// 按消息严重等级分发到对应日志级别
		switch (messageSeverity) {
			case VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT:
				VULCANITE_CORE_TRACE("[{0}] {1}", type, pCallBackData->pMessage);
				break;
			case VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:
				VULCANITE_CORE_INFO("[{0}] {1}", type, pCallBackData->pMessage);
				break;
			case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
				VULCANITE_CORE_WARN("[{0}] {1}", type, pCallBackData->pMessage);
				break;
			case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
				VULCANITE_CORE_ERROR("[{0}] {1}", type, pCallBackData->pMessage);
				break;
			default:
				VULCANITE_CORE_WARN("[{0}] Unknown severity: {1}", type, pCallBackData->pMessage);
				break;
		}

		return VK_FALSE;  // 返回 false,不终止应用(应用层自行决定是否崩溃)
	}

	void* VulkanContext::GetWindowHandle() const {
		return m_WindowHandle;
	}

	void VulkanContext::OnFrame() {
		DrawFrame();
	}

	void VulkanContext::UpdateUniformBuffer(uint32_t currentImage) {
		// UBO 内容(视图投影矩阵)由上层相机的 Begin 经 SetUniBufferObject 提供,
		// 这里只负责把它拷进当前帧的映射内存。顶点数据本身已是世界坐标。
		memcpy(m_UniformBuffersMapped[currentImage], &m_UniBufferObject, sizeof(m_UniBufferObject));
	}

	void VulkanContext::RecordCommandBuffer(vk::CommandBuffer commandBuffer, uint32_t imageIndex) {
		m_CurrentCommandBuffer = commandBuffer;

		vk::CommandBufferBeginInfo beginInfo{};

		commandBuffer.begin(beginInfo);

		// ===== 离屏路径:先把场景画进离屏纹理,主交换链 pass 只画 ImGui =====
		// ViewPort 窗口里用 ImGui::Image 采样这张纹理来显示场景。
		if (m_OffscreenEnabled && *m_ViewportRenderPass) {
			vk::ClearValue offscreenClear = vk::ClearColorValue(0.0f, 0.0f, 0.0f, 1.0f);
			vk::RenderPassBeginInfo offscreenInfo{};
			offscreenInfo.renderPass = *m_ViewportRenderPass;
			offscreenInfo.framebuffer = *m_ViewportFramebuffer;
			offscreenInfo.renderArea = vk::Rect2D{ vk::Offset2D{ 0, 0 }, m_ViewportExtent };
			offscreenInfo.clearValueCount = 1;
			offscreenInfo.pClearValues = &offscreenClear;
			commandBuffer.beginRenderPass(offscreenInfo, vk::SubpassContents::eInline);

			vk::Viewport offscreenViewport{};
			offscreenViewport.x = 0.0f;
			offscreenViewport.y = 0.0f;
			offscreenViewport.width = static_cast<float>(m_ViewportExtent.width);
			offscreenViewport.height = static_cast<float>(m_ViewportExtent.height);
			offscreenViewport.minDepth = 0.0f;
			offscreenViewport.maxDepth = 1.0f;
			commandBuffer.setViewport(0, offscreenViewport);

			vk::Rect2D offscreenScissor{};
			offscreenScissor.offset = vk::Offset2D{ 0, 0 };
			offscreenScissor.extent = m_ViewportExtent;
			commandBuffer.setScissor(0, offscreenScissor);

			RecordSceneCommands(commandBuffer);
			commandBuffer.endRenderPass();
		}

		vk::RenderPassBeginInfo renderPassInfo{};
		renderPassInfo.renderPass = *m_RenderPass;
		renderPassInfo.framebuffer = *m_SwapChainFramebuffers[imageIndex];
		renderPassInfo.renderArea.offset = vk::Offset2D{ 0, 0 };
		renderPassInfo.renderArea.extent = m_SwapChainExtent;

		vk::ClearValue clearColor = vk::ClearColorValue(0.0f, 0.0f, 0.0f, 1.0f);
		renderPassInfo.clearValueCount = 1;
		renderPassInfo.pClearValues = &clearColor;

		commandBuffer.beginRenderPass(renderPassInfo, vk::SubpassContents::eInline);

		vk::Viewport viewport{};
		viewport.x = 0.0f;
		viewport.y = 0.0f;
		viewport.width = static_cast<float>(m_SwapChainExtent.width);
		viewport.height = static_cast<float>(m_SwapChainExtent.height);
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;
		commandBuffer.setViewport(0, viewport);

		vk::Rect2D scissor{};
		scissor.offset = vk::Offset2D{ 0, 0 };
		scissor.extent = m_SwapChainExtent;
		commandBuffer.setScissor(0, scissor);

		// 场景绘制:离屏路径下场景已经在上面画进离屏纹理,主 pass 只画 ImGui
		if (!m_OffscreenEnabled) {
			RecordSceneCommands(commandBuffer);
		}

		if (ImGuiLayer* imgui = Application::Get().GetImGuiLayer()) {
			imgui->Render(commandBuffer);
		}

		commandBuffer.endRenderPass();

		commandBuffer.end();
	}

	void VulkanContext::RecordSceneCommands(vk::CommandBuffer commandBuffer) {
		// 索引缓冲整帧共用,绑一次即可(每条命令用 FirstIndex 指向自己的区间)
		const vk::Buffer ib = GetDynamicIndexBuffer();
		commandBuffer.bindIndexBuffer(ib, 0, vk::IndexType::eUint32);

		const vk::Buffer vb = GetDynamicVertexBuffer();

		// 逐条执行本帧的绘制命令 —— 命令自带管线,这就是"不同网格/不同布局用不同管线"的入口
		static int s_LoggedFrames = 0;
		const bool logThisFrame = s_LoggedFrames < 2;   // 只打前两帧:第 1 帧 + 稳态

		uint32_t drawnCommands = 0;
		uint32_t totalIndices = 0;
		std::string perCommandIndices;   // 日志用:每条命令画了多少索引

		for (const DrawCommand& command : m_DrawCommands) {
			if (command.Pipeline == nullptr || command.IndexCount == 0) {
				continue;
			}

			// 1) 绑定本条命令自己的管线
			command.Pipeline->Bind();

			// 2) 绑定本帧的相机 UBO 描述符集。
			//    需要具体类型才能拿到 pipeline layout —— 转型只发生在 Platform/Vulkan 内部,
			//    因为所有管线共用同一份布局定义,这份描述符集对它们都兼容。
			VulkanPipeline* vulkanPipeline = dynamic_cast<VulkanPipeline*>(command.Pipeline.get());
			VULCANITE_CORE_ASSERT(vulkanPipeline != nullptr, "DrawCommand 里的管线不是 Vulkan 实现!");
			if (vulkanPipeline == nullptr) {
				continue;
			}
			vulkanPipeline->BindDescriptorSet(commandBuffer, *m_DescriptorSets[m_CurrentFrame], 0);

			// 2.1) 材质 set(只在管线确实声明了 set 1 时才绑)
			if (vulkanPipeline->UsesMaterialSet()) {
				VulkanMaterial* vkMaterial = command.Material != nullptr
					? dynamic_cast<VulkanMaterial*>(command.Material.get())
					: nullptr;

				if (vkMaterial == nullptr || !*vkMaterial->GetDescriptorSet()) {
					VULCANITE_CORE_ERROR("绘制被跳过:管线需要材质 set 1,但命令没有有效材质(索引 {0} 个)",
						command.IndexCount);
					continue;
				}

				vulkanPipeline->BindDescriptorSet(commandBuffer, vkMaterial->GetDescriptorSet(), 1);
			}
			else if (command.Material != nullptr) {
				// 纯色/无材质管线:材质是多余的,忽略即可(不绑 set 1,避免 firstSet 越界)
				VULCANITE_CORE_WARN("绘制命令带了材质,但该管线没有 set 1,已忽略材质(索引 {0} 个)",
					command.IndexCount);
			}

			// 3) 顶点缓冲按本批的**字节偏移**绑定:不同布局(stride)因此可以共存于同一份缓冲
			vk::DeviceSize vertexByteOffset = command.VertexByteOffset;
			commandBuffer.bindVertexBuffers(0, vb, vertexByteOffset);

			// 4) 绘制:顶点偏移已经体现在缓冲绑定里,这里 vertexOffset 保持 0
			commandBuffer.drawIndexed(command.IndexCount, 1, command.FirstIndex, 0, 0);

			drawnCommands++;
			totalIndices += command.IndexCount;

			if (logThisFrame) {
				if (!perCommandIndices.empty()) perCommandIndices += ", ";
				perCommandIndices += std::to_string(command.IndexCount);
			}
		}

		if (logThisFrame) {
			s_LoggedFrames++;
			VULCANITE_CORE_INFO("Frame {0}: {1} draw command(s), {2} indices total [per command: {3}]",
				s_LoggedFrames, drawnCommands, totalIndices, perCommandIndices);
		}
	}

	void VulkanContext::DrawFrame() {
		auto finishFrame = [this]() {
			m_DrawCommands.clear();
			if (!m_DynamicVertexBytesUsed.empty()) {
				m_DynamicVertexBytesUsed[static_cast<size_t>(m_CurrentFrame)] = 0;
				m_DynamicIndexCounts[static_cast<size_t>(m_CurrentFrame)] = 0;
			}
			m_CurrentFrame = (m_CurrentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
		};

		const vk::Result waitRes = m_Device.waitForFences(*m_InFlightFences[m_CurrentFrame], VK_TRUE, UINT64_MAX);
		VULCANITE_CORE_ASSERT(waitRes == vk::Result::eSuccess, "wait for fences failed!");

		uint32_t imageIndex = 0;

		// ===== 1. 获取交换链图像(过期 → 重建,重试下一帧)=====
		try {
			const vk::ResultValue<uint32_t> acquire = m_SwapChain.acquireNextImage(UINT64_MAX,
				*m_ImageAvailableSemaphores[m_CurrentFrame], vk::Fence{});

			imageIndex = acquire.value;

			// eSuboptimalKHR 不算失败:照常画,下帧靠 present 的结果触发重建
			VULCANITE_CORE_ASSERT(acquire.result == vk::Result::eSuccess ||
				acquire.result == vk::Result::eSuboptimalKHR,
				"failed to acquire swap chain image!");
		}
		catch (const vk::OutOfDateKHRError&) {
			RecreateSwapChain();
			finishFrame();
			return;
		}

		UpdateUniformBuffer(m_CurrentFrame);

		// 若该图像仍被之前的帧占用,等待其完成
		if (m_ImagesFlight[imageIndex]) {
			(void)m_Device.waitForFences(m_ImagesFlight[imageIndex], VK_TRUE, UINT64_MAX);
		}
		m_ImagesFlight[imageIndex] = *m_InFlightFences[m_CurrentFrame];

		m_Device.resetFences(*m_InFlightFences[m_CurrentFrame]);

		m_CommandBuffers[m_CurrentFrame].reset();
		RecordCommandBuffer(*m_CommandBuffers[m_CurrentFrame], imageIndex);

		// ===== 2. 提交 =====
		vk::SubmitInfo submitInfo{};

		const vk::CommandBuffer currentCommandBuffer = *m_CommandBuffers[m_CurrentFrame];
		const std::array<vk::Semaphore, 1> waitSemaphores = { *m_ImageAvailableSemaphores[m_CurrentFrame] };
		const std::array<vk::PipelineStageFlags, 1> waitStages = { vk::PipelineStageFlagBits::eColorAttachmentOutput };
		const std::array<vk::Semaphore, 1> signalSemaphores = { *m_RenderFinishedSemaphores[imageIndex] };

		submitInfo.setWaitSemaphores(waitSemaphores);
		submitInfo.setWaitDstStageMask(waitStages);
		submitInfo.setCommandBuffers(currentCommandBuffer);
		submitInfo.setSignalSemaphores(signalSemaphores);

		m_GraphicsQueue.submit(submitInfo, *m_InFlightFences[m_CurrentFrame]);

		// ===== 3. 呈现(过期/次优 → 重建)=====
		vk::PresentInfoKHR presentInfo{};
		presentInfo.setWaitSemaphores(signalSemaphores);

		const std::array<vk::SwapchainKHR, 1> swapChains = { *m_SwapChain };
		presentInfo.setSwapchains(swapChains);
		presentInfo.setImageIndices(imageIndex);

		try {
			const vk::Result presentRes = m_PresentQueue.presentKHR(presentInfo);
			if (presentRes == vk::Result::eSuboptimalKHR ||
				presentRes == vk::Result::eErrorOutOfDateKHR) {
				RecreateSwapChain();
			}
			else {
				VULCANITE_CORE_ASSERT(presentRes == vk::Result::eSuccess,
					"failed to present swap chain image!");
			}
		}
		catch (const vk::OutOfDateKHRError&) {
			// 异常模式下 eErrorOutOfDateKHR 会走到这里
			RecreateSwapChain();
		}

		finishFrame();
	}

	VulkanContext* VulkanContext::Get() {
		return s_Instance;
	}
}
