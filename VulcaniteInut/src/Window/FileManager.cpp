#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

#include <imgui.h>

#include "Application.h"
#include "Core/PathUtils.h"
#include "Core/VulLog.h"
#include "Renderer/GraphicsContext.h"
#include "Window/EditorDragDrop.h"
#include "Window/FileManager.h"

namespace {
	// 项目内路径字符串统一为 UTF-8;与 std::filesystem::path 互转统一走 Core/PathUtils.h,
	// 避免 Windows 下按系统 ACP(GBK)解释中文路径导致乱码或异常。
	using Vulcanite::PathFromUtf8;
	using Vulcanite::PathToUtf8;

	// FileManager 中允许显示的资源类型:扩展名(全部小写,含点)→ 文件行左侧图标类别。
	// 以后要新增可浏览的资源类型(模型、字体等)只需往这个清单里加扩展名并指定图标;
	// 扫描/目录树绘制逻辑不需要改。比较时统一转小写,所以 .PNG / .VUCS 也匹配。
	struct VisibleAssetExtension {
		std::string_view Extension;
		FileIconKind Icon;
	};

	constexpr VisibleAssetExtension kVisibleAssetExtensions[] = {
		// 场景
		{ ".vucs", FileIconKind::Scene },
		// 图片
		{ ".png",  FileIconKind::Image },
		{ ".jpg",  FileIconKind::Image },
		{ ".jpeg", FileIconKind::Image },
		{ ".bmp",  FileIconKind::Image },
		{ ".tga",  FileIconKind::Image },
		{ ".gif",  FileIconKind::Image },
		{ ".webp", FileIconKind::Image },
		// 音频
		{ ".wav",  FileIconKind::Audio },
		{ ".mp3",  FileIconKind::Audio },
		{ ".ogg",  FileIconKind::Audio },
		{ ".flac", FileIconKind::Audio },
	};

	// 返回匹配的扩展名条目(同时决定文件图标);不允许显示的文件返回 nullptr。
	const VisibleAssetExtension* FindVisibleAssetExtension(const std::filesystem::path& path) {
		std::string extension = PathToUtf8(path.extension());
		std::transform(extension.begin(), extension.end(), extension.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });

		for (const VisibleAssetExtension& allowed : kVisibleAssetExtensions) {
			if (extension == allowed.Extension) {
				return &allowed;
			}
		}
		return nullptr;
	}

	std::string ToLowerAscii(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	std::string TrimAsciiWhitespace(const std::string& text) {
		std::size_t begin = 0;
		while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) {
			++begin;
		}
		std::size_t end = text.size();
		while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
			--end;
		}
		return text.substr(begin, end - begin);
	}

	// 校验并规范化输入的场景名:允许用户省略或带上 .vucs 扩展名。
	bool ValidateSceneName(const std::string& rawName, std::string& normalized, std::string& error) {
		std::string name = TrimAsciiWhitespace(rawName);
		if (name.size() >= 5 && ToLowerAscii(name.substr(name.size() - 5)) == ".vucs") {
			name = TrimAsciiWhitespace(name.substr(0, name.size() - 5));
		}
		if (name.empty()) {
			error = "场景名称不能为空";
			return false;
		}

		static constexpr std::string_view kIllegalCharacters = "<>:\"/\\|?*";
		for (const unsigned char c : name) {
			if (c < 0x20 || c == 0x7f
				|| kIllegalCharacters.find(static_cast<char>(c)) != std::string_view::npos) {
				error = "场景名称不能包含 < > : \" / \\ | ? * 或控制字符";
				return false;
			}
		}
		if (name.back() == '.') {
			error = "场景名称不能以点号结尾";
			return false;
		}

		// Windows 保留设备名(CON / NUL / COM1 ...)不能作为文件名。
		const std::string stem = ToLowerAscii(name.substr(0, name.find('.')));
		bool reserved = (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul");
		if (!reserved && stem.size() == 4
			&& (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0)
			&& stem[3] >= '1' && stem[3] <= '9') {
			reserved = true;
		}
		if (reserved) {
			error = "场景名称是 Windows 保留名称,请换一个";
			return false;
		}

		normalized = name;
		return true;
	}

	std::string NormalizePathForCompare(const std::string& pathText) {
		if (pathText.empty()) {
			return {};
		}
		try {
			std::error_code ec;
			std::filesystem::path path = std::filesystem::absolute(PathFromUtf8(pathText), ec);
			if (ec) {
				path = PathFromUtf8(pathText);
			}
			const std::u8string utf8 = path.lexically_normal().generic_u8string();
			return ToLowerAscii(std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size()));
		} catch (const std::exception&) {
			return ToLowerAscii(pathText);   // 非法路径编码:退化为原始字符串比较,不抛异常
		}
	}

	// node 是 target 本身或其祖先目录 → 新建场景后需要把该 node 展开。
	bool IsSameOrAncestorDirectory(const std::string& directory, const std::string& target) {
		std::string dir = NormalizePathForCompare(directory);
		const std::string sub = NormalizePathForCompare(target);
		if (dir.empty() || sub.empty()) {
			return false;
		}
		if (dir.back() != '/') {
			dir.push_back('/');
		}
		return sub == dir.substr(0, dir.size() - 1) || sub.compare(0, dir.size(), dir) == 0;
	}
}

