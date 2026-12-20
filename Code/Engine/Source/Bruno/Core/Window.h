#pragma once

#if BR_PLATFORM_WINDOWS
#include <Windows.h>
#endif

#include "Bruno/Core/KeyCodes.h"
#include "Bruno/Core/RTTI.h"

namespace Bruno
{
	struct WindowParameters
	{
		std::string Title;
		uint32_t Width = 800;
		uint32_t Height = 600;
	};

#if BR_PLATFORM_WINDOWS
	using WindowHandle = HWND;
#else
	using WindowHandle = void*;
#endif

	class Window : public RTTI
	{
		BR_RTTI_DECLARATION(Window, RTTI);
	public:
		~Window() override {}

		virtual WindowHandle GetHandle() = 0;
		virtual void Initialize() = 0;
		virtual int Run() = 0;

		virtual uint32_t GetWidth() const;
		virtual uint32_t GetHeight() const;

		virtual void Show() = 0;

	protected:
		struct WindowData
		{
			uint32_t Width { 0 };
			uint32_t Height { 0 };
		};

		WindowData m_data = {};
	};
}

