#pragma once

#include "engine/engine_client.h"
#include "events.h"
#include "feature.h"

#include <cstddef>

namespace p2sr {

	// the stock loading screen's own waits, cvars the game hides as development-only: the fade from the last frame to
	// the loading image, and the least time the screen stays up. the fade comes before the old level shuts down, about
	// 1 s on every map change and restart_level, with the level paused (docs/re/loads.md).
	inline constexpr const char* load_screen_delay_cvars[]{
	    "ui_loadingscreen_fadein_time",
	    "ui_loadingscreen_transition_time",
	    "ui_loadingscreen_mintransition_time",
	};

	inline constexpr std::size_t load_screen_delay_count{ sizeof( load_screen_delay_cvars ) /
	                                                      sizeof( load_screen_delay_cvars[ 0 ] ) };

	// the longest cvar value a fix keeps, to put back later.
	inline constexpr std::size_t max_cvar_value{ 32 };

	// "<name> <value>", the console line that sets one; false when it doesn't fit.
	bool format_cvar_command( const char* name, const char* value, char* out, std::size_t size ) noexcept;

	// load_screen_delays: while on, the three waits are 0, so a load starts at once and its screen goes as soon as the
	// level is in. off puts back what the game had. the engine's command path sets them, so their change callbacks
	// run, and for that the development-only flag comes off until the console registry disconnects.
	class LoadScreenDelays : public Feature< LoadScreenDelays > {
	public:
		LoadScreenDelays( );
		~LoadScreenDelays( ) override;

		void install( ) override;
		void remove( ) override;

		// 0 while on, the game's own values while off.
		void set_enabled( bool on ) override;

		void report( Report& report ) const override;

		// a load with the waits is noted too.
		bool hears( ) const noexcept override {
			return true;
		}

	private:
		void on_map_loaded( const map_loaded_event_t& event );

		// sets all three, to 0 or to what the game had.
		void set_all( bool zero ) noexcept;

		sdk::IVEngineClient* m_engine_client{ };
		char                 m_original[ load_screen_delay_count ][ max_cvar_value ]{ };
		const char*          m_last_load{ "none" };
	};

}
