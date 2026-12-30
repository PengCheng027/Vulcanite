#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/PathUtils.h"
#include "Core/VulLog.h"
#include "EditorSession.h"

namespace {
	using json = nlohmann::ordered_json;

	// 读取并规范化一个路径数组:跳过非字符串和重复项,保持原有顺序。
	std::vector<std::string> ReadNormalizedPathArray(const json& parent, const char* key) {
		std::vector<std::string> result;
		const auto it = parent.find(key);
		if (it == parent.end() || !it->is_array()) {
			return result;
		}
		std::unordered_set<std::string> seen;
		for (const json& item : *it) {
			if (!item.is_string()) {
				continue;
			}
			std::string path = EditorSession::NormalizePath(item.get<std::string>());
			if (!path.empty() && seen.insert(path).second) {
				result.push_back(std::move(path));
			}
		}
		return result;
	}

	std::string ReadNormalizedPath(const json& parent, const char* key) {
		const auto it = parent.find(key);
		if (it == parent.end() || !it->is_string()) {
			return {};
		}
		return EditorSession::NormalizePath(it->get<std::string>());
	}
}

std::string EditorSession::NormalizePath(const std::string& path) {
	if (path.empty()) {
		return {};
	}
	try {
		const std::filesystem::path input = Vulcanite::PathFromUtf8(path);
		std::error_code ec;
		std::filesystem::path normalized = std::filesystem::absolute(input, ec);
		if (ec) {
			normalized = input;
		}
		normalized = normalized.lexically_normal();
		return Vulcanite::PathToGenericUtf8(normalized);
	} catch (const std::exception&) {
		return {};   // 非法路径编码:跳过该条,不让整份会话失效
	}
}

std::string EditorSession::Serialize(const EditorSessionState& state) {
	json root = json::object();
	root["version"] = kCurrentVersion;
	root["activeScene"] = state.ActiveScene;
	root["selectedEntity"] = state.SelectedEntity;
	root["openedScenes"] = state.OpenedScenes;

	json fileManager = json::object();
	fileManager["expandedFolders"] = state.ExpandedFolders;
	fileManager["selectedPath"] = state.FileManagerSelectedPath;
	root["fileManager"] = std::move(fileManager);
	return root.dump(2) + "\n";
}

bool EditorSession::Deserialize(const std::string& text, EditorSessionState& outState, std::string* outError) {
	outState = {};
	try {
		// 容忍编辑器写入的 UTF-8 BOM(例如 Windows PowerShell 的 Set-Content -Encoding UTF8)。
		std::string payload = text;
		if (payload.size() >= 3
			&& static_cast<unsigned char>(payload[0]) == 0xEF
			&& static_cast<unsigned char>(payload[1]) == 0xBB
			&& static_cast<unsigned char>(payload[2]) == 0xBF) {
			payload.erase(0, 3);
		}
		const json root = json::parse(payload);
		if (!root.is_object()) {
			throw std::runtime_error("root is not a JSON object");
		}

		const auto versionIt = root.find("version");
		if (versionIt == root.end() || !versionIt->is_number_integer()) {
			throw std::runtime_error("missing or invalid 'version'");
		}
		const int version = versionIt->get<int>();
		if (version != kCurrentVersion) {
			throw std::runtime_error("unsupported session version: " + std::to_string(version));
		}

		EditorSessionState state;
		state.ActiveScene = ReadNormalizedPath(root, "activeScene");
		if (const auto it = root.find("selectedEntity"); it != root.end() && it->is_string()) {
			state.SelectedEntity = it->get<std::string>();
		}
		state.OpenedScenes = ReadNormalizedPathArray(root, "openedScenes");

		if (const auto fmIt = root.find("fileManager"); fmIt != root.end() && fmIt->is_object()) {
			state.ExpandedFolders = ReadNormalizedPathArray(*fmIt, "expandedFolders");
			state.FileManagerSelectedPath = ReadNormalizedPath(*fmIt, "selectedPath");
		}

		outState = std::move(state);
		return true;
	} catch (const std::exception& e) {
		if (outError != nullptr) {
			*outError = e.what();
		}
		outState = {};
		return false;
	}
}

bool EditorSession::Load(const std::string& filePath, EditorSessionState& outState) {
	outState = {};

	std::error_code ec;
	const std::filesystem::path path = Vulcanite::PathFromUtf8(filePath);
	if (!std::filesystem::exists(path, ec) || ec) {
		return false;   // 首次启动没有会话文件属于正常情况
	}

	std::ifstream in(path, std::ios::binary);
	if (!in.is_open()) {
		VULCANITE_CORE_WARN("EditorSession: cannot open session file: {0}", filePath);
		return false;
	}
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

	std::string error;
	if (!Deserialize(text, outState, &error)) {
		outState = {};
		VULCANITE_CORE_WARN("EditorSession: invalid session file '{0}': {1}; falling back to startup defaults",
			filePath, error);
		return false;
	}
	return true;
}

bool EditorSession::Save(const std::string& filePath, const EditorSessionState& state) {
	const std::filesystem::path path = Vulcanite::PathFromUtf8(filePath);
	if (path.has_parent_path()) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		if (ec) {
			return false;
		}
	}

	// 先写同目录临时文件,关闭并确认落盘后再替换正式文件;避免写盘中途崩溃留下半截 JSON。
	std::filesystem::path tempPath = path;
	tempPath += ".tmp";
	{
		std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
		if (!out.is_open()) {
			return false;
		}
		out << Serialize(state);
		out.flush();
		const bool writeOk = out.good();
		out.close();
		if (!writeOk || out.fail()) {
			std::error_code ec;
			std::filesystem::remove(tempPath, ec);
			return false;
		}
	}

	std::error_code renameError;
	std::filesystem::rename(tempPath, path, renameError);
	if (!renameError) {
		return true;
	}

	// 少数文件系统不允许覆盖式重命名:退回到直接覆盖写入(仍然检查 flush/close 错误)。
	{
		std::error_code ec;
		std::filesystem::remove(tempPath, ec);
	}
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out.is_open()) {
		return false;
	}
	out << Serialize(state);
	out.flush();
	const bool writeOk = out.good();
	out.close();
	return writeOk && !out.fail();
}
