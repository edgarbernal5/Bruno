#include "brpch.h"
#include "Base.h"

#define BRUNO_BUILD_ID "v0.1"

namespace Bruno
{
	void InitializeCore()
	{
		Log::Initialize();

		BR_CORE_TRACE("Bruno Engine {}", BRUNO_BUILD_ID);
		BR_CORE_TRACE("Initializing...");
	}

	void ShutdownCore()
	{
		BR_CORE_TRACE("Shutting down... ");

		Log::Shutdown();
	}
}