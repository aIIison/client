#pragma once

#include "boards/boards.h"
#include "boards/chamber_watch.h"
#include "boards/playback.h"
#include "config.h"
#include "demos/demos.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "fake_game/fake_display.h"
#include "files.h"
#include "leaderboard.h"
#include "leaderboard_test_support.h"
#include "menus/menu_screen.h"
#include "private_member.h"
#include "run/timer.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "timer_test_support.h"
#include "triggers/triggers.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

// what the test files split from test_boards.cpp share.
namespace p2sr::tests {
	// a board of count places, each runner's profile "1000<place>".
	inline std::vector< leaderboard::board_entry_t > long_board( std::size_t count ) {
		std::vector< leaderboard::board_entry_t > entries( count );

		for( std::size_t place = 0; place < count; ++place ) {
			leaderboard::board_entry_t& entry = entries[ place ];
			entry                             = { };
			entry.m_rank                      = static_cast< std::int32_t >( place + 1 );
			entry.m_score                     = static_cast< std::int32_t >( 2000 + place );
			entry.m_runner_count              = 1;
			std::snprintf( entry.m_runners[ 0 ].m_profile, sizeof( entry.m_runners[ 0 ].m_profile ), "1000%u",
			               static_cast< unsigned >( place + 1 ) );
			std::snprintf( entry.m_runners[ 0 ].m_name, sizeof( entry.m_runners[ 0 ].m_name ), "runner %u",
			               static_cast< unsigned >( place + 1 ) );
			entry.m_runners[ 0 ].m_demo_id = place % 2 == 0 ? static_cast< std::int64_t >( 500 + place ) : 0;
		}

		return entries;
	}

	// a board of runs on new boards' changelogs: place n has changelog
	// 7000 + n.
	inline std::vector< leaderboard::board_entry_t > changelog_board( std::size_t count ) {
		auto board = long_board( count );

		for( std::size_t place = 0; place < count; ++place )
			board[ place ].m_runners[ 0 ].m_changelog_id = static_cast< std::int64_t >( 7000 + place );

		return board;
	}

	// a coop board of count runs: each player has a demo (700 + 2 * place, the second one more) and the
	// second a YouTube video; roles says whether the board knows who was blue (the first) and orange.
	inline std::vector< leaderboard::board_entry_t > coop_board( std::size_t count, bool roles ) {
		std::vector< leaderboard::board_entry_t > entries( count );

		for( std::size_t place = 0; place < count; ++place ) {
			leaderboard::board_entry_t& entry = entries[ place ];
			entry                             = { };
			entry.m_rank                      = static_cast< std::int32_t >( place + 1 );
			entry.m_score                     = static_cast< std::int32_t >( 3000 + place );
			entry.m_runner_count              = 2;
			entry.m_roles                     = roles;

			for( std::size_t runner = 0; runner < 2; ++runner ) {
				leaderboard::runner_t& who = entry.m_runners[ runner ];
				std::snprintf( who.m_profile, sizeof( who.m_profile ), "3000%u%u", static_cast< unsigned >( place + 1 ),
				               static_cast< unsigned >( runner ) );
				std::snprintf( who.m_name, sizeof( who.m_name ), "%s %u", runner == 0 ? "blue" : "orange",
				               static_cast< unsigned >( place + 1 ) );
				who.m_demo_id = static_cast< std::int64_t >( 700 + 2 * place + runner );
			}
		}

		return entries;
	}

	// --- the boards over the leaderboard, with a fake network ---

	struct fake_boards_network_t {
		bool             m_online{ true };
		std::atomic_bool m_slow{ };  // an answer stays out until this is off again, or its request is cancelled
		std::atomic_int  m_requests{ };
		std::string      m_last_url;
		std::string      m_urls;     // every URL asked for, one per line
		std::string      m_demo;     // what a demo download sends; empty: a few bytes that are no demo
		std::string      m_missing;  // a part of the URL no answer exists for

		// what /changelog/<m_segments_id>/segments sends; every other run's is "null".
		std::string m_segments;
		std::string m_segments_id;
	};

