#ifndef KYTY_COMMON_ENV_SWITCH_H_
#define KYTY_COMMON_ENV_SWITCH_H_

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace Common {

// A named run-time switch initialized once from the environment variable KYTY_<NAME> (with <NAME>
// uppercased) when set to a non-negative integer, or from `default_value` otherwise.
class EnvSwitch {
public:
	EnvSwitch(const char* name, uint32_t default_value) noexcept: m_name(name) {
		uint32_t value = default_value;
		if (name != nullptr) {
			std::string env = "KYTY_";
			for (const char* p = name; *p != '\0'; ++p) {
				env.push_back(
				    static_cast<char>(std::toupper(static_cast<unsigned char>(*p))));
			}
			if (const char* raw = std::getenv(env.c_str()); raw != nullptr && raw[0] != '\0') {
				char*               end    = nullptr;
				const unsigned long parsed = std::strtoul(raw, &end, 10);
				if (end != raw && *end == '\0') {
					value = static_cast<uint32_t>(parsed);
				}
			}
		}
		m_value.store(value, std::memory_order_relaxed);
	}

	EnvSwitch(const EnvSwitch&)            = delete;
	EnvSwitch& operator=(const EnvSwitch&) = delete;

	[[nodiscard]] uint32_t Get() const noexcept { return m_value.load(std::memory_order_relaxed); }
	[[nodiscard]] bool     On() const noexcept { return Get() != 0; }
	void Set(uint32_t value) noexcept { m_value.store(value, std::memory_order_relaxed); }

	[[nodiscard]] const char* Name() const noexcept { return m_name; }

private:
	const char*           m_name;
	std::atomic<uint32_t> m_value {0};
};

} // namespace Common

#endif
