#pragma once

// a fullgame run in a game made here.

#include "events.h"
#include "fake_game/test_client.h"
#include "fullgame/fullgame.h"
#include "game_maps.h"
#include "hud_test_support.h"
#include "run/run_mode.h"
#include "store.h"
#include "test_support.h"
#include "timer_test_support.h"

#include <cstdio>
#include <cstring>

namespace p2sr::tests {
	// the category by its id, the experimental ones included.
	inline const fullgame::category_t* any_category( const char* id ) {
		return fullgame::find_category( id, true );
	}

	// the full game timer beside the chambers' one, in a game where a run counts.
	inline bool start_fullgame_timer( TestClient& client ) {
		return start_timer( client ) && client.start< fullgame::Timer >( );
	}

	inline constexpr std::uint32_t cheats_bit = run_mode::reason_bit( run_mode::reason_t::cheats );

	// drives a fullgame Timer with the event sequences the engine bridge
	// fires in a run: loads, level starts and ends, entity inputs, frames.
	struct fullgame_rig_t : hud_world_t {
		FakeGame&        m_game{ m_test_client.game( ) };
		Store&           m_store{ m_client.store( ) };
		fullgame::Timer& m_timer{ m_client.get< fullgame::Timer >( ) };

		~fullgame_rig_t( ) {
			stop( );
			m_store.close( );
		}

		// without a folder its store stays closed.
		bool install( const char* folder = nullptr ) {
			m_state.m_interval_per_tick = default_interval_per_tick;

			return ( !folder || m_store.open( folder ) ) && start_fullgame_timer( m_test_client );
		}

		void split_by_chapter( bool chapters ) {
			m_config.set_toggle( m_config.find( fullgame::chapter_splits_setting ), chapters );
		}

		// Run mode sees it in the next frame, and the timer in the one after it.
		void set_cheats( bool on ) {
			m_game.set_variable( "sv_cheats", on ? "1" : "0" );
		}

		// a frame at this tick; frame time only counts between levels.
		void frame( std::int32_t tick, float frame_time = 1.0f / 60.0f ) {
			m_state.m_tick = tick;
			hud_world_t::frame( frame_time );
		}

		// a map loads (with frames on the loading screen that must not
		// count), then its level starts at tick.
		void load( const char* map, std::int32_t tick ) {
			m_state.m_loading = true;
			frame( 7, 4.0f );
			std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
			m_events.dispatch( map_loaded_event_t{ map } );
			frame( 3, 2.0f );
			m_state.m_loading = false;
			m_events.dispatch( level_start_event_t{ map, tick } );
			frame( tick );
		}

		void level_end( std::int32_t tick ) {
			frame( tick );
			m_events.dispatch( level_end_event_t{ m_state.m_map, tick } );
		}

		void input( const char* target, const char* input, const char* parameter, std::int32_t tick ) {
			frame( tick );
			m_events.dispatch( entity_input_event_t{ target, "logic_relay", input, parameter, tick } );
		}

		// the store's writes land on its worker; reopening waits for them.
		bool flush( const char* folder ) {
			m_store.close( );
			return m_store.open( folder );
		}
	};

	// goes through the maps between the one that runs and map, in no time, so the run skips none.
	inline void pass_maps_to( fullgame_rig_t& rig, const char* map ) {
		const cm_map_t* maps  = game_maps( );
		std::size_t     place = 0;

		while( place < game_map_count && std::strcmp( maps[ place ].m_file, rig.m_state.m_map ) != 0 )
			++place;

		for( ++place; place < game_map_count && std::strcmp( maps[ place ].m_file, map ) != 0; ++place ) {
			rig.load( maps[ place ].m_file, 0 );
			rig.level_end( 0 );
		}
	}

	// the timer's split at index has that name and time.
	inline bool split_is( const fullgame::Timer& timer, std::size_t index, const char* name, std::int32_t ticks ) {
		return index < timer.split_count( ) && std::strcmp( timer.splits( )[ index ].m_split.m_name, name ) == 0 &&
		       timer.splits( )[ index ].m_split.m_ticks == ticks;
	}

	// the level's end video starts at tick.
	inline void transition( fullgame_rig_t& rig, std::int32_t tick ) {
		rig.frame( tick );
		rig.m_events.dispatch( coop_level_transition_event_t{ rig.m_state.m_map, tick } );
	}
}
