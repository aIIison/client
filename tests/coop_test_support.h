#pragma once

#include "coop/coop_link.h"
#include "events.h"
#include "fake_game/test_client.h"
#include "fullgame/fullgame.h"
#include "store.h"
#include "test_support.h"
#include "text.h"
#include "ticks.h"
#include "timer_test_support.h"

#include <cstring>
#include <string>
#include <vector>

// what the test files split from test_coop.cpp share.
namespace p2sr::tests {
	inline constexpr const char* coop_map{ "mp_coop_doors" };

	// a line split on spaces, as the console splits a command.
	inline std::vector< std::string > split_words( const std::string& line ) {
		std::vector< std::string > words;
		std::size_t                begin{ };

		while( begin <= line.size( ) ) {
			const std::size_t end = line.find( ' ', begin );
			words.push_back( line.substr( begin, end == std::string::npos ? std::string::npos : end - begin ) );

			if( end == std::string::npos )
				break;

			begin = end + 1;
		}

		return words;
	}

	// the words as a command's arguments; they point into words.
	inline std::vector< const char* > as_arguments( const std::vector< std::string >& words ) {
		std::vector< const char* > arguments;

		for( const std::string& word : words )
			arguments.push_back( word.c_str( ) );

		return arguments;
	}

	// one coop player on the client: its own events, store, timer and
	// link, and its end of a fake channel. the host's lines queue in
	// m_sent until the test delivers them, in any order it likes.
	struct player_t {
		TempFolder       m_folder{ "coop" };
		TestClient       m_client;
		Events&          m_events{ m_client.events( ) };
		Store&           m_store{ m_client.store( ) };
		timer::Timer&    m_timer{ m_client.get< timer::Timer >( ) };
		coop::Link&      m_link{ m_client.get< coop::Link >( ) };
		fullgame::Timer& m_fullgame{ m_client.get< fullgame::Timer >( ) };  // installed after the link, as in the client
		game_state_t&    m_state{ m_client.game( ).m_state };
		std::uint64_t    m_frame{ };
		coop_role_t      m_role{ coop_role_t::none };
		coop_partner_t   m_partner{ coop_partner_t::p2sr };
		player_t*        m_other{ };
		std::uint64_t    m_partner_id{ 7 };

		// what the link sends and hears.
		std::vector< std::string > m_sent;                       // lines the host's link sent
		std::size_t                m_sends{ };                   // every send it tried, sent or not
		std::string                m_setting;                    // its p2sr_coop_pb
		std::string                m_reset;                      // its p2sr_coop_reset
		std::string                m_spawn;                      // its p2sr_coop_spawn
		std::string                m_restart{ "0" };             // its p2sr_coop_restart, set before it connects
		std::vector< std::string > m_asks;                       // request lines the guest's link sent its host
		std::int32_t               m_protocol{ coop_protocol };  // what this side tells its partner
		std::size_t                m_resets{ };                  // the resets this player was told of
		bool                       m_cleared{ true };            // this player's progress reads as cleared then
		std::size_t                m_settings{ };
		bool                       m_in_line{ };     // a host's line runs
		bool                       m_share_mode{ };  // the link shares the mode
		run_mode_t                 m_mode{ run_mode_t::run };

		// as the engine bridge: only a host whose guest runs P2SR sends.
		static bool send_line( void* context, const char* line ) {
			auto& player = *static_cast< player_t* >( context );
			++player.m_sends;

			if( player.m_role != coop_role_t::host || player.m_partner != coop_partner_t::p2sr ||
			    !coop_line_safe( line ) )
				return false;

			player.m_sent.emplace_back( line );
			return true;
		}

		// a setting only a P2SR partner hears.
		static bool set_setting( void* context, const char* name, const char* value ) {
			auto& player = *static_cast< player_t* >( context );

			// the restart and bookmark requests' settings are counted apart.
			player.m_settings += std::strcmp( name, coop::restart_setting ) == 0 ? 0 : 1;

			if( player.m_partner != coop_partner_t::p2sr || !coop_line_safe( value ) )
				return false;

			// the engine drops a setting made inside a host's line, and doesn't say so.
			if( player.m_in_line )
				return true;

			if( std::strcmp( name, coop::pb_setting ) == 0 )
				player.m_setting = value;
			else if( std::strcmp( name, coop::reset_setting ) == 0 )
				player.m_reset = value;
			else if( std::strcmp( name, coop::spawn_setting ) == 0 )
				player.m_spawn = value;
			else if( std::strcmp( name, coop::restart_setting ) == 0 )
				player.m_restart = value;
			else
				return false;

			return true;
		}