FileManagerWindow::FileManagerWindow(const std::string& workDir,
	CreateSceneAction onCreateScene, OpenSceneAction onOpenScene, DeleteSceneAction onDeleteScene,
	const std::string& name, uint32_t width, uint32_t height)
	: EditorWindow(name, width, height) {
	m_OnCreateScene = std::move(onCreateScene);
	m_OnOpenScene = std::move(onOpenScene);
	m_OnDeleteScene = std::move(onDeleteScene);

	if (workDir.empty()) {
		std::error_code ec;
		m_RootPath = std::filesystem::current_path(ec);
		m_WorkDir = ec ? std::string() : PathToUtf8(m_RootPath);
	} else {
		m_RootPath = PathFromUtf8(workDir);
		m_WorkDir = workDir;
	}

	RefreshFileTree();

	// 文件夹图标:Texture2D 负责 PNG 解码/上传/持有,VulkanContext 只做 ImGui 纹理注册
	m_FolderIconTexture = Vulcanite::Texture2D::Create("assets/textures/icons/folder.png");
	if (m_FolderIconTexture == nullptr || !m_FolderIconTexture->IsLoaded()) {
		VULCANITE_CORE_ERROR("FileManager: failed to load folder icon: assets/textures/icons/folder.png");
	} else if (Vulcanite::GraphicsContext* context =
		Vulcanite::Application::Get().GetWindow().GetGraphicsContext()) {
		m_FolderIconTextureId = context->RegisterImGuiTexture(m_FolderIconTexture);
	}

	// 文件类型图标:场景 / 图片 / 音频各一张(都由 Aseprite 绘制),加载后注册给 ImGui
	const struct {
		FileIconKind Kind;
		const char* Path;
	} fileIcons[] = {
		{ FileIconKind::Scene, "assets/textures/icons/file_scene.png" },
		{ FileIconKind::Image, "assets/textures/icons/file_image.png" },
		{ FileIconKind::Audio, "assets/textures/icons/file_audio.png" },
	};

	Vulcanite::GraphicsContext* context = Vulcanite::Application::Get().GetWindow().GetGraphicsContext();
	for (const auto& fileIcon : fileIcons) {
		const std::size_t index = static_cast<std::size_t>(fileIcon.Kind);
		auto& texture = m_FileIconTextures[index];
		texture = Vulcanite::Texture2D::Create(fileIcon.Path);
		if (texture == nullptr || !texture->IsLoaded()) {
			VULCANITE_CORE_ERROR("FileManager: failed to load file icon: {0}", fileIcon.Path);
			continue;
		}
		if (context != nullptr) {
			m_FileIconTextureIds[index] = context->RegisterImGuiTexture(texture);
		}
	}
}