	inline os::http_response_t boards_transport( void* context, const os::http_request_t& request ) {
		auto* network = static_cast< fake_boards_network_t* >( context );
		++network->m_requests;
		network->m_last_url = request.m_url;
		network->m_urls += std::string{ request.m_url } + "\n";

		os::http_response_t response{ };

		while( network->m_slow ) {
			if( *request.m_cancel ) {
				response.m_status = os::http_status_t::cancelled;
				return response;
			}

			std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
		}

		if( !network->m_online ) {
			response.m_status = os::http_status_t::network_error;
			return response;
		}

		// the body depends on what the URL asks for.
		const std::string url{ request.m_url };
		std::string       body;

		if( !network->m_missing.empty( ) && url.find( network->m_missing ) != std::string::npos )
			body.clear( );
		else if( url.find( "/map/sp/" ) != std::string::npos )
			body = fixture( "map_sp_47458.json" );
		else if( url.find( "/map/coop/" ) != std::string::npos )
			body = fixture( "map_coop_47825.json" );
		else if( url.find( "/demos/" ) != std::string::npos )
			body = network->m_demo.empty( ) ? std::string( "HL2DEMO\0demo body", 17 ) : network->m_demo;
		else if( url.find( "/segments" ) != std::string::npos )
			body = !network->m_segments.empty( ) &&
			               url.find( "/changelog/" + network->m_segments_id + "/segments" ) != std::string::npos
			           ? network->m_segments
			           : std::string{ "null" };
		else if( url.find( "/profile/scores/" ) != std::string::npos )
			body = fixture( "profile_scores.json" );
		else if( url.find( "/profile/points_peak/" ) != std::string::npos )
			body = R"({"overall":{"points":21161.7,"date":"2024-06-10"}})";
		else if( url.find( "/profile/" ) != std::string::npos )
			body = fixture( "profile_standing.json" );
		else if( url.find( "/changelog?" ) != std::string::npos && url.find( "chamber=47756" ) != std::string::npos )
			body = fixture( "changelog_sp_47756.json" );
		else if( url.find( "/changelog?" ) != std::string::npos && url.find( "chamber=52740" ) != std::string::npos )
			body = fixture( "changelog_coop_52740.json" );

		// nothing to send is a 404.
		if( body.empty( ) ) {
			response.m_status = os::http_status_t::http_error;
			response.m_code   = 404;

			return response;
		}

		// else the whole body at once. who doesn't take it stops the download.
		if( !request.m_sink( request.m_sink_context, body.data( ), body.size( ) ) ) {
			response.m_status = os::http_status_t::cancelled;
			return response;
		}

		response.m_status   = os::http_status_t::ok;
		response.m_code     = 200;
		response.m_received = body.size( );

		return response;
	}

	inline std::atomic< std::int64_t > g_board_now{ };

	inline std::int64_t board_clock( void* ) {
		return g_board_now;
	}

	// polls the way the frame listener does until done( ) holds.
	template < typename done_t >
	bool wait_until( boards::Boards& boards, done_t done ) {
		for( int attempt = 0; attempt < 500 && !done( ); ++attempt ) {
			boards.poll( );

			if( !done( ) )
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
		}

		return done( );
	}

	// polls the way the frame listener does until the revision moves.
	inline bool wait_revision( boards::Boards& boards, std::uint32_t revision ) {
		for( int attempt = 0; attempt < 500 && boards.revision( ) == revision; ++attempt ) {
			boards.poll( );

			if( boards.revision( ) == revision )
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
		}

		return boards.revision( ) != revision;
	}

	// the title of the demo the controls play, or will once it shows; and whether the first start imports.
	inline char ( boards::PlaybackControls::*g_playing_title )[ 256 ]{ };
	inline char ( boards::PlaybackControls::*g_coming_title )[ 256 ]{ };
	inline bool boards::Boards::* g_imports_first{ };

	template struct private_member_t< g_playing_title, &boards::PlaybackControls::m_title >;
	template struct private_member_t< g_coming_title, &boards::PlaybackControls::m_next_title >;
	template struct private_member_t< g_imports_first, &boards::Boards::m_imports_first >;

	struct boards_rig_t {
		TempFolder            m_folder{ "boards" };
		TestClient            m_client;
		FakeDisplay           m_display{ m_client.client( ) };
		FakeGame&             m_game{ m_client.game( ) };
		Store&                m_store{ m_client.store( ) };
		Config&               m_config{ m_client.config( ) };
		Events&               m_events{ m_client.events( ) };
		timer::Timer&         m_timer{ m_client.get< timer::Timer >( ) };
		fake_boards_network_t m_network;
		Leaderboard&          m_leaderboard{ m_client.get< Leaderboard >( ) };
		boards::Boards&       m_boards{ m_client.get< boards::Boards >( ) };

		// the boards' worker ends before the network it asks.
		~boards_rig_t( ) {
			m_client.stop( );
		}

