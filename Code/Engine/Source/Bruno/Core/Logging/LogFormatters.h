#pragma once

#include <algorithm>
#include <format>
#include <string_view>

#include "Bruno/Core/UUID.h"
#include "Bruno/Math/Math.h"

namespace Bruno::LogDetail
{
	inline std::format_context::iterator WriteText(
		std::format_context& ctx,
		std::string_view text)
	{
		auto out = std::copy(text.begin(), text.end(), ctx.out());
		ctx.advance_to(out);
		return out;
	}

	// Base compartida para evitar duplicación y validar especificadores en compile-time.
	// Sin especificador ({}) usa ".3f" por defecto para mantener logs legibles y alineados.
	struct FloatComponentFormatter
	{
		constexpr auto parse(std::format_parse_context& ctx)
		{
			auto it = ctx.begin();
			const auto end = ctx.end();
			if (it == end || *it == '}')
			{
				m_hasCustomSpec = false;
				return it;
			}

			m_hasCustomSpec = true;
			return m_floatFmt.parse(ctx);
		}

	protected:
		std::format_context::iterator WriteFloat(
			float value,
			std::format_context& ctx) const
		{
			auto out = m_hasCustomSpec
				? m_floatFmt.format(value, ctx)
				: std::format_to(ctx.out(), "{:.3f}", value);
			ctx.advance_to(out);
			return out;
		}

		template<typename... Floats>
		std::format_context::iterator WriteTuple(
			std::format_context& ctx,
			std::string_view prefix,
			std::string_view suffix,
			Floats... values) const
		{
			WriteText(ctx, prefix);
			bool first = true;
			([&](float v)
			{
				if (!first)
					WriteText(ctx, ", ");
				first = false;
				WriteFloat(v, ctx);
			}(values), ...);
			return WriteText(ctx, suffix);
		}

		std::formatter<float> m_floatFmt{};
		bool m_hasCustomSpec = false;
	};
}

template<>
struct std::formatter<Bruno::Math::Vector2> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Vector2& v, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		return WriteTuple(ctx, "(", ")", v.x, v.y);
	}
};

template<>
struct std::formatter<Bruno::Math::Vector3> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Vector3& v, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		return WriteTuple(ctx, "(", ")", v.x, v.y, v.z);
	}
};

template<>
struct std::formatter<Bruno::Math::Vector4> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Vector4& v, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		return WriteTuple(ctx, "(", ")", v.x, v.y, v.z, v.w);
	}
};

template<>
struct std::formatter<Bruno::Math::Quaternion> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Quaternion& q, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		return WriteTuple(ctx, "quat(", ")", q.x, q.y, q.z, q.w);
	}
};

template<>
struct std::formatter<Bruno::Math::Color> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Color& c, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		return WriteTuple(ctx, "rgba(", ")", c.x, c.y, c.z, c.w);
	}
};

template<>
struct std::formatter<Bruno::Math::Matrix> : Bruno::LogDetail::FloatComponentFormatter
{
	// Soporta flag opcional 'm' o 'n' al inicio para imprimir en 4 líneas (ej. {:n}, {:n.2f}, {:n8.2f})
	constexpr auto parse(std::format_parse_context& ctx)
	{
		auto it = ctx.begin();
		const auto end = ctx.end();

		if (it != end && (*it == 'm' || *it == 'n'))
		{
			auto next = it;
			++next;
			// Si sigue un operador de alineación ('<', '>', '^'), 'm'/'n' es fill char estándar
			if (next == end || (*next != '<' && *next != '>' && *next != '^'))
			{
				m_multiline = true;
				ctx.advance_to(next);
			}
		}

		return FloatComponentFormatter::parse(ctx);
	}

	auto format(const Bruno::Math::Matrix& m, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		const float rows[4][4] = {
			{ m._11, m._12, m._13, m._14 },
			{ m._21, m._22, m._23, m._24 },
			{ m._31, m._32, m._33, m._34 },
			{ m._41, m._42, m._43, m._44 }
		};

		if (!m_multiline)
			Bruno::LogDetail::WriteText(ctx, "[");

		for (int r = 0; r < 4; ++r)
		{
			if (m_multiline)
				Bruno::LogDetail::WriteText(ctx, "\n  [");
			else if (r > 0)
				Bruno::LogDetail::WriteText(ctx, ", [");
			else
				Bruno::LogDetail::WriteText(ctx, "[");

			for (int c = 0; c < 4; ++c)
			{
				if (c > 0)
					Bruno::LogDetail::WriteText(ctx, ", ");
				WriteFloat(rows[r][c], ctx);
			}
			Bruno::LogDetail::WriteText(ctx, "]");
		}

		return m_multiline ? ctx.out() : Bruno::LogDetail::WriteText(ctx, "]");
	}

private:
	bool m_multiline = false;
};

template<>
struct std::formatter<Bruno::Math::Plane> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Plane& p, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		const Bruno::Math::Vector3 n = p.Normal();
		Bruno::LogDetail::WriteText(ctx, "plane(n=");
		WriteTuple(ctx, "(", ")", n.x, n.y, n.z);
		Bruno::LogDetail::WriteText(ctx, ", d=");
		WriteFloat(p.D(), ctx);
		return Bruno::LogDetail::WriteText(ctx, ")");
	}
};

template<>
struct std::formatter<Bruno::Math::Ray> : Bruno::LogDetail::FloatComponentFormatter
{
	auto format(const Bruno::Math::Ray& r, std::format_context& ctx) const
		-> std::format_context::iterator
	{
		Bruno::LogDetail::WriteText(ctx, "ray(pos=");
		WriteTuple(ctx, "(", ")", r.position.x, r.position.y, r.position.z);
		Bruno::LogDetail::WriteText(ctx, ", dir=");
		WriteTuple(ctx, "(", ")", r.direction.x, r.direction.y, r.direction.z);
		return Bruno::LogDetail::WriteText(ctx, ")");
	}
};

template<>
struct std::formatter<Bruno::UUID> : std::formatter<uint64_t>
{
	auto format(const Bruno::UUID& id, std::format_context& ctx) const
	{
		return std::formatter<uint64_t>::format(id.Value(), ctx);
	}
};