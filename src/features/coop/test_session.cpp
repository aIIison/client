#include "test_session.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "console_log.h"
#include "coop_lobby_screen.h"
#include "files.h"
#include "game_state.h"
#include "match_lobby.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace p2sr::coop_lobby {
	namespace {
		// how often the other copy's file is looked at, in seconds.
		constexpr float look_seconds{ 0.25f };

		// where scripts/coop_test.ps1 starts the host's server.
		constexpr const char* join_host{ "connect 127.0.0.1:27215" };

		constexpr const char  progress_prefix[]{ "MP.complete." };
		constexpr std::size_t prefix_length{ sizeof( progress_prefix ) - 1 };

		// the console's lines since the last look, newest first.
		struct lines_t {
			std::uint64_t              m_from;
			std::uint64_t              m_next;
			std::vector< std::string > m_texts;
		};

		bool take_progress_line( void* context, const console_line_t& line ) {
			auto& lines = *static_cast< lines_t* >( context );

			if( line.m_sequence < lines.m_from )
				return false;

			lines.m_next = std::max( lines.m_next, line.m_sequence + 1 );

			if( std::strstr( line.m_text, "UpdatePlayerTitleData" ) )
				lines.m_texts.emplace_back( line.m_text );

			return true;
		}

		// "saved MP.complete.<map> <0|1>" (MatchLobby::print_saved).
		void take_map_name( void* context, const char* line ) {
			const char* name = std::strstr( line, progress_prefix );
			if( !name )
				return;

			name += prefix_length;
			static_cast< std::vector< std::string >* >( context )->emplace_back( name, std::strcspn( name, " " ) );
		}
	}

	TestSession::TestSession( ) : SelfAdding{ "test_session", stage_t::menus } {
	}

	// -- on and off --

	bool TestSession::pair( const char* folder ) {
		if( !client( ).test_mode( ) || !folder || !folder[ 0 ] )
			return false;

		if( !on( ) )
			listen< &TestSession::on_frame >( );

		m_folder = folder;
		m_state  = { };

		// an earlier try's guest isn't this one.
		remove_file( file_of( false ) );

		std::vector< std::string > maps;
		get< MatchLobby >( ).print_saved( &take_map_name, &maps );
		finish_maps( std::move( maps ) );

		// only what the game says from now on.
		read_console( );
		return true;
	}

	// -- the session --

	bool TestSession::host( const char* map, lobby_mode_t mode ) {
		if( !on( ) || !map || m_state.m_role == lobby_role_t::guest )
			return false;

		m_state.m_role     = lobby_role_t::host;
		m_state.m_phase    = lobby_phase_t::lobby;
		m_state.m_lobby    = 1;
		m_state.m_machines = 1;
		copy_text( m_state.m_map, map );
		copy_text( m_state.m_mode, MatchLobby::mode_text( mode ) );

		tell( host_stage_t::lobby );
		get< CoopLobbyScreen >( ).session_changed( );
		return true;
	}

	bool TestSession::join( ) {
		if( !on( ) )
			return false;

		m_state         = { };
		m_state.m_role  = lobby_role_t::guest;
		m_state.m_phase = lobby_phase_t::joining;
		m_stage         = host_stage_t::lobby;

		if( !write_file( file_of( false ), "in\n" ) )
			return false;

		get< CoopLobbyScreen >( ).session_changed( );
		return true;
	}

	bool TestSession::start( ) {
		if( m_state.m_role != lobby_role_t::host || !m_state.m_partner_ready )
			return false;

		char command[ 160 ];
		std::snprintf( command, sizeof( command ), "map %s", m_state.m_map );
		if( !client( ).run_command( command ) )
			return false;

		m_state.m_phase = lobby_phase_t::game;
		tell( host_stage_t::starts );
		get< CoopLobbyScreen >( ).session_changed( );
		return true;
	}

	bool TestSession::leave( ) {
		if( m_state.m_role == lobby_role_t::none )
			return false;

		remove_file( file_of( m_state.m_role == lobby_role_t::host ) );
		m_state = { };
		get< CoopLobbyScreen >( ).session_changed( );
		return true;
	}

	// -- the other copy --

	std::string TestSession::file_of( bool host ) const {
		return m_folder + ( host ? "/host.txt" : "/guest.txt" );
	}

	void TestSession::tell( host_stage_t stage ) {
		m_stage = stage;

		char text[ 200 ];
		std::snprintf( text, sizeof( text ), "%d %s %s\n", static_cast< int >( stage ), m_state.m_mode, m_state.m_map );
		if( !write_file( file_of( true ), text ) )
			console_print( "[p2sr] test session: %s can't be written\n", file_of( true ).c_str( ) );
	}

	void TestSession::on_frame( const frame_event_t& event ) {
		m_waited += event.m_frame_time;
		if( m_waited < look_seconds )
			return;

		m_waited = 0.0f;
		read_console( );

		// the host's map takes players once it runs.
		const game_state_t* game   = event.m_state;
		const bool          loaded = game && !game->m_loading && std::strcmp( game->m_map, m_state.m_map ) == 0;
		if( m_state.m_role == lobby_role_t::host && m_stage == host_stage_t::starts && loaded )
			tell( host_stage_t::runs );

		if( m_state.m_role != lobby_role_t::none )
			look_at_partner( );
	}

	void TestSession::look_at_partner( ) {
		const bool         host   = m_state.m_role == lobby_role_t::host;
		const bool         before = m_state.m_partner;
		const host_stage_t stage  = m_stage;

		std::string text;
		m_state.m_partner       = read_file( file_of( !host ), text );
		m_state.m_partner_ready = m_state.m_partner;
		m_state.m_machines      = m_state.m_partner ? 2 : 1;
		m_state.m_partner_id    = m_state.m_partner ? 2 : no_partner;
		copy_text( m_state.m_partner_name, m_state.m_partner ? "Other copy" : "" );

		if( !host && m_state.m_partner )
			follow_host( text );

		if( m_state.m_partner != before || m_stage != stage )
			get< CoopLobbyScreen >( ).session_changed( );
	}

	void TestSession::follow_host( const std::string& text ) {
		int         stage{ };
		std::string mode, map;
		if( std::istringstream words{ text }; !( words >> stage >> mode >> map ) )
			return;

		copy_text( m_state.m_mode, mode.c_str( ) );
		copy_text( m_state.m_map, map.c_str( ) );
		m_state.m_phase = stage == 0 ? lobby_phase_t::lobby : lobby_phase_t::game;

		const auto now = static_cast< host_stage_t >( stage );
		if( now == m_stage )
			return;

		m_stage = now;
		if( now == host_stage_t::runs )
			client( ).run_command( join_host );
	}

	// -- the progress --

	void TestSession::finish_maps( std::vector< std::string > maps ) {
		m_maps.clear( );

		for( std::string& map : maps )
			m_maps.push_back( { std::move( map ) } );
	}

	void TestSession::finish_every_map( ) noexcept {
		for( map_t& map : m_maps )
			map.m_finished = true;
	}

	coop_progress_t TestSession::progress( ) const noexcept {
		if( m_maps.empty( ) )
			return coop_progress_t::unknown;

		for( const map_t& map : m_maps ) {
			if( map.m_finished && !MatchLobby::outside_courses( map.m_name.c_str( ) ) )
				return coop_progress_t::kept;
		}

		return coop_progress_t::cleared;
	}

	void TestSession::take_line( const char* line ) {
		const char* name  = std::strstr( line, progress_prefix );
		const char* value = name ? std::strstr( name, " = " ) : nullptr;
		if( !value )
			return;

		name += prefix_length;
		const std::string map( name, value );

		for( map_t& known : m_maps ) {
			if( known.m_name == map )
				known.m_finished = std::atoi( value + 3 ) != 0;
		}
	}

	void TestSession::read_console( ) {
		ConsoleLog* log = game( ).console_log( );
		if( !log )
			return;

		lines_t lines{ m_next_line, m_next_line, {} };
		log->visit( &take_progress_line, &lines );
		m_next_line = lines.m_next;

		// in the order they came.
		for( auto line = lines.m_texts.rbegin( ); line != lines.m_texts.rend( ); ++line )
			take_line( line->c_str( ) );
	}
}
