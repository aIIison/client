#pragma once

#include "console_commands.h"
#include "sdk.h"

#include <cstddef>

namespace p2sr {

	// the stock loading screen's own waits, all client cvars the game hides
	// as development-only: the fade from the last frame to the loading image,
	// which runs before the old level shuts down (about 1 s on every map
	// change and restart_level; the level is paused meanwhile, docs/re/loads.md),
	// and the minimum time the screen stays up.
	inline constexpr const char* load_screen_delay_cvars[]{
	    "ui_loadingscreen_fadein_time",
	    "ui_loadingscreen_transition_time",
	    "ui_loadingscreen_mintransition_time",
	};

	inline constexpr std::size_t load_screen_delay_count{ sizeof( load_screen_delay_cvars ) /
	                                                      sizeof( load_screen_delay_cvars[ 0 ] ) };

	// "<name> <value>", the console line that sets one; false when it doesn't fit.
	bool format_cvar_command( const char* name, const char* value, char* out, std::size_t size ) noexcept;

	// load_screen_delays: while on, the three waits are 0, so a load starts
	// at once and the loading screen goes as soon as the level is in. off
	// puts back the values the game had. the cvars are set through the
	// engine's client command path, like multicore's mat_queue_mode, so their
	// change callbacks run; the development-only flag comes off for that
	// (restored when the console registry disconnects).
	class LoadScreenDelays {
	public:
		static constexpr std::size_t max_value{ 32 };

		~LoadScreenDelays( );

		bool install( ConsoleCommandRegistry& commands, sdk::IVEngineClient* engine_client );
		void remove( );

		// 0 while enabled, the game's own values while not. called from apply.
		void set_enabled( bool enabled ) noexcept;

		bool installed( ) const noexcept {
			return m_engine_client != nullptr;
		}

		bool enabled( ) const noexcept {
			return m_enabled;
		}

	private:
		void set_all( bool zero ) noexcept;

		sdk::IVEngineClient* m_engine_client{ };
		char                 m_original[ load_screen_delay_count ][ max_value ]{ };
		bool                 m_enabled{ };
	};

}
