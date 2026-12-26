#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <stb_image.h>

#include "Core/VulLog.h"
#include "Core/Assert.h"

#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

#include "WindowsWindow.h"

namespace {
	bool ImGuiWantsKeyboard() {
		return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard;
	}

	// 加载一组不同尺寸的窗口图标 PNG,一次性交给 GLFW。
	// GLFW 在 Windows 下会按系统大图标(SM_CXICON,任务栏/Alt+Tab 通常 32px)和
	// 小图标(SM_CXSMICON,标题栏通常 16px)的尺寸自动挑选最接近的一张;
	// 所以同时提供 16×16 与 32×32,任务栏用原生的 32×32 而不是把 16 放大,不会糊。
	// 返回是否至少加载成功一张。
	bool SetWindowIconFromRoot(GLFWwindow* window, const char* root) {
		if (window == nullptr || root == nullptr) {
			return false;
		}

		const char* files[] = { "vulcanite_icon.png", "vulcanite_icon_32.png" };

		std::vector<GLFWimage> images;
		std::vector<stbi_uc*> loadedPixels;

		for (const char* file : files) {
			const std::string path = std::string(root) + file;

			int width = 0, height = 0, channels = 0;
			stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
			if (pixels == nullptr) {
				continue;   // 该尺寸不存在时跳过(例如只有 16×16 也能工作)
			}

			images.push_back(GLFWimage{ width, height, pixels });
			loadedPixels.push_back(pixels);
		}

		if (!images.empty()) {
			glfwSetWindowIcon(window, static_cast<int>(images.size()), images.data());
		}

		// glfwSetWindowIcon 内部已拷贝像素,这里释放加载缓冲
		for (stbi_uc* pixels : loadedPixels) {
			stbi_image_free(pixels);
		}

		return !images.empty();
	}
}

namespace Vulcanite {
	static bool sGLFWInitialized = false;

	static void GLFWErrorCallback(int error, const char* description) {

		VULCANITE_CORE_ERROR("GLFW Error ({0}): {1}", error, description);
	}

	Window* Window::Create(const WindowProps& props) {
		return new WindowsWindow(props);
	}

	WindowsWindow::WindowsWindow(const WindowProps& props) {
		Init(props);
	}

	WindowsWindow::~WindowsWindow() {
		m_Context.reset();
		glfwDestroyWindow(m_Window);
	}