FileManagerWindow::~FileManagerWindow() {

}

void FileManagerWindow::RefreshFileTree() {
	m_RootNodes.clear();
	m_ErrorMessage.clear();

	if (m_RootPath.empty()) {
		m_ErrorMessage = "无法获取工作路径";
		return;
	}

	std::error_code ec;
	if (!std::filesystem::exists(m_RootPath, ec) || ec) {
		m_ErrorMessage = "工作路径不存在: " + m_WorkDir;
		return;
	}
	if (!std::filesystem::is_directory(m_RootPath, ec) || ec) {
		m_ErrorMessage = "工作路径不是文件夹: " + m_WorkDir;
		return;
	}

	BuildFileTree(m_RootPath, m_RootNodes, 0);
}

void FileManagerWindow::BuildFileTree(const std::filesystem::path& dir, std::vector<FileNode>& outNodes, int depth) const {
	if (depth > 32) {
		return;   // 防止异常目录结构/链接造成无限递归
	}

	std::error_code ec;
	std::filesystem::directory_iterator it(
		dir, std::filesystem::directory_options::skip_permission_denied, ec);
	if (ec) {
		return;
	}

	const std::filesystem::directory_iterator end;
	while (it != end) {
		const std::filesystem::directory_entry& entry = *it;
		std::error_code statusEc;

		// 跳过符号链接/目录联接,避免循环和扫描到工作区之外
		const bool isSymlink = entry.is_symlink(statusEc);
		if (!statusEc && !isSymlink) {
			const bool isDirectory = entry.is_directory(statusEc);
			const VisibleAssetExtension* visibleAsset = nullptr;
			if (!statusEc && !isDirectory) {
				visibleAsset = FindVisibleAssetExtension(entry.path());
			}

			// 文件夹全部保留;文件只保留允许的资源类型(场景/图片/音频,见 kVisibleAssetExtensions)
			if (!statusEc && (isDirectory || visibleAsset != nullptr)) {
				FileNode node;
				node.Name = PathToUtf8(entry.path().filename());
				node.Path = PathToUtf8(entry.path());
				node.IsDirectory = isDirectory;
				node.IconKind = visibleAsset != nullptr ? visibleAsset->Icon : FileIconKind::None;

				if (isDirectory) {
					BuildFileTree(entry.path(), node.Children, depth + 1);
				}
				outNodes.push_back(std::move(node));
			}
		}

		it.increment(ec);
		if (ec) {
			break;
		}
	}

	// 文件夹在前,同类按名称排序
	std::sort(outNodes.begin(), outNodes.end(), [](const FileNode& a, const FileNode& b) {
		if (a.IsDirectory != b.IsDirectory) {
			return a.IsDirectory;
		}
		return a.Name < b.Name;
	});
}

std::string FileManagerWindow::ResolveNodePath(const std::string& path) const {
	const std::string target = NormalizePathForCompare(path);
	if (target.empty()) {
		return {};
	}

	std::vector<const FileNode*> pending;
	pending.reserve(m_RootNodes.size());
	for (const FileNode& node : m_RootNodes) {
		pending.push_back(&node);
	}
	while (!pending.empty()) {
		const FileNode* node = pending.back();
		pending.pop_back();
		if (NormalizePathForCompare(node->Path) == target) {
			return node->Path;
		}
		for (const FileNode& child : node->Children) {
			pending.push_back(&child);
		}
	}
	return {};
}

std::vector<std::string> FileManagerWindow::GetExpandedFolders() const {
	std::vector<std::string> folders;
	folders.reserve(m_ExpandedFolders.size());
	for (const auto& entry : m_ExpandedFolders) {
		folders.push_back(entry.second);
	}
	return folders;
}

