#include <charconv>
#include <cstdio>
#include <random>

#include "Core/UUID.h"

namespace Vulcanite {
	namespace {
		// 每个线程一份独立的随机引擎:mt19937_64 是确定性的,用 random_device 产生的熵做种子。
		// thread_local 避免多线程同时生成 UUID 时的数据竞争。
		std::mt19937_64 MakeRandomEngine() {
			std::random_device rd;
			std::seed_seq seed{ rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd() };
			return std::mt19937_64(seed);
		}

		uint64_t GenerateUUID() {
			thread_local std::mt19937_64 engine = MakeRandomEngine();
			static std::uniform_int_distribution<uint64_t> distribution;
			return distribution(engine);
		}
	}

	UUID::UUID() : m_UUID(GenerateUUID()) {}

	UUID::UUID(uint64_t uuid) noexcept : m_UUID(uuid) {}

	std::string UUID::ToString() const {
		char buffer[17];
		std::snprintf(buffer, sizeof(buffer), "%016llX", static_cast<unsigned long long>(m_UUID));
		return std::string(buffer);
	}

	UUID UUID::FromString(std::string_view text) {
		// 允许带 0x / 0X 前缀
		if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
			text.remove_prefix(2);
		}

		uint64_t value = 0;
		const char* begin = text.data();
		const char* end = text.data() + text.size();
		const auto result = std::from_chars(begin, end, value, 16);
		if (result.ec != std::errc{} || result.ptr != end) {
			return UUID(0);
		}
		return UUID(value);
	}
}