	void WindowsWindow::Init(const WindowProps& props) {
		m_Data.Width = props.Width;
		m_Data.Height = props.Height;
		m_Data.Title = props.Title;

		VULCANITE_CORE_INFO("Creating window {0} ({1} {2})", props.Title, props.Width, props.Height);

		if (!sGLFWInitialized) {

			// TODD: glfwTerminate on system shutdown
			int success = glfwInit();
			VULCANITE_CORE_ASSERT(success, "Cloud not initialize GLFW");
			glfwSetErrorCallback(GLFWErrorCallback);

			sGLFWInitialized = true;
		}

		m_Context = GraphicsContext::Create();
		m_Context->Init(static_cast<int>(props.Width), static_cast<int>(props.Height));
		m_Window = static_cast<GLFWwindow*>(m_Context->GetWindowHandle());
		//glfwMakeContextCurrent(m_Window); // this function make the window in current context
		//int status = gladLoadGLLoader((GLADloadproc)glfwGetProcAddress);
		glfwSetWindowTitle(m_Window, m_Data.Title.c_str());
		glfwSetWindowUserPointer(m_Window, &m_Data); // set some information of window to use later
		SetVSync(true);

		// 窗口图标(标题栏左上角 + 任务栏):优先相对 exe 工作目录的资源,
		// 找不到时再试仓库根目录的相对路径(方便从项目根目录直接启动时也能显示)。
		// 同时加载 16×16 与 32×32 两种尺寸。
		if (!SetWindowIconFromRoot(m_Window, "assets/textures/icons/") &&
			!SetWindowIconFromRoot(m_Window, "Vulcanite/assets/textures/icons/")) {
			VULCANITE_CORE_WARN("无法加载窗口图标: assets/textures/icons/vulcanite_icon.png");
		}

		// Set GLFW callbacks
		glfwSetWindowSizeCallback(m_Window, [](GLFWwindow* window, int width, int height) {
			// get the information about this window
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			data.Width = width;
			data.Height = height;

			WindowResizeEvent event(width, height);
			//	using this function point, call Event.this funtion point binded by 
			//	Window::SetEventCallback(const EventCallbackFn& callback)
			data.EventCallback(event);
		});

		glfwSetWindowCloseCallback(m_Window, [](GLFWwindow* window) {
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			WindowCloseEvent event;
			data.EventCallback(event);
		});

		glfwSetKeyCallback(m_Window, [](GLFWwindow* window, int key, int scancode, int action, int mods) {
			ImGui_ImplGlfw_KeyCallback(window, key, scancode, action, mods);

			if (ImGuiWantsKeyboard()) {
				return;
			}

			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			switch (action) {

				case GLFW_PRESS:
				{
					KeyPressedEvent event(key, 0);
					data.EventCallback(event);
					break;
				}
				case GLFW_RELEASE:
				{
					KeyReleasedEvent event(key);
					data.EventCallback(event);
					break;
				}
				case GLFW_REPEAT:
				{
					KeyPressedEvent event(key, 1);
					data.EventCallback(event);
					break;
				}
			}
		});

		glfwSetCharCallback(m_Window, [](GLFWwindow* window, unsigned int character) {
			ImGui_ImplGlfw_CharCallback(window, character);

			if (ImGuiWantsKeyboard()) {
				return;
			}

			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			KeyTypedEvent event(character);
			data.EventCallback(event);
		});

		glfwSetMouseButtonCallback(m_Window, [](GLFWwindow* window, int button, int	action, int mods) {
			ImGui_ImplGlfw_MouseButtonCallback(window, button, action, mods);

			// 注意:ViewPort 是 ImGui 窗口,WantCaptureMouse 为 true;
			// 若在这里 return,中键拖拽平移相机永远收不到按下/松开事件。
			// 鼠标按键事件始终派发给引擎层,由各层自己根据 ViewPortHovered 等状态决定是否处理
			// (ImGui 也照常通过上面的回调收到输入)。
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			switch (action) {

				case GLFW_PRESS:
				{
					MouseButtonPressedEvent event(button);
					data.EventCallback(event);
					break;
				}
				case GLFW_RELEASE:
				{
					MouseButtonReleasedEvent event(button);
					data.EventCallback(event);
					break;
				}
			}
		});

		glfwSetScrollCallback(m_Window, [](GLFWwindow* window, double xOffset, double yOffset) {\
			ImGui_ImplGlfw_ScrollCallback(window, xOffset, yOffset);

			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			MouseScrolledEvent event((float)xOffset, (float)yOffset);
			data.EventCallback(event);
		});

		glfwSetCursorPosCallback(m_Window, [](GLFWwindow* window, double xPos, double yPos) {
			ImGui_ImplGlfw_CursorPosCallback(window, xPos, yPos);

			// 同样不在 ImGui 捕获鼠标时丢弃:相机中键拖拽平移需要 MouseMovedEvent
			// (各层通过 ViewPortHovered / IsPanning 过滤,只在需要时使用)
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			MouseMovedEvent event((float)xPos, (float)yPos);
			data.EventCallback(event);
		});
	}

	void WindowsWindow::Shutdown() {

		glfwDestroyWindow(m_Window);
	}

	void WindowsWindow::OnUpdate() {
		// this function will process events in queue
		glfwPollEvents();
		// Vulkan 的渲染 + 呈现走上下文接口(内部 vkQueuePresentKHR)
		m_Context->OnFrame();
	}

	void WindowsWindow::SetVSync(bool enable) {
		// Vulkan 的垂直同步由交换链的 present mode 控制(FIFO = 开, IMMEDIATE = 关),
		// 不由 glfwSwapInterval 控制(那是 OpenGL 专属, Vulkan 无 GL 上下文会报错)
		m_Data.VSync = enable;
	}

	bool WindowsWindow::IsVSync() const {

		return m_Data.VSync;
	}

	void WindowsWindow::SetCursorCaptured(bool captured) {
		if (m_CursorCaptured == captured || m_Window == nullptr) {
			return;
		}

		if (captured) {
			// 记录光标在窗口内容区的位置,然后隐藏并锁定光标(GLFW_CURSOR_DISABLED):
			// 拖拽期间光标不会移出窗口,鼠标移动以虚拟光标位移的形式继续上报,
			// ImGui 后端也会因为光标处于 DISABLED 模式而不会覆盖这个设置。
			glfwGetCursorPos(m_Window, &m_SavedCursorX, &m_SavedCursorY);
			glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
		}
		else {
			// 恢复显示光标,并回到按下中键时记录的位置
			glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
			glfwSetCursorPos(m_Window, m_SavedCursorX, m_SavedCursorY);
		}

		m_CursorCaptured = captured;
	}
}