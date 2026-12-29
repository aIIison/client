#include "playback.h"

#include "boards.h"
#include "bridge/engine_bridge.h"
#include "chamber_watch.h"
#include "client.h"
#include "client/hud_part.h"
#include "client/part_callbacks.h"
#include "demo_files/demo_positions.h"
#include "demos/demo_start.h"
#include "demos/demo_timing.h"
#include "demos/engine_demo_player.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "menus/menu_screen.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// playing a demo with the controls over it, and what they ask of the client.
namespace p2sr::boards {
	PlaybackControls::PlaybackControls( ) : SelfAdding{ "playback", stage_t::menus } {
		needs< menu::MenuScreen >( );
	}

	void PlaybackControls::install( ) {
		if( !install( client_sources( ) ) )
			fail( "the UI refused its document or data" );
	}

	// they show with the client's menus.
	void PlaybackControls::follow( ) {
		set_enabled( get< menu::MenuScreen >( ).on( ) );
	}

	PlaybackControls::sources_t PlaybackControls::client_sources( ) const {
		using demos::DemoStart;
		const bool hud_on = client( ).feature_available( feature_t::hud );

		sources_t sources{ };
		sources.m_context = &client( );

		// where they show, over any demo.
		sources.m_ui      = &ui( );
		sources.m_events  = &events( );
		sources.m_hud     = hud_on ? &client( ).hud( ).m_hud.registry( ) : nullptr;
		sources.m_command = member_callback< &Client::run_command >;

		// they wait until a demo's start is aligned, and open at its tick.
		sources.m_starting    = component_callback< &DemoStart::starting >;
		sources.m_seek_parity = component_callback< &DemoStart::seek_parity >;
		sources.m_jumping     = component_callback< &DemoStart::jump >;
		sources.m_demo_tick   = component_callback< &demos::EngineStartFix::playback_tick >;
		sources.m_demo_ends   = engine_callback< &EngineBridge::demo_ends >;

		// a coop run has a demo from each side.
		sources.m_other_side      = component_callback< &Boards::other_side >;
		sources.m_switch_side     = component_callback< &Boards::switch_side >;
		sources.m_boards_revision = component_callback< &Boards::revision >;

		// a fullgame run has one for each map.
		sources.m_list      = component_callback< &PlaybackControls::fullgame_run_demos >;
		sources.m_list_play = component_callback< &fullgame::FullgameScreen::watch, &DemoWatch::jump >;

		return sources;
	}

	// the maps, times and splits of the fullgame run that plays; 0 when none does.
	std::size_t PlaybackControls::fullgame_run_demos( list_demo_t* list, std::size_t capacity,
	                                                  std::size_t& current ) const {
		const DemoWatch&                watch  = get< fullgame::FullgameScreen >( ).watch( );
		const fullgame::Timer&          timer  = get< fullgame::Timer >( );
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
			const auto&  time = bounds.m_times[ index ];
			list_demo_t& demo = list[ index ];

			fullgame::map_split_name( time.m_map.c_str( ), demo.m_map, sizeof( demo.m_map ) );
			demo.m_ticks = time.m_ticks;
			demo.m_split = timer.watched_split( index );
		}

		current = watch.list_index( );
		return count;
	}

	// -- playing a demo --

	bool PlaybackControls::play( const char* path, const char* title ) {
		// the controls learn the title and the length before it plays.
		set_demo( path, title );

		if( !play_file( path ) )
			return false;

		// the timer follows a challenge mode demo's run once its start is aligned.
		get< demos::DemoStart >( ).play( path );

		return true;
	}

	// a coop demo plays from an evened-out copy (demos/demo_timing.h).
	bool PlaybackControls::play_file( const char* path ) {
		const std::string file = demos::even_demo( path, client( ).user_data( ) + "/demo_cache" );

		if( !game( ).play_demo( file.c_str( ) ) )
			return false;

		m_values.read( file );
		return true;
	}

	// the controls, the timer and the browser behind them stay with the run.
	bool PlaybackControls::play_other_side( const char* path, const char* title ) {
		// where is this moment in the other demo?
		std::vector< demos::server_tick_t > ticks;
		demos::read_server_ticks_file( path, ticks );

		const std::int32_t tick = demos::demo_tick_at( ticks, client( ).game_state( ).m_tick );

		if( tick < 0 || !play_file( path ) )
			return false;

		// the watch goes on, from that moment.
		get< ChamberWatch >( ).watch( ).keep( );
		switch_demo( path, title, tick );

		return true;
	}

	player_state_t PlaybackControls::player( ) {
		if( !own_demo( ) )
			return { };

		return m_values.at( get< demos::EngineStartFix >( ).playback_tick( ) );
	}
}