		// the guest's settings, as the host's engine reads them.
		static const char* partner_setting( void* context, const char* name ) {
			const auto& player = *static_cast< const player_t* >( context );
			if( player.m_role != coop_role_t::host || !player.m_other )
				return "";

			if( std::strcmp( name, coop::spawn_setting ) == 0 )
				return player.m_other->m_spawn.c_str( );

			if( std::strcmp( name, coop::restart_setting ) == 0 )
				return player.m_other->m_restart.c_str( );

			return std::strcmp( name, coop::reset_setting ) == 0 ? player.m_other->m_reset.c_str( )
			                                                     : player.m_other->m_setting.c_str( );
		}

		// as the engine bridge: only a guest of a P2SR host sends.
		static bool ask_host( void* context, const char* line ) {
			auto& player = *static_cast< player_t* >( context );
			if( player.m_role != coop_role_t::guest || player.m_partner != coop_partner_t::p2sr ||
			    !coop_line_safe( line ) )
				return false;

			player.m_asks.emplace_back( line );
			return true;
		}

		// the protocol the partner announced.
		static std::int32_t partner_protocol( void* context ) {
			const auto& player = *static_cast< const player_t* >( context );
			return player.m_partner == coop_partner_t::p2sr && player.m_other ? player.m_other->m_protocol : 0;
		}

		// the lobby's answer to the host's reset: it tells the player once the progress is cleared, or at the last look.
		static bool take_reset( void* context, bool last ) {
			auto& player = *static_cast< player_t* >( context );
			player.m_resets += player.m_cleared || last ? 1 : 0;

			return player.m_cleared;
		}

		// one player: events, timers and link for its role.
		bool install( coop_role_t role ) {
			m_role                      = role;
			m_state.m_interval_per_tick = default_interval_per_tick;
			m_state.m_challenge_mode    = true;
			m_state.m_coop_role         = role;

			coop::link_sources_t sources{ };
			sources.m_events  = &m_events;
			sources.m_timer   = &m_timer;
			sources.m_context = this;
			sources.m_session = 7;
			sources.m_role    = []( void* context ) { return static_cast< player_t* >( context )->m_role; };
			sources.m_partner = []( void* context ) { return static_cast< player_t* >( context )->m_partner; };

			sources.m_send = send_line;

			sources.m_set_setting = set_setting;

			sources.m_partner_setting = partner_setting;

			sources.m_fullgame = &m_fullgame;

			sources.m_ask = ask_host;

			sources.m_protocol = partner_protocol;

			sources.m_partner_id = []( void* context ) { return static_cast< player_t* >( context )->m_partner_id; };

			if( m_share_mode )
				sources.m_mode = []( void* context ) { return static_cast< player_t* >( context )->m_mode; };

			m_link.set_reset_listener( take_reset, this );

			if( !m_store.open( m_folder.path( ) ) || !start_timer( m_client ) || !m_link.install( sources ) ||
			    !m_client.start< fullgame::Timer >( ) )
				return false;

			// after the client's start, which takes what isn't in it for off.
			m_link.switch_to( true );

			return true;
		}

		// what the game would report.
		void load( const char* map ) {
			copy_text( m_state.m_map, map );
			m_events.dispatch( map_loaded_event_t{ map } );
			m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
		}

		// leave the map.
		void level_end( ) {
			m_events.dispatch( level_end_event_t{ m_state.m_map, m_state.m_tick } );
		}

		// a level change as a host's game sees it: its own client is off the server for a moment, and its guest is unknown
		// until find_guest.
		void change_map( const char* map, std::int32_t tick ) {
			level_end( );

			m_role    = coop_role_t::none;
			m_partner = coop_partner_t::unknown;
			frame( 0 );

			m_role         = coop_role_t::host;
			m_state.m_tick = tick;
			load( map );
		}

		// the host's check, once a second, finds the guest's client again.
		void find_guest( std::int32_t tick ) {
			m_partner = coop_partner_t::p2sr;
			frame( tick );
		}

