#pragma once

#include "Bruno/Core/Base.h"
#include "Bruno/Core/Application.h"
#include "Bruno/Core/GameTimer.h"
#include "Bruno/Renderer/ShaderCache.h"
#include "Bruno/Content/ContentManager.h"

#include "Bruno/Core/KeyCodes.h"

#include <cstdint>
#include <string>
#include <memory>

namespace Bruno
{
	class GraphicsDevice;
	class CommandQueueManager;
	class AbstractAssetManager;

	class Game : public Application
	{
	public:
		Game(const ApplicationParameters& parameters);
		virtual ~Game();

		GraphicsDevice* GetDevice() const { return m_device.get(); }
		static Game* GetInstance() { return static_cast<Game*>(g_instance); }
		ShaderCache& GetShaderCache() { return m_shaderCache; }
		AbstractAssetManager* GetAssetManager() const { return m_assetManager.get(); }
		virtual void OnTick();

		friend class WindowsGameWindow;
		friend class BertaWindow;
	protected:
		virtual void OnInitialize() override;
		virtual void OnRun() override;

		virtual void OnGameLoop(const GameTimer& timer) = 0;

		virtual void OnActivated() override;
		virtual void OnDeactivated() override;
		virtual void OnResizeMoveStarted() override;
		virtual void OnResizeMoveFinished() override;

		GameTimer m_timer;
		ContentManager m_contentManager;
		std::shared_ptr<GraphicsDevice> m_device;
		std::shared_ptr<CommandQueueManager> m_commandQueueManager;
		std::shared_ptr<AbstractAssetManager> m_assetManager;
		ShaderCache m_shaderCache;

		int m_framesThisSecond = 0;
		int m_framesPerSecond = 0;
		float m_elapsedTime = 0.0f;

	private:
		bool m_gamePaused = false;
	};

}

namespace Bruno::Graphics
{
	inline ShaderCache& GetShaderCache()
	{
		return Game::GetInstance()->GetShaderCache();
	}
}