void FileManagerWindow::RestoreExpandedFolders(const std::vector<std::string>& folderPaths) {
	m_ExpandedFolders.clear();
	for (const std::string& folderPath : folderPaths) {
		if (folderPath.empty()) {
			continue;
		}
		std::error_code ec;
		if (!std::filesystem::is_directory(PathFromUtf8(folderPath), ec) || ec) {
			continue;   // 场景/目录已不存在:直接忽略,不影响其余恢复项
		}
		m_ExpandedFolders[NormalizePathForCompare(folderPath)] = folderPath;
	}
}

void FileManagerWindow::RestoreSelectedPath(const std::string& path) {
	m_SelectedPath = ResolveNodePath(path);
}

void FileManagerWindow::DrawTreeIcon(uint64_t textureId) {
	if (textureId == 0) {
		return;
	}

	// 紧跟在 TreeNodeEx 之后调用:TreeNodeEx 的 item rect 从缩进后的行起点开始,
	// 标签起点 = rect.x + GetTreeNodeToLabelSpacing();标签前 5 个空格留给这张 16×16 图标。
	const ImVec2 itemMin = ImGui::GetItemRectMin();
	const ImVec2 itemSize = ImGui::GetItemRectSize();
	const float iconSize = 16.0f;
	const float labelStartX = itemMin.x + ImGui::GetTreeNodeToLabelSpacing();
	const ImVec2 iconMin(labelStartX + 1.0f, itemMin.y + (itemSize.y - iconSize) * 0.5f);
	ImGui::GetWindowDrawList()->AddImage(
		static_cast<ImTextureID>(textureId), iconMin,
		ImVec2(iconMin.x + iconSize, iconMin.y + iconSize));
}