		// the coop level timing events, as the engine bridge fires them.
		void resume( std::int32_t tick ) {
			frame( tick );
			m_events.dispatch( coop_level_resume_event_t{ m_state.m_map, tick } );
		}

		// a frame on a level change.
		void transition( std::int32_t tick ) {
			frame( tick );
			m_events.dispatch( coop_level_transition_event_t{ m_state.m_map, tick } );
		}

		// one frame at a tick.
		void frame( std::int32_t tick ) {
			m_state.m_tick = tick;
			m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
		}

		// the game's own CM timer, as the engine bridge reports it.
		void start( std::int32_t tick ) {
			frame( tick );
			m_events.dispatch( cm_timer_start_event_t{ tick } );
		}

		// the chamber timer stops.
		void stop( std::int32_t tick, std::int32_t ticks, bool finished ) {
			frame( tick );
			m_events.dispatch( cm_timer_stop_event_t{ tick, ticks, finished } );
		}

		// the store's writes land on its worker; reopening waits for them.
		bool flush( ) {
			m_store.close( );
			return m_store.open( m_folder.path( ) );
		}

		// the attempts this player's store holds for the chamber.
		bool stats( chamber_stats_t& stats ) {
			return flush( ) && m_store.chamber( coop_map, timer::cm_category, stats );
		}
	};

	// a host and a guest both on the client, in the same chamber.
	struct pair_t {
		player_t m_host;
		player_t m_guest;

		// two players wired to each other.
		bool install( ) {
			m_host.m_other  = &m_guest;
			m_guest.m_other = &m_host;

			if( !m_host.install( coop_role_t::host ) || !m_guest.install( coop_role_t::guest ) )
				return false;

			m_host.load( coop_map );
			m_guest.load( coop_map );

			return true;
		}

		// the line the host sent at index, as the guest's command gets it:
		// split on spaces after "p2sr_coop_sync".
		bool deliver( std::size_t index ) {
			return index < m_host.m_sent.size( ) && deliver_text( m_host.m_sent[ index ] );
		}

		// hand a line to the guest.
		bool deliver_text( const std::string& line ) {
			return guest_reads( line ) && pass_text( line, false );
		}

		// a client before coop_splits_protocol keeps 64 splits of a run: it refuses a line that names a later one or
		// counts more of them.
		bool guest_reads( const std::string& line ) const {
			const std::vector< std::string > words     = split_words( line );
			const std::vector< const char* > arguments = as_arguments( words );
			coop::sync_line_t                parsed{ };

			if( m_guest.m_protocol >= coop_splits_protocol ||
			    !coop::parse_sync_line( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ), parsed ) )
				return true;

			return parsed.m_index < 64 && parsed.m_splits <= 64;
		}

		// a request line of the guest's, as the host's p2sr_coop_ask gets it.
		bool ask( std::size_t index ) {
			return index < m_guest.m_asks.size( ) && pass_text( m_guest.m_asks[ index ], true );
		}

		// split it into arguments as the console would.
		bool pass_text( const std::string& line, bool to_host ) {
			const std::vector< std::string > words     = split_words( line );
			std::vector< const char* >       arguments = as_arguments( words );

			const auto count = static_cast< std::int32_t >( arguments.size( ) );
			if( to_host )
				return m_host.m_link.receive_ask( count, arguments.data( ) );

			m_guest.m_in_line = true;
			const bool taken  = m_guest.m_link.receive( count, arguments.data( ) );
			m_guest.m_in_line = false;

			return taken;
		}

		// every line not delivered yet, in order.
		std::size_t m_delivered{ };

		void deliver_all( ) {
			for( ; m_delivered < m_host.m_sent.size( ); ++m_delivered )
				deliver( m_delivered );
		}
	};

	inline bool line_is( const coop::sync_line_t& line, const char* expected ) {
		char text[ max_coop_line + 1 ];
		return coop::format_sync_line( line, text, sizeof( text ) ) == std::strlen( expected ) &&
		       text_is( text, expected ) && coop_line_safe( text );
	}

	inline bool parses( std::vector< const char* > arguments, coop::sync_line_t& line ) {
		return coop::parse_sync_line( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ), line );
	}
}