		bool start( ) {
			return start( m_folder.path( ) );
		}

		// with the store in this folder, and a leaderboard over the fake network.
		bool start( const char* folder ) {
			g_board_now = static_cast< std::int64_t >( std::time( nullptr ) );
			m_client.set_user_data( folder );

			if( !m_store.open( folder ) )
				return false;

			m_leaderboard.set_transport( boards_transport, &m_network );
			m_leaderboard.set_clock( board_clock, nullptr );

			// an import would ask for more than the tests count.
			m_boards.*g_imports_first = false;

			return start_boards( );
		}

		bool start_boards( ) {
			return m_client.start< Leaderboard, boards::Boards >( );
		}

		// and what plays the demos that they download.
		bool start_watching( ) {
			return m_client.start< menu::MenuScreen, demos::EngineDemoRecorder, demos::Demos, boards::PlaybackControls,
			                       boards::ChamberWatch >( );
		}

		// the demo that the game was asked for last, "" for none.
		std::string played( ) const {
			const std::vector< std::string >& demos = m_game.m_played;
			return demos.empty( ) ? std::string{ } : demos.back( );
		}

		// whether that is this file, under this title.
		bool plays( const char* file, const char* title ) const {
			const boards::PlaybackControls& controls = m_client.get< boards::PlaybackControls >( );
			const char* const               coming   = controls.*g_coming_title;
			const std::string               shown    = coming[ 0 ] ? coming : controls.*g_playing_title;

			return played( ).find( file ) != std::string::npos && shown.find( title ) != std::string::npos;
		}

		// a timer on a map, comparing against the runs of these boards.
		bool start_timer( const char* map ) {
			if( !tests::start_timer( m_client ) )
				return false;

			m_events.dispatch( map_loaded_event_t{ map } );

			return true;
		}
	};

	// --- the run compared against ---

	// the board run's splits through Boards::board_run, as the timer asks:
	// their count, and its time (no_time without a run).
	inline std::size_t run_splits( boards::Boards& boards, const char* map, timer::comparison_t comparison,
	                               std::int32_t& ticks, split_t* splits, std::size_t capacity ) {
		timer::board_run_t run{ };
		run.m_splits         = splits;
		run.m_split_capacity = capacity;
		boards.board_run( map, comparison, run );
		ticks = run.m_ticks;

		return run.m_split_count;
	}

	// --- the boards' own splits ---

	// the shipped Ricochet set: a load start, three entity splits (no
	// demo replays them), a zone split and the flags stop.
	inline bool ricochet_set( triggers::trigger_set_t& set ) {
		const std::string text =
		    read_text( fixture_path( "../src/features/triggers/base/sp_a2_ricochet.triggers.json" ) );
		std::string error;

		return triggers::read_set( text.data( ), text.size( ), set, error );
	}

	// Ricochet's set as the player's own file, so the worker finds it.
	inline bool write_ricochet_set( const char* folder ) {
		triggers::trigger_set_t set;

		if( !ricochet_set( set ) )
			return false;

		const std::string path = triggers::user_path( folder, "sp_a2_ricochet" );
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

		return write_file( path, triggers::write_set( set ) );
	}

	// the network has segments for the changelog of the first place, and a walking demo for every run.
	inline void serve_ricochet( boards_rig_t& rig ) {
		rig.m_network.m_segments    = fixture( "segments_264232.json" );
		rig.m_network.m_segments_id = "7000";
		rig.m_network.m_demo        = walking_demo( "sp_a2_ricochet" );
		rig.m_boards.set_board( "sp_a2_ricochet", changelog_board( 20 ), board_status_t::ok,
		                        leaderboard::source_t::new_boards, g_board_now );
	}

	// room for what the boards give of a run: its splits and its path.
	struct run_room_t {
		split_t             m_splits[ 8 ]{ };
		timer::path_point_t m_points[ 64 ]{ };
		timer::board_run_t  m_run{ };

		// empties the run over the room.
		timer::board_run_t& clear( ) {
			m_run                  = { };
			m_run.m_splits         = m_splits;
			m_run.m_split_capacity = 8;
			m_run.m_path           = m_points;
			m_run.m_path_capacity  = 64;

			return m_run;
		}

		// asks for Ricochet's run of the comparison, the way the timer does.
		bool ask( boards::Boards& boards, timer::comparison_t comparison ) {
			return boards.board_run( "sp_a2_ricochet", comparison, clear( ) );
		}
	};
}
