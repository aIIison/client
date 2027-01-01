#include "values_by_place.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "cm_maps.h"
#include "console.h"
#include "custom_actions/custom_actions.h"
#include "demos/demo_stamps.h"
#include "hud/crosshair.h"
#include "run/run_mode.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::settings {
	namespace {
		// p2sr_test_choice <setting> <value>.
		void test_choice_command( const sdk::CCommand& command ) {
			Config& config = g_client.config( );

			if( !config.set_text( config.find( command.Arg( 1 ) ), command.Arg( 2 ) ) )
				console_print( "[p2sr] test: %s takes no %s\n", command.Arg( 1 ), command.Arg( 2 ) );
		}

		// p2sr_test_crosshair_lock 0|1.
		void test_crosshair_lock_command( const sdk::CCommand& command ) {
			const bool locks = std::strcmp( command.Arg( 1 ), "0" ) != 0;

			g_client.get< ValuesByPlace >( ).set_crosshair_lock( locks );

			console_print( "[p2sr] test: the Crosshair section %s while a map is loaded\n",
			               locks ? "locks" : "stays free" );
		}
	}

	ValuesByPlace::ValuesByPlace( ) : SelfAdding{ "values_by_place", stage_t::start } {
		needs< FeatureSettings >( );
	}

	void ValuesByPlace::install( ) {
		follow_play( "", false, "client start" );

		// the map, the level and the mode.
		listen< &ValuesByPlace::on_map_loaded >( );
		listen< &ValuesByPlace::on_level_start >( );
		listen< &ValuesByPlace::on_level_end >( );
		listen< &ValuesByPlace::on_mode_changed >( );

		// the end of an attempt, which held the crosshair.
		listen< &ValuesByPlace::on_timer_reset >( );
		listen< &ValuesByPlace::on_timer_finish >( );
	}

	void ValuesByPlace::first_frame( ) {
		if( client( ).test_mode( ) ) {
			game( ).add_command( "p2sr_test_crosshair_lock",
			                     "Lock the Crosshair section while a map is loaded, or not (test mode only): "
			                     "p2sr_test_crosshair_lock <0|1>.",
			                     &test_crosshair_lock_command );
			game( ).add_command( "p2sr_test_choice",
			                     "Choose a setting's value by its id, as its list does (test mode only): "
			                     "p2sr_test_choice <setting> <value>.",
			                     &test_choice_command );
		}
	}

	demos::stamp::place_t ValuesByPlace::stamp( const Config& config, const FeatureSettings& rows,
	                                            setting_id_t setting, const exception_t* place,
	                                            const std::string& trigger ) {
		const setting_info_t* info = config.info( setting );
		char                  value[ 32 ]{ };

		std::snprintf( value, sizeof( value ), "%.6g", rows.acting( setting ) );

		const std::string where = place ? place_text( place->m_place ) : std::string{ };

		return { info ? info->m_name : "", value, where, trigger };
	}

	play_t ValuesByPlace::play_at( const char* map, bool started ) const noexcept {
		const game_state_t& state = client( ).game_state( );
		play_t              play{ };

		// the map, and whether it is played in coop.
		play.m_in_level = map && map[ 0 ];
		play.m_coop     = play.m_in_level && ( cm::coop_map( map ) || state.m_coop_role != coop_role_t::none );

		// until the level started, the player may be either colour.
		play.m_blue   = !started || state.m_coop_role == coop_role_t::host;
		play.m_orange = !started || state.m_coop_role == coop_role_t::guest || state.m_splitscreen;

		// the two modes.
		play.m_challenge_mode = state.m_challenge_mode;
		play.m_practice       = client( ).mode( ) == run_mode_t::practice;

		return play;
	}

	void ValuesByPlace::follow_play( const char* map, bool started, const std::string& trigger ) {
		const play_t play = play_at( map, started );

		// the rows that affect gameplay change only where the rules let a place act.
		const condition_t possible      = possible_conditions( play );
		const bool        gameplay_free = gameplay_conditions_free( play );

		const changes_t changes = get< FeatureSettings >( ).set_context( possible, map, gameplay_free );

		stamp_changes( changes, trigger );

		// the keys may do something else here.
		get< custom_actions::CustomActions >( ).place_changed( );
	}

	// a demo records each value by place that starts or stops holding, with what made it.
	void ValuesByPlace::stamp_changes( const changes_t& changes, const std::string& trigger ) {
		demos::DemoStamps& stamps = get< demos::DemoStamps >( );

		for( const auto& change : changes )
			stamps.place_changed(
			    stamp( config( ), get< FeatureSettings >( ), change.m_setting, change.m_place, trigger ) );
	}

	void ValuesByPlace::on_map_loaded( const map_loaded_event_t& event ) {
		follow_play( event.m_map, false, std::string{ "map " } + event.m_map + " loaded" );

		// the crosshair keeps what it has until the map unloads.
		follow_crosshair_lock( true, true );
	}

	void ValuesByPlace::on_level_start( const level_start_event_t& event ) {
		follow_play( event.m_map, true, std::string{ "level " } + event.m_map + " started" );
	}

	void ValuesByPlace::on_level_end( const level_end_event_t& ) {
		// a hold whose key comes up after the level is let go of here.
		FeatureSettings& rows = get< FeatureSettings >( );
		rows.release_holds( );

		// a Run mode attempt keeps its crosshair through the transition.
		if( crosshair_attempt( ) )
			rows.hold_section_places( );

		follow_play( "", false, "level ended" );
		follow_crosshair_lock( false, true );
	}

	void ValuesByPlace::on_mode_changed( const mode_changed_event_t& ) {
		const game_state_t& state = client( ).game_state( );

		// a map that still loads counts as none.
		const char* map     = state.m_loading ? "" : state.m_map;
		const bool  started = map[ 0 ] != '\0';

		follow_play( map, started, std::string{ "mode changed to " } + run_mode_name( client( ).mode( ) ) );
		follow_crosshair_lock( );
	}

	void ValuesByPlace::on_timer_reset( const timer_reset_event_t& ) {
		follow_crosshair_lock( );
	}

	void ValuesByPlace::on_timer_finish( const timer_finish_event_t& ) {
		follow_crosshair_lock( );
	}

	// -- the Crosshair section's lock --

	bool ValuesByPlace::crosshair_attempt( ) const {
		return m_crosshair_lock && client( ).mode( ) == run_mode_t::run && get< run_mode::RunMode >( ).timer_running( );
	}

	void ValuesByPlace::follow_crosshair_lock( bool in_map, bool map_change ) {
		FeatureSettings& rows = get< FeatureSettings >( );

		// a game test switched the lock off.
		if( !m_crosshair_lock ) {
			stamp_changes( rows.release_section_places( ), "crosshair lock off" );
			rows.set_locked_section( nullptr, nullptr );

			return;
		}

		// an attempt that ended in a map lets go at the next map change, one that ended at the menu
		// at once: a map keeps what it loaded with.
		const bool attempt  = crosshair_attempt( );
		const bool may_free = map_change || !in_map;

		if( rows.section_places_held( ) && !attempt && may_free )
			stamp_changes( rows.release_section_places( ), "attempt ended" );

		// lock the section, with why, or free it.
		if( rows.section_places_held( ) )
			rows.set_locked_section( crosshair::section, attempt ? crosshair::attempt_lock_note : crosshair::map_lock_note );
		else if( in_map )
			rows.set_locked_section( crosshair::section, crosshair::map_lock_note );
		else
			rows.set_locked_section( nullptr, nullptr );
	}

	void ValuesByPlace::follow_crosshair_lock( ) {
		const game_state_t& state = client( ).game_state( );

		follow_crosshair_lock( state.m_map[ 0 ] || state.m_loading, false );
	}

	void ValuesByPlace::set_crosshair_lock( bool locks ) {
		m_crosshair_lock = locks;

		// free it now; a lock waits for the next map.
		if( !locks )
			follow_crosshair_lock( );
	}
}
