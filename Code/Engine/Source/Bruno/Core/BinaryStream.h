#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Bruno
{
	// Vista ligera no propietaria compatible con C++17 (en C++20 se puede reemplazar por std::span<const uint8_t>).
	struct ByteView
	{
		const uint8_t* Data = nullptr;
		size_t Size = 0;

		constexpr ByteView() = default;
		constexpr ByteView(const uint8_t* data, size_t size) : Data(data), Size(size) {}
		ByteView(const std::vector<uint8_t>& vec) : Data(vec.data()), Size(vec.size()) {}

		template <size_t N>
		constexpr ByteView(const std::array<uint8_t, N>& arr) : Data(arr.data()), Size(N) {}

		[[nodiscard]] constexpr const uint8_t* data() const { return Data; }
		[[nodiscard]] constexpr size_t size() const { return Size; }
		[[nodiscard]] constexpr bool empty() const { return Size == 0; }

		[[nodiscard]] constexpr ByteView Subview(size_t offset, size_t count) const
		{
			if (offset > Size)
			{
				return {};
			}
			const size_t clamped = (std::min)(count, Size - offset);
			return ByteView(Data ? Data + offset : nullptr, clamped);
		}
	};

	namespace BinaryLimits
	{
		inline constexpr uint32_t kDefaultMaxStringBytes = 16u * 1024u * 1024u;     // 16 MB
		inline constexpr uint32_t kDefaultMaxArrayCount = 64u * 1024u * 1024u;      // 64 M elementos
		inline constexpr size_t   kDefaultMaxBlobBytes = 512ull * 1024ull * 1024ull; // 512 MB
		inline constexpr size_t   kInvalidOffset = (std::numeric_limits<size_t>::max)();
	}

	inline constexpr bool IsPowerOfTwo(size_t value)
	{
		return value != 0 && (value & (value - 1)) == 0;
	}

	class BinaryWriter
	{
	public:
		explicit BinaryWriter(std::vector<uint8_t>& buffer)
			: m_buffer(buffer)
			, m_offset(buffer.size())
		{
		}

		[[nodiscard]] size_t GetPosition() const { return m_offset; }
		[[nodiscard]] size_t GetSize() const { return m_buffer.size(); }

		void Reserve(size_t totalCapacity)
		{
			if (totalCapacity > m_buffer.capacity())
			{
				m_buffer.reserve(totalCapacity);
			}
		}

		bool Seek(size_t offset)
		{
			if (offset > m_buffer.size())
			{
				return false;
			}
			m_offset = offset;
			return true;
		}

		bool WriteBytes(const void* data, size_t byteCount)
		{
			if (byteCount == 0)
			{
				return true;
			}
			if (!data || byteCount > (std::numeric_limits<size_t>::max)() - m_offset)
			{
				return false;
			}

			const size_t required = m_offset + byteCount;
			EnsureBufferSize(required);
			std::memcpy(m_buffer.data() + m_offset, data, byteCount);
			m_offset = required;
			return true;
		}

		bool WriteByteView(ByteView view)
		{
			return WriteBytes(view.Data, view.Size);
		}

		template <typename T>
		bool WriteRaw(const T& value)
		{
			static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>,
				"T debe ser trivially copyable y no un puntero crudo.");
			return WriteBytes(&value, sizeof(T));
		}

		bool WriteBool(bool value) { return WriteUInt8(value ? 1u : 0u); }
		bool WriteInt8(int8_t value) { return WriteRaw(value); }
		bool WriteUInt8(uint8_t value) { return WriteRaw(value); }
		bool WriteInt16(int16_t value) { return WriteRaw(value); }
		bool WriteUInt16(uint16_t value) { return WriteRaw(value); }
		bool WriteInt32(int32_t value) { return WriteRaw(value); }
		bool WriteUInt32(uint32_t value) { return WriteRaw(value); }
		bool WriteInt64(int64_t value) { return WriteRaw(value); }
		bool WriteUInt64(uint64_t value) { return WriteRaw(value); }
		bool WriteFloat(float value) { return WriteRaw(value); }
		bool WriteDouble(double value) { return WriteRaw(value); }
		bool WriteAssetHandle(uint64_t handle) { return WriteUInt64(handle); }

		template <typename EnumT>
		bool WriteEnum(EnumT value)
		{
			static_assert(std::is_enum_v<EnumT>, "EnumT debe ser un enum.");
			using Underlying = std::underlying_type_t<EnumT>;
			return WriteRaw(static_cast<Underlying>(value));
		}

		// Siempre UTF-8 con prefijo uint32_t (multiplataforma 32/64-bit).
		bool WriteString(std::string_view str)
		{
			if (str.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)()))
			{
				return false;
			}
			return WriteUInt32(static_cast<uint32_t>(str.size())) &&
				   WriteBytes(str.data(), str.size());
		}

		bool WriteLengthPrefixedBytes(ByteView view)
		{
			if (view.Size > static_cast<size_t>((std::numeric_limits<uint32_t>::max)()))
			{
				return false;
			}
			return WriteUInt32(static_cast<uint32_t>(view.Size)) &&
				   WriteBytes(view.Data, view.Size);
		}

		bool WriteLengthPrefixedBytes64(ByteView view)
		{
			return WriteUInt64(static_cast<uint64_t>(view.Size)) &&
				   WriteBytes(view.Data, view.Size);
		}

		template <typename T>
		bool WriteArray(const T* data, size_t count, bool writeCount = true)
		{
			static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>,
				"T debe ser trivially copyable.");
			if (count > 0 && !data)
			{
				return false;
			}
			if (writeCount)
			{
				if (count > static_cast<size_t>((std::numeric_limits<uint32_t>::max)()))
				{
					return false;
				}
				if (!WriteUInt32(static_cast<uint32_t>(count)))
				{
					return false;
				}
			}
			if (count == 0)
			{
				return true;
			}
			if (count > (std::numeric_limits<size_t>::max)() / sizeof(T))
			{
				return false;
			}
			return WriteBytes(data, count * sizeof(T));
		}

		template <typename T>
		bool WriteArray(const std::vector<T>& values, bool writeCount = true)
		{
			return WriteArray(values.data(), values.size(), writeCount);
		}

		// Rellena con ceros hasta alineación potencia de 2 (útil para bloques GPU de 16/256 bytes).
		bool AlignTo(size_t alignment)
		{
			if (!IsPowerOfTwo(alignment))
			{
				return false;
			}
			const size_t aligned = (m_offset + alignment - 1) & ~(alignment - 1);
			const size_t padding = aligned - m_offset;
			if (padding == 0)
			{
				return true;
			}
			EnsureBufferSize(aligned);
			std::memset(m_buffer.data() + m_offset, 0, padding);
			m_offset = aligned;
			return true;
		}

		bool WriteHeader(uint32_t magic, uint32_t version)
		{
			return WriteUInt32(magic) && WriteUInt32(version);
		}

		// Reserva espacio para un campo futuro (tamaño total, CRC32, offset TOC) y permite sobrescribirlo en O(1).
		template <typename T>
		size_t WritePlaceholder()
		{
			static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
			const size_t pos = m_offset;
			const T zero{};
			if (!WriteRaw(zero))
			{
				return BinaryLimits::kInvalidOffset;
			}
			return pos;
		}

		template <typename T>
		bool PatchAt(size_t offset, const T& value)
		{
			static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
			if (sizeof(T) > m_buffer.size() || offset > m_buffer.size() - sizeof(T))
			{
				return false;
			}
			std::memcpy(m_buffer.data() + offset, &value, sizeof(T));
			return true;
		}

	private:
		void EnsureBufferSize(size_t required)
		{
			if (required <= m_buffer.size())
			{
				return;
			}
			if (required > m_buffer.capacity())
			{
				const size_t cap = m_buffer.capacity();
				const size_t doubled = (cap > 0 && cap <= (std::numeric_limits<size_t>::max)() / 2)
					? cap * 2
					: (std::max<size_t>)(required, 256);
				m_buffer.reserve((std::max)(required, doubled));
			}
			m_buffer.resize(required);
		}

		std::vector<uint8_t>& m_buffer;
		size_t m_offset = 0;
	};

	class BinaryReader
	{
	public:
		explicit BinaryReader(ByteView data) : m_data(data) {}

		[[nodiscard]] size_t GetPosition() const { return m_offset; }
		[[nodiscard]] size_t GetSize() const { return m_data.Size; }
		[[nodiscard]] size_t GetRemaining() const { return m_data.Size - m_offset; }
		[[nodiscard]] bool IsAtEnd() const { return m_offset == m_data.Size; }

		bool Seek(size_t offset)
		{
			if (offset > m_data.Size)
			{
				return false;
			}
			m_offset = offset;
			return true;
		}

		bool Skip(size_t byteCount)
		{
			if (byteCount > GetRemaining())
			{
				return false;
			}
			m_offset += byteCount;
			return true;
		}

		bool AlignTo(size_t alignment)
		{
			if (!IsPowerOfTwo(alignment))
			{
				return false;
			}
			const size_t aligned = (m_offset + alignment - 1) & ~(alignment - 1);
			if (aligned > m_data.Size)
			{
				return false;
			}
			m_offset = aligned;
			return true;
		}

		bool ReadBytes(void* destination, size_t byteCount)
		{
			if (byteCount == 0)
			{
				return true;
			}
			if (!destination || byteCount > GetRemaining())
			{
				return false;
			}
			std::memcpy(destination, m_data.Data + m_offset, byteCount);
			m_offset += byteCount;
			return true;
		}

		// Zero-copy: ideal para vértices, índices, mipmaps o bytecode de shaders.
		// El buffer origen debe permanecer vivo mientras se use outView.
		bool ReadByteView(size_t byteCount, ByteView& outView)
		{
			if (byteCount > GetRemaining())
			{
				return false;
			}
			outView = (byteCount == 0) ? ByteView{} : ByteView(m_data.Data + m_offset, byteCount);
			m_offset += byteCount;
			return true;
		}

		template <typename T>
		bool ReadRaw(T& outValue)
		{
			static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>,
				"T debe ser trivially copyable y no un puntero crudo.");
			return ReadBytes(&outValue, sizeof(T));
		}

		bool ReadBool(bool& outValue)
		{
			uint8_t raw = 0;
			if (!ReadUInt8(raw) || raw > 1u)
			{
				return false;
			}
			outValue = (raw != 0);
			return true;
		}

		bool ReadInt8(int8_t& outValue) { return ReadRaw(outValue); }
		bool ReadUInt8(uint8_t& outValue) { return ReadRaw(outValue); }
		bool ReadInt16(int16_t& outValue) { return ReadRaw(outValue); }
		bool ReadUInt16(uint16_t& outValue) { return ReadRaw(outValue); }
		bool ReadInt32(int32_t& outValue) { return ReadRaw(outValue); }
		bool ReadUInt32(uint32_t& outValue) { return ReadRaw(outValue); }
		bool ReadInt64(int64_t& outValue) { return ReadRaw(outValue); }
		bool ReadUInt64(uint64_t& outValue) { return ReadRaw(outValue); }
		bool ReadFloat(float& outValue) { return ReadRaw(outValue); }
		bool ReadDouble(double& outValue) { return ReadRaw(outValue); }
		bool ReadAssetHandle(uint64_t& outHandle) { return ReadUInt64(outHandle); }

		template <typename EnumT>
		bool ReadEnum(EnumT& outValue)
		{
			static_assert(std::is_enum_v<EnumT>, "EnumT debe ser un enum.");
			using Underlying = std::underlying_type_t<EnumT>;
			Underlying raw{};
			if (!ReadRaw(raw))
			{
				return false;
			}
			outValue = static_cast<EnumT>(raw);
			return true;
		}

		bool ReadStringView(std::string_view& outStr, uint32_t maxBytes = BinaryLimits::kDefaultMaxStringBytes)
		{
			uint32_t length = 0;
			if (!ReadUInt32(length) || length > maxBytes || length > GetRemaining())
			{
				return false;
			}
			outStr = (length == 0)
				? std::string_view{}
				: std::string_view(reinterpret_cast<const char*>(m_data.Data + m_offset), length);
			m_offset += length;
			return true;
		}

		bool ReadString(std::string& outStr, uint32_t maxBytes = BinaryLimits::kDefaultMaxStringBytes)
		{
			std::string_view view;
			if (!ReadStringView(view, maxBytes))
			{
				return false;
			}
			outStr.assign(view.data(), view.size());
			return true;
		}

		bool ReadLengthPrefixedByteView(ByteView& outView, uint32_t maxBytes = static_cast<uint32_t>(BinaryLimits::kDefaultMaxBlobBytes))
		{
			uint32_t length = 0;
			if (!ReadUInt32(length) || length > maxBytes)
			{
				return false;
			}
			return ReadByteView(length, outView);
		}

		bool ReadLengthPrefixedByteView64(ByteView& outView, uint64_t maxBytes = BinaryLimits::kDefaultMaxBlobBytes)
		{
			uint64_t length = 0;
			if (!ReadUInt64(length) || length > maxBytes ||
				length > static_cast<uint64_t>((std::numeric_limits<size_t>::max)()))
			{
				return false;
			}
			return ReadByteView(static_cast<size_t>(length), outView);
		}

		bool ReadLengthPrefixedBytes(std::vector<uint8_t>& outBytes, size_t maxBytes = BinaryLimits::kDefaultMaxBlobBytes)
		{
			ByteView view;
			if (!ReadLengthPrefixedByteView(view, static_cast<uint32_t>((std::min)(maxBytes, static_cast<size_t>((std::numeric_limits<uint32_t>::max)())))))
			{
				return false;
			}
			outBytes.assign(view.Data, view.Data + view.Size);
			return true;
		}

		template <typename T>
		bool ReadArrayFixed(std::vector<T>& outValues, size_t count)
		{
			static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>,
				"T debe ser trivially copyable.");
			if (count > GetRemaining() / sizeof(T))
			{
				return false;
			}
			outValues.resize(count);
			if (count == 0)
			{
				return true;
			}
			return ReadBytes(outValues.data(), count * sizeof(T));
		}

		template <typename T>
		bool ReadArray(std::vector<T>& outValues, uint32_t maxElements = BinaryLimits::kDefaultMaxArrayCount)
		{
			uint32_t count = 0;
			if (!ReadUInt32(count) || count > maxElements)
			{
				return false;
			}
			return ReadArrayFixed(outValues, count);
		}

		bool ValidateHeader(uint32_t expectedMagic, uint32_t expectedVersion)
		{
			uint32_t magic = 0;
			uint32_t version = 0;
			return ReadUInt32(magic) && magic == expectedMagic &&
				   ReadUInt32(version) && version == expectedVersion;
		}

	private:
		ByteView m_data;
		size_t m_offset = 0;
	};
}
