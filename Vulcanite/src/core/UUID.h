#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Vulcanite {
	/**
	 * 64 位 UUID:给每个 Entity 一个全局唯一、与 EnTT handle 无关的稳定标识。
	 *
	 * 与 entt::entity 的区别:
	 *   - entt::entity 的 index 会被回收复用,不适合写进场景文件;
	 *   - UUID 是随机生成的 64 位值,用来做序列化 ID、实体引用
	 *     (unordered_map<UUID, Entity>)等,重建 registry 后依然有效。
	 *
	 * 用法:
	 *   UUID id;                        // 随机生成(默认构造)
	 *   UUID id2(0x1234...ULL);         // 反序列化时从数值恢复
	 *   uint64_t raw = id;              // 隐式转换成 uint64_t
	 *   std::string s = id.ToString();  // "A1B2C3D4E5F60718"
	 *   UUID id3 = UUID::FromString(s); // 从字符串恢复
	 */
	class UUID {
	public:
		UUID();                           // 随机生成一个 64 位 UUID
		UUID(uint64_t uuid) noexcept;     // 从已有数值构造(反序列化)
		UUID(const UUID&) = default;
		UUID& operator=(const UUID&) = default;
		~UUID() = default;

		// 允许把 UUID 当 uint64_t 用(比较、哈希、序列化)
		operator uint64_t() const noexcept { return m_UUID; }

		bool operator==(const UUID& other) const noexcept { return m_UUID == other.m_UUID; }
		bool operator!=(const UUID& other) const noexcept { return m_UUID != other.m_UUID; }

		// 16 位十六进制字符串,例如 "A1B2C3D4E5F60718"
		std::string ToString() const;

		// 从 ToString() 的格式解析;也接受 "0x" 前缀。解析失败返回 UUID(0)
		static UUID FromString(std::string_view text);

	private:
		uint64_t m_UUID = 0;
	};
}

namespace std {
	template<>
	struct hash<Vulcanite::UUID> {
		std::size_t operator()(const Vulcanite::UUID& uuid) const noexcept {
			return std::hash<uint64_t>{}(static_cast<uint64_t>(uuid));
		}
	};
}
