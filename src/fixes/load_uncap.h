#pragma once

#include "console_commands.h"
#include "sdk.h"

#include <cstddef>

namespace p2sr {

	// what one frame does with fps_max (load_uncap_step).
	enum class load_uncap_action_t {
		none,
		lift,     // a load runs: remember the player's value and set 0
		restore,  // the load is over, or the row went off: put it back
	};

	// the decision for one frame. lifted: the cap is lifted now; loading: a
	// load runs (the loading plaque is up, or the client is connected but
	// not in the level yet). a demo's load is left alone, as SAR does.
	inline load_uncap_action_t load_uncap_step( bool lifted, bool enabled, bool loading, bool demo_playback ) noexcept {
		if( lifted )
			return enabled && loading ? load_uncap_action_t::none : load_uncap_action_t::restore;
		return enabled && loading && !demo_playback ? load_uncap_action_t::lift : load_uncap_action_t::none;
	}

	// the player's fps_max while the cap is lifted, and whether it is.
	class LoadUncapValue {
	public:
		static constexpr std::size_t max_value{ 32 };

		// remember the player's value before lifting. false (nothing to lift)
		// when fps_max is already uncapped (0) or the text doesn't fit.
		bool lift( const char* text, float value ) noexcept;

		// the value to put back, or null when there is nothing to write: the
		// cap isn't lifted, or something set fps_max since (then that stays).
		// either way the cap counts as restored afterwards.
		const char* restore( float value ) noexcept;

		bool lifted( ) const noexcept {
			return m_lifted;
		}

	private:
		char m_saved[ max_value ]{ };
		bool m_lifted{ };
	};

	// load_uncap (#355): fps_max is 0 (uncapped) while a level loads, so the
	// frames the engine runs around the load call (before the old level shuts
	// down, and until the player is in the new one) aren't held back by the
	// frame cap. the player's own value comes back as soon as the load is
	// over, whether it ends in a level or at the menu, when the row goes off
	// and when the client shuts down. what SourceAutoRecord's
	// sar_loads_uncap does (reference only).
	//
	// fps_max isn't archived in Portal 2, so no config the game writes ever
	// holds it, the 0 included (docs/re/loads.md). both writes go through the
	// engine's client command path from the frame event (and from apply and
	// remove, like load_screen_delays), never from inside the load call.
	class LoadUncap {
	public:
		~LoadUncap( );

		// false without fps_max or the engine client: the row stays
		// unavailable and nothing changes.
		bool install( ConsoleCommandRegistry& commands, sdk::IVEngineClient* engine_client );
		// puts the player's value back.
		void remove( );

		// off puts the player's value back at once.
		void set_enabled( bool enabled ) noexcept;

		// once per frame on the game thread: lift when a load runs, restore
		// when it's over. two branches while nothing changes.
		void frame( bool loading, bool demo_playback ) noexcept;

		bool installed( ) const noexcept {
			return m_engine_client != nullptr;
		}

		bool lifted( ) const noexcept {
			return m_value.lifted( );
		}

		// loads it lifted the cap for, for p2sr_feature.
		unsigned lift_count( ) const noexcept {
			return m_lifts;
		}

	private:
		void lift( ) noexcept;
		void restore( ) noexcept;
		void set_fps_max( const char* value ) noexcept;

		sdk::IVEngineClient* m_engine_client{ };
		con_var_t*           m_fps_max{ };
		LoadUncapValue       m_value;
		unsigned             m_lifts{ };
		bool                 m_enabled{ };
	};

}
