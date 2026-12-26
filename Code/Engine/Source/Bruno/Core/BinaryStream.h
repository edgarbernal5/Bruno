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
#include <span>

namespace Bruno
{
    //struct ByteView
    inline constexpr uint32_t kDefaultMaxStringLength = 1024u * 1024u; // 1 MB sanity guard
    
    class BinaryWriter
    {
    public:
        explicit BinaryWriter(std::vector<uint8_t>& buffer) : m_buffer(buffer) {}

        void Reserve(size_t totalBytes)
        {
            m_buffer.reserve(totalBytes);
        }

        [[nodiscard]] size_t GetOffset() const noexcept
        {
            return m_buffer.size();
        }
        
        template <typename T>
        void Write(const T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>, "T debe ser trivially copyable");
            const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
            m_buffer.insert(m_buffer.end(), bytes, bytes + sizeof(T));
        }

        bool WriteBytes(const void* data, size_t size)
        {
            if (size == 0)
            {
                return true;
            }
            if (!data)
            {
                return false;
            }

            const size_t pos = m_buffer.size();
            m_buffer.resize(pos + size);
            std::memcpy(m_buffer.data() + pos, data, size);
            return true;
        }
        
        bool WriteSpan(std::span<const uint8_t> bytes)
        {
            return WriteBytes(bytes.data(), bytes.size());
        }

        bool WriteString(std::string_view str)
        {
            if (str.size() > (std::numeric_limits<uint32_t>::max)())
            {
                return false;
            }
            Write<uint32_t>(static_cast<uint32_t>(str.size()));
            return WriteBytes(str.data(), str.size());
        }

        bool WriteWString(std::wstring_view wstr)
        {
            if (wstr.size() > (std::numeric_limits<uint32_t>::max)() ||
                wstr.size() > (std::numeric_limits<size_t>::max)() / sizeof(wchar_t))
            {
                return false;
            }
            Write<uint32_t>(static_cast<uint32_t>(wstr.size()));
            return WriteBytes(wstr.data(), wstr.size() * sizeof(wchar_t));
        }

        void WriteHeader(uint32_t magic, uint32_t version)
        {
            Write<uint32_t>(magic);
            Write<uint32_t>(version);
        }
        
        // Rellena con ceros hasta la siguiente frontera potencia de 2
        bool Align(size_t alignment)
        {
            if (alignment <= 1)
            {
                return true;
            }
            if ((alignment & (alignment - 1)) != 0)
            {
                return false;
            }

            const size_t rem = m_buffer.size() & (alignment - 1);
            const size_t pad = (rem == 0) ? 0 : (alignment - rem);
            if (pad > (std::numeric_limits<size_t>::max)() - m_buffer.size())
            {
                return false;
            }
            if (pad > 0)
            {
                m_buffer.resize(m_buffer.size() + pad, 0u);
            }
            return true;
        }

    private:
        std::vector<uint8_t>& m_buffer;
    };

    class BinaryReader
    {
    public:
        BinaryReader(std::span<const uint8_t> data) : m_data(data) {}

        [[nodiscard]] size_t GetOffset() const noexcept { return m_offset; }
        [[nodiscard]] size_t GetSize() const noexcept { return m_data.size(); }
        [[nodiscard]] size_t GetRemaining() const noexcept { return m_data.size() - m_offset; }
        [[nodiscard]] bool IsAtEnd() const noexcept { return m_offset == m_data.size(); }
        
        template <typename T>
        [[nodiscard]] bool Read(T& outValue)
        {
            static_assert(std::is_trivially_copyable_v<T>, "T debe ser trivially copyable.");
            if (!CanRead(sizeof(T)))
            {
                return false;
            }
            std::memcpy(&outValue, m_data.data() + m_offset, sizeof(T));
            m_offset += sizeof(T);
            return true;
        }

        [[nodiscard]] bool ReadSpan(size_t byteCount, std::span<const uint8_t>& outSpan) noexcept
        {
            if (!CanRead(byteCount))
            {
                return false;
            }
            outSpan = m_data.subspan(m_offset, byteCount);
            m_offset += byteCount;
            return true;
        }
        
        [[nodiscard]] bool Skip(size_t byteCount) noexcept
        {
            if (!CanRead(byteCount))
            {
                return false;
            }
            m_offset += byteCount;
            return true;
        }
        // Avanza a la siguiente frontera potencia de 2 y exige padding en cero
        [[nodiscard]] bool Align(size_t alignment) noexcept
        {
            if (alignment <= 1)
            {
                return true;
            }
            if ((alignment & (alignment - 1)) != 0)
            {
                return false;
            }

            const size_t rem = m_offset & (alignment - 1);
            const size_t pad = (rem == 0) ? 0 : (alignment - rem);
            if (!CanRead(pad))
            {
                return false;
            }

            for (size_t i = 0; i < pad; ++i)
            {
                if (m_data[m_offset + i] != 0u)
                {
                    return false;
                }
            }
            m_offset += pad;
            return true;
        }
        [[nodiscard]] bool ReadStringView(
            std::string_view& outView,
            uint32_t maxLength = kDefaultMaxStringLength) noexcept
        {
            uint32_t len = 0;
            if (!Read(len) || len > maxLength || !CanRead(len))
            {
                return false;
            }

            if (len == 0)
            {
                outView = {};
            }
            else
            {
                outView = std::string_view(
                    reinterpret_cast<const char*>(m_data.data() + m_offset),
                    len);
                m_offset += len;
            }
            return true;
        }
        
        [[nodiscard]] bool ReadWStringView(
            std::wstring_view& outView,
            uint32_t maxLength = kDefaultMaxStringLength) noexcept
        {
            uint32_t len = 0;
            if (!Read(len) || len > maxLength || !CanRead(len))
            {
                return false;
            }

            if (len == 0)
            {
                outView = {};
            }
            else
            {
                outView = std::wstring_view(
                    reinterpret_cast<const wchar_t*>(m_data.data() + m_offset),
                    len);
                m_offset += len;
            }
            return true;
        }

        [[nodiscard]] bool ReadString(
            std::string& outStr,
            uint32_t maxLength = kDefaultMaxStringLength)
        {
            std::string_view view;
            if (!ReadStringView(view, maxLength))
            {
                return false;
            }
            outStr.assign(view);
            return true;
        }

        [[nodiscard]] bool ReadWString(
            std::wstring& outWStr,
            uint32_t maxChars = kDefaultMaxStringLength)
        {
            uint32_t charCount = 0;
            if (!Read(charCount) || charCount > maxChars ||
                charCount > (std::numeric_limits<size_t>::max)() / sizeof(wchar_t))
            {
                return false;
            }

            const size_t byteCount = static_cast<size_t>(charCount) * sizeof(wchar_t);
            if (!CanRead(byteCount))
            {
                return false;
            }

            outWStr.resize(charCount);
            if (byteCount > 0)
            {
                std::memcpy(outWStr.data(), m_data.data() + m_offset, byteCount);
                m_offset += byteCount;
            }
            return true;
        }

        [[nodiscard]] bool ValidateHeader(uint32_t expectedMagic, uint32_t expectedVersion) noexcept
        {
            uint32_t magic = 0;
            uint32_t version = 0;
            return Read(magic) && magic == expectedMagic &&
                   Read(version) && version == expectedVersion;
        }

    private:
        [[nodiscard]] bool CanRead(size_t byteCount) const noexcept
        {
            return byteCount <= (m_data.size() - m_offset);
        }
        
        std::span<const uint8_t> m_data;
        size_t m_offset = 0;
    };
}
