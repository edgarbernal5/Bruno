#pragma once

#include <random>

namespace Bruno
{
	class UUID
	{
	public:
		UUID();
		explicit UUID(uint64_t uuid) noexcept : m_uuid(uuid) {}
		UUID(const UUID& other) noexcept = default;
		UUID& operator=(const UUID& other) noexcept = default;

		[[nodiscard]] constexpr uint64_t Value() const noexcept { return m_uuid; }
		explicit constexpr operator uint64_t() const noexcept { return m_uuid; }
		explicit constexpr operator bool() const noexcept { return m_uuid > 0; }
		
		[[nodiscard]] friend constexpr bool operator==(const UUID& lhs, const UUID& rhs) noexcept = default;
		[[nodiscard]] friend constexpr auto operator<=>(const UUID& lhs, const UUID& rhs) noexcept = default;

		[[nodiscard]] friend constexpr bool operator==(const UUID& lhs, uint64_t rhs) noexcept
		{
			return lhs.m_uuid == rhs;
		}

		static UUID None;
	private:
		uint64_t m_uuid = 0;

		static std::random_device g_RandomDevice;
		static std::mt19937_64 g_mtEng;
		static std::uniform_int_distribution<uint64_t> g_UniformDistribution;
	};
}

namespace std
{
	template <>
	struct hash<Bruno::UUID>
	{
		[[nodiscard]] size_t operator()(const Bruno::UUID& key) const noexcept
		{
			return std::hash<uint64_t>{}(key.Value());
		}
	};
}