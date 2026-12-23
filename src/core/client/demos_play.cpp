#include "demos_part.h"

#include "cm_maps.h"
#include "demo_files/demo_positions.h"
#include "demos/demo_timing.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "shell.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// watching demos: the way back from one, the playback controls, the Demos screen and the PB demos.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto boards_callback = member_callback< &Client::menus, &MenusPart::m_boards, function >;

		template < auto function >
		constexpr auto start_callback = demos_callback< &DemosPart::m_demo_start, function >;

		bool open_folder( void*, const char* folder ) {
			return os::open_folder( folder );
		}
	}

	// -- back from a demo --

	void DemosPart::install_watch( ) {
		boards::DemoWatch::sources_t sources{ };
		sources.m_context   = m_client;
		sources.m_events    = &m_client->events( );
		sources.m_play      = demos_callback< &DemosPart::play_demo >;
		sources.m_back      = demos_callback< &DemosPart::return_from_demo >;
		sources.m_demo_ends = engine_callback< &EngineBridge::demo_ends >;

		m_cm_watch.install( sources );
	}

	// the browser again, or the list of the session whose finish panel played the demo.
	void DemosPart::return_from_demo( ) {
		cm::CmFinishScreen& finish = m_client->menus( ).m_cm_finish;

		// the chamber the panel showed; none when it wasn't an official one.
		const std::int32_t index = finish.view( ).m_index;
		const char*        map   = index >= 0 ? cm_maps[ index ].m_file : nullptr;

		open_chamber_list( finish.take_watch_list( ), map );
	}

	void DemosPart::open_chamber_list( cm::chamber_list_t list, const char* map ) {
		// a session from the Practice screen goes back to its chamber there.
		if( list == cm::chamber_list_t::practice && m_client->menus( ).m_practice.open_at( map ) )
			return;

		// any other goes to the browser.
		m_client->menus( ).m_cm.open( );
	}

	// -- the playback controls --

	void DemosPart::install_playback( ) {
		const bool installed = m_playback.install( playback_sources( ) );

		m_client->require( installed, "the playback controls couldn't start: the UI refused their document or data" );
	}

	boards::PlaybackControls::sources_t DemosPart::playback_sources( ) {
		const bool hud_on = m_client->feature_available( feature_t::hud );

		boards::PlaybackControls::sources_t sources{ };
		sources.m_context = m_client;

		// where they show, over any demo.
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_hud     = hud_on ? &m_client->hud( ).m_hud.registry( ) : nullptr;
		sources.m_command = member_callback< &Client::run_command >;

		// they wait until a demo's start is aligned, and open at its tick.
		sources.m_starting    = start_callback< &demos::DemoStart::starting >;
		sources.m_seek_parity = start_callback< &demos::DemoStart::seek_parity >;
		sources.m_jumping     = start_callback< &demos::DemoStart::jump >;
		sources.m_demo_tick = demos_callback< &DemosPart::m_demo_start_engine, &demos::EngineStartFix::playback_tick >;
		sources.m_demo_ends = engine_callback< &EngineBridge::demo_ends >;

		// a coop run has a demo from each side.
		sources.m_other_side      = boards_callback< &boards::Boards::other_side >;
		sources.m_switch_side     = boards_callback< &boards::Boards::switch_side >;
		sources.m_boards_revision = boards_callback< &boards::Boards::revision >;

		// a fullgame run has one for each map.
		sources.m_list      = demos_callback< &DemosPart::fullgame_run_demos >;
		sources.m_list_play = member_callback< &Client::menus, &MenusPart::m_fullgame_menu,
		                                       &fullgame::FullgameScreen::watch, &boards::DemoWatch::jump >;

		return sources;
	}

	// the maps, times and splits of the fullgame run that plays; 0 when none does.
	std::size_t DemosPart::fullgame_run_demos( boards::list_demo_t* list, std::size_t capacity, std::size_t& current ) {
		const boards::DemoWatch&        watch  = m_client->menus( ).m_fullgame_menu.watch( );
		const fullgame::Timer&          timer  = m_client->run( ).m_fullgame;
		const fullgame::watch_bounds_t& bounds = timer.watched_bounds( );

		// does a run play, and does the timer follow it?
		if( !watch.waiting( ) || !timer.watching( ) )
			return 0;

		// the timer has to follow this very list.
		if( watch.list_size( ) != bounds.m_times.size( ) )
			return 0;

		// one entry for each demo.
		const std::size_t count = std::min( capacity, bounds.m_times.size( ) );

		for( std::size_t index = 0; index < count; ++index ) {
			const auto&          time = bounds.m_times[ index ];
			boards::list_demo_t& demo = list[ index ];

			fullgame::map_split_name( time.m_map.c_str( ), demo.m_map, sizeof( demo.m_map ) );
			demo.m_ticks = time.m_ticks;
			demo.m_split = timer.watched_split( index );
		}

		current = watch.list_index( );
		return count;
	}

	// -- the Demos screen --

	void DemosPart::install_screen( ) {
		demos::DemosScreen::sources_t sources{ };

		// what it lists.
		sources.m_ui     = &m_client->ui( );
		sources.m_store  = &m_client->store( );
		sources.m_events = &m_client->events( );
		sources.m_folder = m_demo_folder.c_str( );

		// its buttons.
		sources.m_actions.m_context     = m_client;
		sources.m_actions.m_play        = demos_callback< &DemosPart::play_demo >;
		sources.m_actions.m_delete      = demos_callback< &DemosPart::m_demos, &demos::Demos::delete_demo >;
		sources.m_actions.m_open_folder = &open_folder;

		const bool installed = m_demos_screen.install( sources );

		m_client->require( installed, "the Demos screen couldn't start: the UI refused its document or data" );
	}

	// -- playing a demo --

	bool DemosPart::play_demo( const char* path, const char* title ) {
		// the controls learn the title and the length before it plays.
		m_playback.set_demo( path, title );

		// a coop demo plays from an evened-out copy (demos/demo_timing.h).
		const std::string file = demos::even_demo( path, m_client->user_data( ) + "/demo_cache" );

		if( !m_client->game( ).m_engine.play_demo( file.c_str( ) ) )
			return false;

		// the timer follows a challenge mode demo's run once its start is aligned.
		m_demo_start.play( path );
		m_demo_values.read( file );

		return true;
	}

	// the same run from the partner's side, on from the same moment. the controls,
	// the timer and the browser behind them stay with the run.
	bool DemosPart::switch_demo( const char* path, const char* title ) {
		// where is this moment in the other demo?
		std::vector< demos::server_tick_t > ticks;
		demos::read_server_ticks_file( path, ticks );

		const std::int32_t tick = demos::demo_tick_at( ticks, m_client->game_state( ).m_tick );

		if( tick < 0 )
			return false;

		// play it.
		const std::string file = demos::even_demo( path, m_client->user_data( ) + "/demo_cache" );

		if( !m_client->game( ).m_engine.play_demo( file.c_str( ) ) )
			return false;

		// the watch goes on, from that moment.
		m_demo_values.read( file );
		m_cm_watch.keep( );
		m_playback.switch_demo( path, title, tick );

		return true;
	}

	// -- the PB demos on this computer --

	// a chamber's newest one.
	bool DemosPart::local_pb( const char* map, demo_t& pb ) const {
		// the map's demos, the newest first.
		std::vector< demo_t > found( 64 );
		const std::size_t     count = m_client->store( ).demos( map, found.data( ), found.size( ) );

		for( std::size_t index = 0; index < count; ++index ) {
			const demo_t& demo = found[ index ];

			// a fullgame run's demos are in their run's folder, and no chamber's.
			const bool in_folder = std::strchr( demo.m_file, '/' ) != nullptr;

			if( !demo.m_pb || in_folder )
				continue;

			pb = demo;
			return true;
		}

		return false;
	}

	bool DemosPart::play_local_pb( const char* map ) {
		demo_t demo{ };

		if( !local_pb( map, demo ) )
			return false;

		// the chamber's name, or the map's when it is no chamber.
		const cm_map_t* chamber = find_cm_map( map );
		const char*     name    = chamber ? chamber->m_name : map;

		char time[ 24 ];
		timer::format_time( demo.m_ticks, time, sizeof( time ) );

		// the title on the playback controls.
		char title[ 128 ];
		std::snprintf( title, sizeof( title ), "%s \xC2\xB7 your PB on this computer \xC2\xB7 %s", name, time );

		const std::string path = m_demo_folder + "/" + demo.m_file;

		return m_cm_watch.play( path.c_str( ), title );
	}
}
