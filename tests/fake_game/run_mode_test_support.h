#pragma once

// the setup the run mode tests share.

#include "console_commands.h"
#include "events.h"
#include "fake_game/mods_client.h"
#include "feature_table.h"
#include "menus/screen.h"
#include "run/run_mode.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	using run_mode::badge_level_t;
	using run_mode::badge_t;
	using run_mode::RunMode;

	// what the console was given, instead of tier0's Msg.
	inline std::string g_console;

	inline void keep_console( const char* format, ... ) {
		char    text[ 1024 ];
		va_list arguments;
		va_start( arguments, format );
		std::vsnprintf( text, sizeof( text ), format, arguments );
		va_end( arguments );
		g_console += text;
	}

	inline bool shows( const badge_t& badge, badge_level_t level, const char* text ) {
		return badge.m_level == level && badge.m_text && std::strcmp( badge.m_text, text ) == 0;
	}

	inline feature_flags_t all_available( ) {
		feature_flags_t available{ };
		available.fill( true );

		return available;
	}

	inline bool shows_not_legal( const badge_t& badge ) {
		return shows( badge, badge_level_t::not_legal, "Run isn't legal" );
	}

	// a screen that counts the badges it is handed.
	class BadgeCounter : public ScreenBase {
	public:
		BadgeCounter( ) : ScreenBase{ "badge_counter" } {
		}

		void set_badge( const badge_t& ) override {
			++m_count;
		}

		std::size_t m_count{ };

	private:
		void bind_values( model_binder_t& ) override {
		}
	};

	// Run mode as in a released client, in a game with sv_cheats 0 and host_timescale 1.
	struct run_rig_t {
		BadgeCounter  m_badges;
		ModsClient    m_client;
		FakeGame&     m_game{ m_client.game( ) };
		RunMode&      m_run_mode{ m_client.get< RunMode >( ) };
		Events&       m_events{ m_client.events( ) };
		game_state_t& m_state{ m_game.m_state };

		run_rig_t( );

		// what the game has by then is what Run mode finds.
		bool install( );

		// every row is read again, as after any setting.
		void same_setup( ) {
			m_client.client( ).apply_enabled_state( );
		}

		void set_mode( run_mode_t mode ) {
			m_client.client( ).apply_mode( mode );
		}

		void frames( std::uint32_t count ) {
			for( std::uint32_t index = 0; index < count; ++index )
				m_client.frame( );
		}

		// load_uncap has lifted the frame cap for a load, or gave it back.
		void set_cap_lifted( bool lifted );
	};
}
