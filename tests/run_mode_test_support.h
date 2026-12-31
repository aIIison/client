#pragma once

// the setup the run mode tests share.

#include "console_commands.h"
#include "events.h"
#include "feature_table.h"
#include "run/run_mode.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	using run_mode::badge_level_t;
	using run_mode::badge_t;
	using run_mode::RunMode;

	// a yes / no source that reads the bool it was given.
	inline bool read_flag( void* context ) {
		return *static_cast< const bool* >( context );
	}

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

	// a fake engine cvar the badge reads like the game's.
	inline sdk::ConVar variable( const char* name, const char* value, float number ) {
		return { { name, "", 0 }, nullptr, nullptr, value, nullptr, 0, number, static_cast< int >( number ) };
	}

	inline bool shows_legal( const badge_t& badge ) {
		return shows( badge, badge_level_t::legal, "Run is legal" );
	}

	inline bool shows_not_legal( const badge_t& badge ) {
		return shows( badge, badge_level_t::not_legal, "Run isn't legal" );
	}

	// stands in for the client: p2sr_mode's switch comes back through update( ), and every badge handed out is
	// counted.
	struct run_rig_t {
		Events           m_events;
		RunMode          m_run_mode;
		feature_values_t m_values{ };
		feature_flags_t  m_available{ all_available( ) };
		std::size_t      m_badges{ };
		game_state_t     m_state{ };
		std::uint64_t    m_frame{ };
		const bool*      m_lobby{ };  // the coop lobby is open
		run_mode_t       m_mode{ run_mode_t::run };

		static void set_mode( void* context, run_mode_t mode ) {
			auto& rig  = *static_cast< run_rig_t* >( context );
			rig.m_mode = mode;
			rig.m_run_mode.update( mode, rig.m_values, rig.m_available );
		}

		static bool in_lobby( void* context ) {
			const auto& rig = *static_cast< const run_rig_t* >( context );
			return rig.m_lobby && *rig.m_lobby;
		}

		static void count_badge( void* context, const badge_t& ) {
			++static_cast< run_rig_t* >( context )->m_badges;
		}

		bool install( ) {
			RunMode::sources_t sources{ };
			sources.m_events   = &m_events;
			sources.m_context  = this;
			sources.m_set_mode = set_mode;
			sources.m_badge    = count_badge;
			sources.m_in_lobby = in_lobby;

			if( !m_run_mode.install( sources ) )
				return false;

			m_run_mode.update( run_mode_t::run, m_values, m_available );

			return true;
		}

		void frames( std::uint32_t count ) {
			for( std::uint32_t index = 0; index < count; ++index )
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
		}
	};
}