void FileManagerWindow::DrawFileNode(const FileNode& node) {
	// 不同目录下可能有同名文件,用完整路径做 PushID 保证 TreeNode ID 唯一
	ImGui::PushID(node.Path.c_str());

	const bool selected = (m_SelectedPath == node.Path);

	if (node.IsDirectory) {
		// 展开状态由 m_ExpandedFolders 显式控制(启动时从上次会话恢复):
		// 默认只看工作路径第一层;用户点击箭头或会话恢复后才递归绘制子节点。
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (selected) {
			flags |= ImGuiTreeNodeFlags_Selected;
		}
		// 新建场景后展开其父目录以及该目录的所有祖先,让新文件出现在列表里。
		const std::string folderKey = NormalizePathForCompare(node.Path);
		const bool revealFolder = !m_RevealDirectory.empty()
			&& IsSameOrAncestorDirectory(node.Path, m_RevealDirectory);
		const bool expanded = revealFolder || m_ExpandedFolders.find(folderKey) != m_ExpandedFolders.end();
		ImGui::SetNextItemOpen(expanded, ImGuiCond_Always);

		// 标签前留 5 个空格给图标;箭头由 TreeNodeEx 自动绘制。
		const ImVec2 cursorBeforeNode = ImGui::GetCursorScreenPos();
		const bool open = ImGui::TreeNodeEx("##folder", flags, "     %s", node.Name.c_str());
		// TreeNodeEx 在窗口被裁剪(SkipItems)时会直接返回 false 且不推进光标;此时
		// LastItemData 还是上一个控件的状态,不能拿来判断本节点的开合切换。
		const bool nodeSubmitted = ImGui::GetCursorScreenPos().y != cursorBeforeNode.y;

		// 新建场景后的自动展开要写回显式状态,下一帧 m_RevealDirectory 清空后仍保持展开。
		if (revealFolder) {
			m_ExpandedFolders[folderKey] = node.Path;
		}
		// 只在用户真正切换了节点开合状态时更新;被滚动/裁剪隐藏的节点保留原有展开状态。
		if (nodeSubmitted && ImGui::IsItemToggledOpen()) {
			if (open) {
				m_ExpandedFolders[folderKey] = node.Path;
			} else {
				m_ExpandedFolders.erase(folderKey);
			}
		}

		// 图标画在标签文字前的空格区域里(16×16 Aseprite 单色纹理)
		DrawTreeIcon(m_FolderIconTextureId);

		if (ImGui::IsItemClicked()) {
			m_SelectedPath = node.Path;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", node.Path.c_str());
		}
		if (ImGui::BeginPopupContextItem("##folder_context")) {
			if (ImGui::MenuItem("新建场景")) {
				RequestCreateScene(node.Path);
			}
			ImGui::EndPopup();
		}

		if (open) {
			for (const FileNode& child : node.Children) {
				DrawFileNode(child);
			}
			ImGui::TreePop();
		}
	} else {
		const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen
			| ImGuiTreeNodeFlags_SpanAvailWidth
			| (selected ? ImGuiTreeNodeFlags_Selected : ImGuiTreeNodeFlags_None);

		// 按文件扩展名的类别画左侧图标:场景 / 图片 / 音频各一张 16×16 纹理
		const uint64_t iconTexture = m_FileIconTextureIds[static_cast<std::size_t>(node.IconKind)];
		ImGui::TreeNodeEx("##file", flags, iconTexture != 0 ? "     %s" : "%s", node.Name.c_str());
		DrawTreeIcon(iconTexture);

		const bool doubleClicked = ImGui::IsItemClicked() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		if (ImGui::IsItemClicked()) {
			m_SelectedPath = node.Path;
			if (doubleClicked && node.IconKind == FileIconKind::Scene) {
				OpenSceneFromFile(node.Path);   // 双击场景文件:打开为新标签,已打开则切到已有标签
			}
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", node.Path.c_str());
		}

		// .vucs 场景文件:右键可打开 / 在同目录新建 / 删除;也可拖到 Viewport 加载。
		if (node.IconKind == FileIconKind::Scene) {
			if (ImGui::BeginPopupContextItem("##scene_file_context")) {
				if (ImGui::MenuItem("打开场景")) {
					OpenSceneFromFile(node.Path);
				}
				if (ImGui::MenuItem("新建场景")) {
					RequestCreateScene(PathToUtf8(PathFromUtf8(node.Path).parent_path()));
				}
				ImGui::Separator();
				if (ImGui::MenuItem("删除场景")) {
					RequestDeleteScene(node.Path);
				}
				ImGui::EndPopup();
			}

			if (ImGui::BeginDragDropSource()) {
				// 连末尾 '\0' 一起作为 payload,接收方可直接按 C 字符串构造 std::string
				ImGui::SetDragDropPayload(EditorDragDrop::kSceneFilePayload,
					node.Path.c_str(), node.Path.size() + 1);
				ImGui::Text("加载场景: %s", node.Name.c_str());
				ImGui::EndDragDropSource();
			}
		} else if (node.IconKind == FileIconKind::Image) {
			// 图片资源可拖到 Sprite2DNode 的 Texture 2D 区域设置纹理。
			if (ImGui::BeginDragDropSource()) {
				ImGui::SetDragDropPayload(EditorDragDrop::kImageFilePayload,
					node.Path.c_str(), node.Path.size() + 1);
				ImGui::Text("设置精灵纹理: %s", node.Name.c_str());
				ImGui::EndDragDropSource();
			}
		}
	}

	ImGui::PopID();
}

void FileManagerWindow::OpenSceneFromFile(const std::string& path) {
	m_SelectedPath = path;
	const std::string displayName = PathToUtf8(PathFromUtf8(path).filename());
	if (!m_OnOpenScene) {
		m_StatusMessage = "未设置打开场景的回调";
		m_StatusIsError = true;
		return;
	}
	if (m_OnOpenScene(path)) {
		m_StatusMessage = "已打开场景: " + displayName;
		m_StatusIsError = false;
	} else {
		m_StatusMessage = "打开场景失败: " + displayName;
		m_StatusIsError = true;
	}
}

void FileManagerWindow::RequestCreateScene(const std::string& directory) {
	m_NewSceneDirectory = directory;
	std::snprintf(m_NewSceneName, sizeof(m_NewSceneName), "%s", "NewScene");
	m_NewSceneError.clear();
	FocusNewSceneNameInput();
	m_RequestNewScenePopup = true;
	m_StatusMessage.clear();
	m_StatusIsError = false;
}

