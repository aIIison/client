#pragma once

#include "console_commands.h"
#include "engine/engine_client.h"
#include "load_screen_delays.h"
#include "tier1/convar.h"

#include <cstddef>

namespace p2sr {

	// what one frame does with fps_max (load_uncap_step).
	enum class load_uncap_action_t {
		none,
		lift,     // a load runs: remember the player's value and set 0
		restore,  // the load is over, or the row went off: put it back
	};

	// the decision for one frame. a load runs while the loading screen is up, or the client is connected
	// and not in the level yet. a demo's load is left alone, as SAR does.
	inline load_uncap_action_t load_uncap_step( bool lifted, bool enabled, bool loading, bool demo_playback ) noexcept {
		if( lifted )
			return enabled && loading ? load_uncap_action_t::none : load_uncap_action_t::restore;

		return enabled && loading && !demo_playback ? load_uncap_action_t::lift : load_uncap_action_t::none;
	}

	// the player's fps_max while the cap is lifted, and whether it is.
	class LoadUncapValue {
	public:
		// remembers the player's value. false when there is nothing to lift, as fps_max is 0, or the text doesn't fit.
		bool lift( const char* text, float value ) noexcept;

		// the value to put back. null when the cap isn't lifted, or something else set fps_max since, which
		// then stays. either way the cap isn't lifted any more.
		const char* restore( float value ) noexcept;

		bool lifted( ) const noexcept {
			return m_lifted;
		}

	private:
		char m_saved[ max_cvar_value ]{ };
		bool m_lifted{ };
	};

	// load_uncap: fps_max is 0 (no cap) while a level loads (docs/re/loads.md). the player's value comes back when the
	// load is over, the row goes off or the client shuts down. the engine's command path sets it, never from inside the
	// load call. Portal 2 doesn't archive fps_max, so no config ever holds the 0.
	class LoadUncap {
	public:
		~LoadUncap( );

		// false, changing nothing, without fps_max or the engine client.
		bool install( ConsoleCommandRegistry& commands, sdk::IVEngineClient* engine_client );

		// puts the player's value back.
		void remove( );

		// off puts the player's value back at once.
		void set_enabled( bool enabled ) noexcept;

		// once per frame on the game thread. it costs two branches while nothing changes.
		void frame( bool loading, bool demo_playback ) noexcept;

		bool installed( ) const noexcept {
			return m_engine_client != nullptr;
		}

		bool lifted( ) const noexcept {
			return m_value.lifted( );
		}

		// fps_max as it is now, also while it is lifted. false without it.
		bool cap( float& value ) const noexcept;

		// loads it lifted the cap for, for p2sr_feature.
		unsigned lift_count( ) const noexcept {
			return m_lifts;
		}

	private:
		void lift( ) noexcept;
		void restore( ) noexcept;
		void set_fps_max( const char* value ) noexcept;

		sdk::IVEngineClient* m_engine_client{ };
		sdk::ConVar*         m_fps_max{ };
		LoadUncapValue       m_value;
		unsigned             m_lifts{ };
		bool                 m_enabled{ };
	};

}
