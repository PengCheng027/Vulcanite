#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Vulcanite {
	// 项目约定:所有 std::string 路径都按 UTF-8 保存(例如 FileManager 节点路径、场景路径、会话文件)。
	// Windows 下 std::filesystem::path(std::string) 会把窄字符串按系统 ACP(如 GBK)解释,
	// 中文路径会乱码甚至抛 filesystem_error;这里统一通过 char8_t 构造 / 转回,避免此类问题。
	inline std::filesystem::path PathFromUtf8(std::string_view utf8Path) {
		const std::u8string u8(reinterpret_cast<const char8_t*>(utf8Path.data()), utf8Path.size());
		return std::filesystem::path(u8);
	}

	// 使用系统原生分隔符的 UTF-8 路径(用于日志、FileManager 展示等)。
	inline std::string PathToUtf8(const std::filesystem::path& path) {
		const std::u8string u8 = path.u8string();
		return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
	}

	// 统一使用正斜杠的 UTF-8 路径(用于 JSON / 路径比较)。
	inline std::string PathToGenericUtf8(const std::filesystem::path& path) {
		const std::u8string u8 = path.generic_u8string();
		return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
	}
}