void FileManagerWindow::FocusNewSceneNameInput() {
	m_FocusNewSceneInput = true;
	// AutoSelectAll 要覆盖“发起键盘聚焦”和“真正激活”两帧:SetKeyboardFocusHere
	// 通过导航请求在下一帧才把输入框激活,只在一帧传 AutoSelectAll 会选不中旧文字。
	m_NewSceneSelectAllFrames = 2;
}

void FileManagerWindow::RequestDeleteScene(const std::string& path) {
	m_PendingDeletePath = path;
	m_DeleteSceneError.clear();
	m_RequestDeletePopup = true;
	m_StatusMessage.clear();
	m_StatusIsError = false;
}

void FileManagerWindow::DrawNewScenePopup() {
	if (m_RequestNewScenePopup) {
		m_RequestNewScenePopup = false;
		ImGui::OpenPopup("新建场景##filemanager_new_scene");
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal("新建场景##filemanager_new_scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	ImGui::TextUnformatted("在以下文件夹中创建一个空的 .vucs 场景:");
	ImGui::TextWrapped("%s", m_NewSceneDirectory.c_str());
	ImGui::Separator();

	ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue;
	if (m_NewSceneSelectAllFrames > 0) {
		inputFlags |= ImGuiInputTextFlags_AutoSelectAll;
	}
	if (m_FocusNewSceneInput) {
		ImGui::SetKeyboardFocusHere();
		m_FocusNewSceneInput = false;
	}
	ImGui::SetNextItemWidth(360.0f);
	const bool submitted = ImGui::InputText("场景名称", m_NewSceneName, sizeof(m_NewSceneName), inputFlags);
	if (m_NewSceneSelectAllFrames > 0) {
		--m_NewSceneSelectAllFrames;
	}
	ImGui::TextDisabled("扩展名 .vucs 会自动补全");
	if (!m_NewSceneError.empty()) {
		ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 420.0f);
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", m_NewSceneError.c_str());
		ImGui::PopTextWrapPos();
	}
	ImGui::Separator();

	const bool createClicked = ImGui::Button("创建", ImVec2(120.0f, 0.0f));
	ImGui::SameLine();
	const bool cancelClicked = ImGui::Button("取消", ImVec2(120.0f, 0.0f));

	if (createClicked || submitted) {
		std::string normalizedName;
		std::string validationError;
		if (!ValidateSceneName(m_NewSceneName, normalizedName, validationError)) {
			m_NewSceneError = validationError;
			FocusNewSceneNameInput();   // 报错后重新聚焦并全选,方便直接改名重试
		} else if (!m_OnCreateScene) {
			m_NewSceneError = "未设置创建场景的回调";
			FocusNewSceneNameInput();
		} else {
			std::string outPath;
			std::string actionError;
			if (m_OnCreateScene(m_NewSceneDirectory, normalizedName, outPath, actionError)) {
				m_NewSceneError.clear();
				m_FocusNewSceneInput = false;
				m_NewSceneSelectAllFrames = 0;
				m_RevealDirectory = PathToUtf8(PathFromUtf8(outPath).parent_path());
				RefreshFileTree();
				m_SelectedPath = outPath;
				m_StatusMessage = "已创建场景: " + normalizedName + ".vucs";
				m_StatusIsError = false;
				ImGui::CloseCurrentPopup();
			} else {
				m_NewSceneError = actionError.empty() ? "创建场景失败" : actionError;
				FocusNewSceneNameInput();
			}
		}
	}

	if (cancelClicked) {
		m_NewSceneError.clear();
		m_FocusNewSceneInput = false;
		m_NewSceneSelectAllFrames = 0;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void FileManagerWindow::DrawDeleteScenePopup() {
	if (m_RequestDeletePopup) {
		m_RequestDeletePopup = false;
		ImGui::OpenPopup("删除场景##filemanager_delete_scene");
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal("删除场景##filemanager_delete_scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	ImGui::TextUnformatted("确定要删除以下场景文件吗?");
	ImGui::TextWrapped("%s", m_PendingDeletePath.c_str());
	ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.35f, 1.0f), "删除后无法恢复。");
	ImGui::TextDisabled("已打开且存在未保存修改的场景会拒绝删除。");
	if (!m_DeleteSceneError.empty()) {
		ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 420.0f);
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", m_DeleteSceneError.c_str());
		ImGui::PopTextWrapPos();
	}
	ImGui::Separator();

	const bool deleteClicked = ImGui::Button("删除", ImVec2(120.0f, 0.0f));
	ImGui::SameLine();
	const bool cancelClicked = ImGui::Button("取消", ImVec2(120.0f, 0.0f));

	if (deleteClicked) {
		if (m_PendingDeletePath.empty()) {
			m_DeleteSceneError = "没有待删除的场景文件";
		} else if (!m_OnDeleteScene) {
			m_DeleteSceneError = "未设置删除场景的回调";
		} else {
			const std::string deletedPath = m_PendingDeletePath;
			std::string actionError;
			if (m_OnDeleteScene(deletedPath, actionError)) {
				m_DeleteSceneError.clear();
				m_PendingDeletePath.clear();
				if (m_SelectedPath == deletedPath) {
					m_SelectedPath.clear();
				}
				RefreshFileTree();
				m_StatusMessage = "已删除场景: " + PathToUtf8(PathFromUtf8(deletedPath).filename());
				m_StatusIsError = false;
				ImGui::CloseCurrentPopup();
			} else {
				m_DeleteSceneError = actionError.empty() ? "删除场景失败" : actionError;
			}
		}
	}

	if (cancelClicked) {
		m_DeleteSceneError.clear();
		m_PendingDeletePath.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void FileManagerWindow::DrawWindowList() {
	// BeginWindow() 返回 false 时窗口被折叠/关闭:仍然要配对 End() 并直接返回。
	if (!BeginWindow()) {
		ImGui::End();
		return;
	}

	if (ImGui::Button("刷新")) {
		RefreshFileTree();
	}
	ImGui::SameLine();
	ImGui::TextUnformatted("工作路径:");
	ImGui::TextWrapped("%s", m_WorkDir.empty() ? "(无法获取)" : m_WorkDir.c_str());
	if (!m_StatusMessage.empty()) {
		const ImVec4 statusColor = m_StatusIsError ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f)
			: ImVec4(0.55f, 0.85f, 0.55f, 1.0f);
		ImGui::TextColored(statusColor, "%s", m_StatusMessage.c_str());
	}
	ImGui::TextDisabled("仅显示场景 / 图片 / 音频资源");
	ImGui::Separator();

	if (!m_ErrorMessage.empty()) {
		ImGui::TextWrapped("%s", m_ErrorMessage.c_str());
	} else {
		ImGui::BeginChild("##file_tree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
		if (m_RootNodes.empty()) {
			ImGui::TextDisabled("(空文件夹)");
		} else {
			for (const FileNode& node : m_RootNodes) {
				DrawFileNode(node);
			}
		}

		// 空白区域右键:在工作路径根目录下新建场景。文件树非空时避开条目,
		// 避免和文件夹 / 场景文件自己的右键菜单重叠。
		const ImGuiPopupFlags popupFlags = ImGuiPopupFlags_MouseButtonRight
			| (m_RootNodes.empty() ? ImGuiPopupFlags_None : ImGuiPopupFlags_NoOpenOverItems);
		if (ImGui::BeginPopupContextWindow("##filemanager_empty_context", popupFlags)) {
			if (ImGui::MenuItem("新建场景")) {
				RequestCreateScene(m_WorkDir);
			}
			ImGui::EndPopup();
		}
		ImGui::EndChild();
	}

	// 树已经按上一帧的 m_RevealDirectory 展开过;现在清空。
	// 本帧新建场景时 DrawNewScenePopup 会重新设置它,下一帧生效。
	m_RevealDirectory.clear();

	DrawNewScenePopup();
	DrawDeleteScenePopup();

	ImGui::End();
}
