#pragma once

// the game's pause behind a panel over a running map, as behind the stock scoreboard: it starts as the panel opens and
// ends as it closes, unless the map ends with it. game thread only.
namespace p2sr {
	// how a panel pauses the game. any may be null. its other actions share the context.
	struct pause_actions_t {
		bool ( *m_pause )( void* context );  // false: the game runs on
		void ( *m_resume )( void* context );
		bool ( *m_paused )( void* context );  // the pause still holds
		void* m_context;
	};

	class HeldPause {
	public:
		void hold( const pause_actions_t& actions ) {
			m_actions = actions;
			m_seen    = false;
			m_holding = actions.m_pause && actions.m_pause( actions.m_context );
		}

		// the game runs again.
		void let_go( ) {
			const bool held = m_holding;
			m_holding       = false;

			if( held && m_actions.m_resume )
				m_actions.m_resume( m_actions.m_context );
		}

		// the map ends, and the pause with it.
		void forget( ) noexcept {
			m_holding = false;
		}

		bool holding( ) const noexcept {
			return m_holding;
		}

		// once a frame: whether it ended without the panel (a second Esc the engine took), which leaves nothing to let
		// go. it may take a few frames to begin.
		bool ended( ) {
			if( !m_holding || !m_actions.m_paused )
				return false;

			if( m_actions.m_paused( m_actions.m_context ) ) {
				m_seen = true;
				return false;
			}

			m_holding = !m_seen;
			return m_seen;
		}

	private:
		pause_actions_t m_actions{ };
		bool            m_holding{ };  // m_pause started it, and it isn't over
		bool            m_seen{ };     // m_paused said yes since
	};
}
