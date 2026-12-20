#pragma once

#include <algorithm>
#include <cstdint>

namespace Bruno
{
	struct Buffer
	{
		Buffer(size_t size) :
			Size(0),
			Data(nullptr)
		{
			EnsureCapacity(size);
		}

		bool EnsureCapacity(size_t size)
		{
			if (size <= Size)
			{
				return false;
			}

			size_t newCapacity = size;
			newCapacity = std::max<size_t>(newCapacity, 4096);
			newCapacity = std::max<size_t>(newCapacity, Size * 2);
			uint8_t* newbuffer = new uint8_t[newCapacity];

			if (Size > 0)
			{
				std::memcpy(newbuffer, Data, Size);
			}

			if (Data)
			{
				delete[] Data;
			}

			Size = newCapacity;
			Data = newbuffer;
			return true;
		}

		size_t Size { 0 };
		uint8_t* Data { nullptr };
	};
}