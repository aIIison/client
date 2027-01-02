#include "tests.h"

#include "boards/playback.h"
#include "bridge/coop_logic.h"
#include "config.h"
#include "demos/demo_values.h"
#include "events.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_connection.h"
#include "hud/hud_editor.h"
#include "hud/hud_inputs.h"
#include "hud/hud_jump_stats.h"
#include "hud/hud_layout.h"
#include "hud/hud_picker.h"
#include "hud/hud_strafe_sync.h"
#include "hud_test_support.h"
#include "test_support.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a press lit for at least the hold, a long one exactly as long as
		// held, and hold 0 exactly as the commands say.
		bool test_hold_key( ) {
			hud::key_hold_t key{ };

			const bool one_tick = hud::hold_key( key, true, 0.0, 0.1 ) && hud::hold_key( key, false, 0.016, 0.1 ) &&
			                      hud::hold_key( key, false, 0.099, 0.1 ) && !hud::hold_key( key, false, 0.1, 0.1 );

			// held for 0.5 s: lit until released, not one hold past it.
			key                   = { };
			const bool long_press = hud::hold_key( key, true, 1.0, 0.1 ) && hud::hold_key( key, true, 1.5, 0.1 ) &&
			                        !hud::hold_key( key, false, 1.516, 0.1 );

			// a second press restarts the hold.
			key              = { };
			const bool again = hud::hold_key( key, true, 2.0, 0.1 ) && hud::hold_key( key, false, 2.05, 0.1 ) &&
			                   hud::hold_key( key, true, 2.08, 0.1 ) && hud::hold_key( key, false, 2.17, 0.1 ) &&
			                   !hud::hold_key( key, false, 2.181, 0.1 );

			key              = { };
			const bool exact = hud::hold_key( key, true, 3.0, 0.0 ) && !hud::hold_key( key, false, 3.016, 0.0 );

			return one_tick && long_press && again && exact;
		}

		// a player in a level, whose HUD has the inputs.
		struct inputs_rig_t : hud_world_t {
			bool start( const char* user_data = nullptr ) {
				if( !hud_world_t::start( user_data ) )
					return false;

				m_state.m_map[ 0 ]          = 'x';
				m_state.m_player.m_known    = true;
				m_state.m_interval_per_tick = default_interval_per_tick;

				return m_hud.registry( ).set_visible( find( "inputs" ), true );
			}

			// the inputs element's shortest press, in the selected layout.
			bool set_hold( std::int32_t milliseconds ) {
				hud::HudRegistry& registry = m_hud.registry( );
				const std::size_t index    = find( "inputs" );

				return registry.set_value( index, registry.options( index ).find( "hold" ), milliseconds );
			}

			// one frame at 60 fps; jump in this frame's commands only.
			bool frame( bool jump ) {
				m_state.m_player.m_buttons_seen = jump ? sdk::IN_JUMP : 0u;
				hud_world_t::frame( 1.0f / 60.0f );

				return key_lit( "key_jump" );
			}
		};

		// with every element off, a frame feeds the HUD's documents nothing; an element shown again gets its values on
		// its first frame.
		bool test_hidden_elements_unfed( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );

			for( std::size_t index = 0; index < registry.count( ); ++index )
				registry.set_visible( index, false );

			rig.frame( false );

			// the player moves and jumps.
			const std::uint64_t before      = rig.pushes( );
			rig.m_state.m_player.m_velocity = { 300.0f, 400.0f, 0.0f };
			rig.frame( true );
			const bool unfed = rig.pushes( ) == before && shown_speed( rig.m_hud ) == 500;

			// the velocity again: its three axes at once, the inputs still nothing.
			const bool shown = registry.set_visible( rig.find( "velocity" ), true );
			rig.frame( false );
			const bool fed = shown && rig.pushes( ) > before && rig.pushes_of< hud::InputsElement >( ) == 0;

			if( !unfed || !fed )
				std::printf( "  unfed=%d fed=%d pushes %llu -> %llu\n", unfed, fed,
				             static_cast< unsigned long long >( before ), static_cast< unsigned long long >( rig.pushes( ) ) );

			return unfed && fed;
		}

		// the frames a one-command press stays lit, the press frame included.
		int lit_frames( inputs_rig_t& rig ) {
			if( !rig.frame( true ) )
				return 0;

			int frames = 1;
			while( frames < 100 && rig.frame( false ) )
				++frames;

			return frames;
		}

		// a jump pressed and let go between two frames (a scroll wheel) still lights the key: for the
		// default 100 ms, six or seven frames at 60 fps, as float rounding falls.
		bool test_one_command_jump( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			const int by_default = lit_frames( rig );

			// 0: exactly the frame whose commands had it.
			if( !rig.set_hold( 0 ) )
				return false;

			const int exact = lit_frames( rig );

			// 250 ms: fifteen frames.
			if( !rig.set_hold( 250 ) )
				return false;

			const int longer = lit_frames( rig );

			return by_default >= 6 && by_default <= 7 && exact == 1 && longer >= 15 && longer <= 16;
		}

		// the old shortest-press setting moves once into every layout whose option is still the default,
		// and goes back to its default; a layout already changed keeps its value.
		bool test_inputs_hold_moved( ) {
			TempFolder   folder{ "hud_inputs_hold" };
			inputs_rig_t rig;

			const setting_id_t old =
			    rig.m_config.add( { "hud_inputs_hold", "client", "HUD", "Inputs: shortest press shown", "Old.",
			                        setting_type_t::integer, 100.0, 0.0, 1000.0, nullptr } );
			if( old == invalid_setting || !rig.m_config.set_integer( old, 250 ) ||
			    !rig.start( folder.path( ) ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t inputs   = element_index( registry, "inputs" );

			const std::size_t hold   = registry.options( inputs ).find( "hold" );
			bool              passed = inputs < registry.count( ) && rig.m_config.integer( old ) == hud::default_input_hold_ms;

			for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
				passed = passed && registry.values( inputs, static_cast< hud::layout_id_t >( layout ) )[ hold ] == 250;

			// 250 ms: fifteen frames.
			passed = passed && lit_frames( rig ) >= 15 && lit_frames( rig ) <= 16;
			rig.stop( );

			// a second start reads it from hud_layouts.json and moves nothing more.
			passed = passed && rig.start( folder.path( ) ) && registry.values( inputs, hud::layout_id_t::practice )[ hold ] == 250 &&
			         rig.m_config.integer( old ) == hud::default_input_hold_ms;

			return passed;
		}

		// held keys show as before, from m_buttons alone (a state without
		// m_buttons_seen), and the hold never lights a key nobody pressed.
		bool test_held_keys( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			rig.m_state.m_player.m_buttons = sdk::IN_FORWARD | sdk::IN_DUCK;
			rig.frame( false );
			const bool held = key_lit( "key_forward" ) && key_lit( "key_duck" ) && !key_lit( "key_left" ) &&
			                  !key_lit( "key_jump" );

			// released after ten frames: off once the hold from the press start is over.
			for( int frame = 0; frame < 10; ++frame )
				rig.frame( false );

			rig.m_state.m_player.m_buttons = 0;
			rig.frame( false );

			return held && !key_lit( "key_forward" ) && !key_lit( "key_duck" );
		}

		// a tap of use lights its key like the others', and a layout saved before the key had an option shows it, with
		// its other options as they were.
		bool test_use_key( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			// one frame of use, then nothing.
			rig.m_state.m_player.m_buttons = sdk::IN_USE;
			rig.frame( false );
			const bool pressed = key_lit( "key_use" ) && !key_lit( "key_jump" );

			rig.m_state.m_player.m_buttons = 0;
			rig.frame( false );
			const bool still_lit = key_lit( "key_use" );

			for( int frame = 0; frame < 10; ++frame )
				rig.frame( false );

			const bool released = !key_lit( "key_use" );

			// the older layout.
			const hud::HudRegistry&   registry = rig.m_hud.registry( );
			const hud::option_table_t options  = registry.options( element_index( registry, "inputs" ) );
			hud::placement_t          placement{ };
			hud::option_values_t      values{ };

			const bool read = hud::parse_setting( "1 bottom 0 -0.044 movement=0 mouse=0 hold=250", options, placement,
			                                      values );
			const bool kept = values[ options.find( "movement" ) ] == 0 && values[ options.find( "mouse" ) ] == 0 &&
			                  values[ options.find( "hold" ) ] == 250 && values[ options.find( "duck" ) ] == 1;
			const bool shown = values[ options.find( "use" ) ] == 1;

			return pressed && still_lit && released && read && kept && shown;
		}

		// one recorded tick of the player for the movement stats.
		struct recorded_tick_t {
			std::int32_t m_tick;
			bool         m_grounded;
			vector_t     m_position;
			vector_t     m_velocity;
			float        m_yaw;
			float        m_side_move;
		};

		player_state_t player_at( const recorded_tick_t& tick ) {
			player_state_t player{ };
			player.m_known     = true;
			player.m_grounded  = tick.m_grounded;
			player.m_position  = tick.m_position;
			player.m_velocity  = tick.m_velocity;
			player.m_angles    = { 0.0f, tick.m_yaw, 0.0f };
			player.m_side_move = tick.m_side_move;

			return player;
		}

		// a recorded jump at 300 u/s: two ticks turning right with the right key, one with the left, one
		// with neither, landing 50 units away. its sync is 2 of 3 ticks.
		constexpr recorded_tick_t recorded_jump[]{
		    { 100, true, { 0.0f, 0.0f, 0.0f }, { 290.0f, 0.0f, 0.0f }, 0.0f, 0.0f },
		    { 101, false, { 5.0f, 0.0f, 3.6f }, { 300.0f, 0.0f, 200.0f }, -1.0f, 1.0f },
		    { 102, false, { 10.0f, 0.0f, 6.0f }, { 306.0f, 0.0f, 190.0f }, -2.0f, 1.0f },
		    { 103, false, { 15.0f, 0.0f, 8.0f }, { 310.0f, 0.0f, 20.0f }, -3.0f, -1.0f },
		    { 104, false, { 20.0f, 0.0f, 7.5f }, { 312.0f, 0.0f, -30.0f }, -3.0f, 0.0f },
		    { 105, true, { 30.0f, 40.0f, 0.0f }, { 280.0f, 0.0f, 0.0f }, -3.0f, 0.0f },
		};

		// the tracker shows nothing before a jump lands but the live sync; a tick seen again changes nothing,
		// and a ledge, a tick back in time or an unknown player is no jump.
		bool test_jump_tracker( ) {
			static_assert( std::is_trivially_copyable_v< hud::JumpTracker >,
			               "the tracker is plain data: following a tick never allocates" );

			hud::JumpTracker tracker;
			bool             changed[ 6 ]{ };
			std::int32_t     live[ 6 ]{ };

			for( std::size_t at = 0; at < 6; ++at ) {
				changed[ at ] = tracker.sample( player_at( recorded_jump[ at ] ), recorded_jump[ at ].m_tick );
				live[ at ]    = hud::sync_percent( tracker.sync( ) );
			}

			const bool again = !tracker.sample( player_at( recorded_jump[ 5 ] ), 105 );

			const hud::jump_t& jump = tracker.last( );

			const bool ticks = !changed[ 0 ] && changed[ 1 ] && !changed[ 2 ] && changed[ 3 ] && !changed[ 4 ] &&
			                   changed[ 5 ] && live[ 0 ] == -1 && live[ 2 ] == 100 && live[ 3 ] == 67 &&
			                   live[ 5 ] == 67;
			const bool stats = tracker.landed( ) && !tracker.jumping( ) && near_to( jump.m_takeoff_speed, 300.0f ) &&
			                   near_to( jump.m_gain, 12.0f ) && near_to( jump.m_distance, 50.0f ) &&
			                   near_to( jump.m_height, 8.0f ) && tracker.sync( ).m_synced == 2 &&
			                   tracker.sync( ).m_counted == 3;

			// the yaw turns the short way round.
			const bool wrap = near_to( hud::yaw_turn( 179.0f, -179.0f ), 2.0f ) &&
			                  near_to( hud::yaw_turn( -179.0f, 179.0f ), -2.0f ) &&
			                  near_to( hud::yaw_turn( 10.0f, 10.0f ), 0.0f );

			// off a ledge going down: no jump, the last one's stats stay.
			hud::JumpTracker ledge;
			ledge.sample( player_at( { 1, true, { }, { 200.0f, 0.0f, 0.0f }, 0.0f, 0.0f } ), 1 );
			ledge.sample( player_at( { 2, false, { 3.0f, 0.0f, -1.0f }, { 200.0f, 0.0f, -10.0f }, 0.0f, 0.0f } ), 2 );
			const bool walked =
			    !ledge.jumping( ) &&
			    !ledge.sample( player_at( { 3, true, { 6.0f, 0.0f, -2.0f }, { 200.0f, 0.0f, 0.0f }, 0.0f, 0.0f } ),
			                   3 ) &&
			    !ledge.landed( );

			// time going back mid-jump, and an unknown player: the jump is dropped.
			hud::JumpTracker dropped;

			for( std::size_t at = 0; at < 3; ++at )
				dropped.sample( player_at( recorded_jump[ at ] ), recorded_jump[ at ].m_tick );

			const bool back = dropped.jumping( ) && dropped.sample( player_at( recorded_jump[ 1 ] ), 50 ) &&
			                  !dropped.jumping( ) && !dropped.landed( );

			for( std::size_t at = 0; at < 3; ++at )
				dropped.sample( player_at( recorded_jump[ at ] ), 200 + recorded_jump[ at ].m_tick );

			const bool unknown = dropped.jumping( ) && dropped.sample( player_state_t{ }, 303 ) &&
			                     !dropped.jumping( ) && hud::sync_percent( dropped.sync( ) ) == -1;

			if( !( again && ticks && stats && wrap && walked && back && unknown ) )
				std::printf( "again=%d ticks=%d (%d %d %d %d %d %d) stats=%d (%.2f %.2f %.2f %.2f) wrap=%d walked=%d "
				             "back=%d unknown=%d\n",
				             again, ticks, live[ 0 ], live[ 1 ], live[ 2 ], live[ 3 ], live[ 4 ], live[ 5 ], stats,
				             jump.m_takeoff_speed, jump.m_gain, jump.m_distance, jump.m_height, wrap, walked, back,
				             unknown );

			return again && ticks && stats && wrap && walked && back && unknown;
		}

		// a gain reads with its sign, a sync in percent, a missing value as
		// the em dash; the same number shown again formats nothing.
		bool test_movement_format( ) {
			hud::readout_axis_t gain{ };

			const bool up = hud::read_gain( gain, 17.6f, true ) && std::strcmp( gain.m_text, "+18" ) == 0 &&
			                !hud::read_gain( gain, 18.2f, true );
			const bool down = hud::read_gain( gain, -7.0f, true ) && std::strcmp( gain.m_text, "-7" ) == 0;
			const bool zero = hud::read_gain( gain, 0.2f, true ) && std::strcmp( gain.m_text, "0" ) == 0;
			const bool none = hud::read_gain( gain, 5.0f, false ) &&
			                  std::strcmp( gain.m_text, "\xE2\x80\x94" ) == 0;

			hud::readout_axis_t sync{ };

			const bool percent = hud::read_percent( sync, 82 ) && std::strcmp( sync.m_text, "82%" ) == 0 &&
			                     !hud::read_percent( sync, 82 );
			const bool missing = hud::read_percent( sync, -1 ) &&
			                     std::strcmp( sync.m_text, "\xE2\x80\x94" ) == 0;
			const bool counted = hud::sync_percent( { 2, 3 } ) == 67 && hud::sync_percent( { 0, 0 } ) == -1 &&
			                     hud::sync_percent( { 5, 5 } ) == 100;

			if( !( up && down && zero && none && percent && missing && counted ) )
				std::printf( "up=%d down=%d zero=%d none=%d percent=%d missing=%d counted=%d (%s %s)\n", up, down, zero,
				             none, percent, missing, counted, gain.m_text, sync.m_text );

			return up && down && zero && none && percent && missing && counted;
		}

		// one recorded tick as the level's state, and its frame.
		void play_tick( editor_rig_t& rig, const recorded_tick_t& tick ) {
			rig.m_state.m_tick   = tick.m_tick;
			rig.m_state.m_player = player_at( tick );
			rig.frame( );
		}

		// the picker lists the two stats in the practice layout only, with sample values.
		bool movement_picker_works( editor_rig_t& rig, std::size_t jump, std::size_t sync ) {
			using hud::layout_id_t;

			// the picker: not in the challenge mode layout, listed in the practice one.
			const bool opened = rig.open( );
			rig.m_editor.open_picker( );
			const std::size_t run_listed = rig.picker( ).count( );
			rig.m_editor.pick_layout( layout_id_t::practice );

			// the takeover and the subtitles are practice only too.
			const bool listed = opened && run_listed + 4 == rig.picker( ).count( ) &&
			                    rig.m_editor.set_shown( jump, true ) && rig.m_editor.set_shown( sync, true );
			rig.frame( );

			const bool samples = shown( "jump_stats", "gain" ) == "+18" && shown( "strafe_sync", "sync" ) == "82%";
			rig.m_editor.done( );

			return listed && samples;
		}

		// the movement stats are practice only: run layouts can't show them, and jumps are followed only in
		// Practice while one shows, pushing nothing without a new tick.
		bool test_movement_practice_only( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::Hud&         hud      = rig.m_hud;
			const std::size_t jump     = rig.find( "jump_stats" );
			const std::size_t sync     = rig.find( "strafe_sync" );
			const bool        refused  = jump < registry.count( ) && sync < registry.count( ) &&
			                     !registry.set_visible( jump, true ) && !registry.visible( jump ) &&
			                     !registry.set_placement( sync, layout_id_t::fullgame, { { }, true } ) &&
			                     !registry.placement( sync, layout_id_t::fullgame ).m_visible;

			const bool listed = movement_picker_works( rig, jump, sync );

			// in Practice, a level running: the recorded jump.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_challenge_mode = false;
			play_tick( rig, recorded_jump[ 0 ] );
			const bool fresh = hud.layout( ) == layout_id_t::practice && registry.visible( jump ) &&
			                   shown( "jump_stats", "gain" ) == "\xE2\x80\x94" &&
			                   shown( "strafe_sync", "sync" ) == "\xE2\x80\x94";

			for( const recorded_tick_t& tick : recorded_jump )
				play_tick( rig, tick );

			const std::string jumped = shown( "jump_stats", "gain" ) + " " + shown( "jump_stats", "takeoff" ) + " " +
			                           shown( "jump_stats", "distance" ) + " " + shown( "jump_stats", "height" ) + " " +
			                           shown( "strafe_sync", "sync" );
			const bool stats = jumped == "+12 300 50.0 8.0 67%";

			// once the numbers have their room, a tick that changes nothing sends nothing.
			rig.settle( );
			const auto pushed = [ & ] {
				return rig.pushes_of< hud::JumpStatsElement >( ) + rig.pushes_of< hud::StrafeSyncElement >( );
			};
			const std::uint64_t before = pushed( );
			play_tick( rig, recorded_jump[ 5 ] );
			const bool quiet = pushed( ) == before;

			// Run mode: the challenge mode layout, where they never show; a
			// longer jump there is not followed.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.m_state.m_challenge_mode = true;
			rig.settle( );

			for( const recorded_tick_t& tick : recorded_jump ) {
				recorded_tick_t later = tick;
				later.m_tick += 100;
				later.m_position.m_y *= 2.0f;
				play_tick( rig, later );
			}

			const bool run = hud.layout( ) == layout_id_t::challenge_mode && !registry.visible( jump ) &&
			                 !registry.visible( sync ) && shown( "jump_stats", "distance" ) == "50.0";

			if( !( refused && listed && fresh && stats && quiet && run ) )
				std::printf( "refused=%d listed=%d fresh=%d stats=%d (%s) quiet=%d run=%d\n", refused, listed, fresh,
				             stats, jumped.c_str( ), quiet, run );

			return refused && listed && fresh && stats && quiet && run;
		}

		// ---- coop connection ------------------------------------------------------

		// a connection reads calm with its numbers rounded, warns at a limit
		// and keeps warning for its hold, and shows what stands in for a
		// channel without one.
		bool test_connection_monitor( ) {
			constexpr coop_link_t         online = coop_link_t::online;
			const char*                   dash   = "\xE2\x80\x94";
			hud::ConnectionMonitor        monitor;
			const hud::connection_view_t& view = monitor.view( );

			const auto is = []( const char* text, const char* expected ) { return std::strcmp( text, expected ) == 0; };

			monitor.show( { online, 0.0424f, 0.004f, 0.0f }, 0.5 );
			const bool good = is( view.m_status, "Good" ) && !view.m_warning && is( view.m_ping.m_text, "42" ) &&
			                  is( view.m_loss.m_text, "0" ) && is( view.m_choke.m_text, "0" );
			const bool next = !monitor.due( 0.9 ) && monitor.due( 1.0 );

			// past the ping's limit, then fine again: warning for the hold, then calm.
			monitor.show( { online, 0.16f, 0.0f, 0.0f }, 1.0 );
			const bool lagging = is( view.m_status, "Lagging" ) && view.m_warning && view.m_ping_high &&
			                     is( view.m_ping.m_text, "160" );

			monitor.show( { online, 0.04f, 0.0f, 0.0f }, 2.0 );
			const bool held = is( view.m_status, "Lagging" ) && view.m_warning && !view.m_ping_high;

			monitor.show( { online, 0.04f, 0.0f, 0.0f }, 4.0 );
			const bool calm = is( view.m_status, "Good" ) && !view.m_warning;

			// loss and choke at their limits, and just under them.
			monitor.show( { online, 0.04f, 0.02f, 0.1f }, 5.0 );
			const bool limits = view.m_loss_high && view.m_choke_high && is( view.m_loss.m_text, "2" ) &&
			                    is( view.m_choke.m_text, "10" ) && view.m_warning;

			monitor.show( { online, 0.04f, 0.014f, 0.094f }, 9.0 );
			const bool under = !view.m_loss_high && !view.m_choke_high && !view.m_warning &&
			                   is( view.m_loss.m_text, "1" ) && is( view.m_choke.m_text, "9" );

			// no channel to the partner: em dashes, and what stands in for one.
			monitor.show( { coop_link_t::waiting, 0.0f, 0.0f, 0.0f }, 10.0 );
			const bool waiting = is( view.m_status, "No partner" ) && is( view.m_ping.m_text, dash ) &&
			                     is( view.m_loss.m_text, dash ) && !view.m_warning;

			monitor.show( { coop_link_t::local, 0.0f, 0.0f, 0.0f }, 11.0 );
			const bool local = is( view.m_status, "Split screen" ) && is( view.m_choke.m_text, dash );

			const hud::connection_reading_t reading = hud::read_connection( { online, 0.1496f, 0.026f, 0.104f } );

			const bool rounded = reading.m_ping == 150 && reading.m_loss == 3 && reading.m_choke == 10;

			if( !( good && next && lagging && held && calm && limits && under && waiting && local && rounded ) )
				std::printf( "good=%d next=%d lagging=%d held=%d calm=%d limits=%d under=%d waiting=%d local=%d "
				             "rounded=%d (%s %s %s %s)\n",
				             good, next, lagging, held, calm, limits, under, waiting, local, rounded, view.m_status,
				             view.m_ping.m_text, view.m_loss.m_text, view.m_choke.m_text );

			return good && next && lagging && held && calm && limits && under && waiting && local && rounded;
		}

		// the editor's preview shows a sample out of coop, and the element is held hidden after.
		bool connection_preview_works( editor_rig_t& rig, std::size_t index ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );

			// the editor's preview: a good sample where nothing is read; out
			// of coop it shows too, saying it is for coop only, and is
			// held hidden again once the editor closes.
			rig.m_state.m_coop_role = coop_role_t::none;
			registry.set_visible( index, true );
			rig.frame( );
			const bool opened = rig.open( );
			rig.frame( );
			const bool sample = opened && shown( "coop_connection", "status" ) == "Coop only" &&
			                    shown( "coop_connection", "ping" ) == "42" && registry.drawn( index ) &&
			                    rig.m_test_client.game( ).m_connection_reads == 5;
			rig.m_editor.done( );
			const bool held = registry.visible( index ) && !registry.drawn( index );

			if( !( sample && held ) )
				std::printf( "  sample=%d held=%d\n", sample, held );

			return sample && held;
		}

		// the connection is never read in single player; in coop it reads every half second and warns on a
		// high ping, until coop ends or it is hidden. the preview shows a sample.
		bool test_connection_element( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			FakeGame&         game     = rig.m_test_client.game( );
			const std::size_t index    = rig.find( "coop_connection" );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "mp_coop_doors" );
			rig.m_state.m_challenge_mode = false;
			rig.settle( );

			// single player: never read, nothing pushed.
			run_frames( rig, 100 );
			const bool single = index < registry.count( ) && registry.visible( index ) && game.m_connection_reads == 0 &&
			                    rig.pushes_of< hud::ConnectionElement >( ) == 0;

			// a coop host with its guest: read on the first frame, then every half second.
			rig.m_state.m_coop_role = coop_role_t::host;
			game.m_connection       = { coop_link_t::online, 0.05f, 0.0f, 0.0f };
			rig.frame( );
			const bool read = game.m_connection_reads == 1 && rig.pushes_of< hud::ConnectionElement >( ) > 0 &&
			                  shown( "coop_connection", "status" ) == "Good" &&
			                  shown( "coop_connection", "ping" ) == "50";

			run_frames( rig, 25 );
			const bool waits = game.m_connection_reads == 1;

			// the same numbers again change nothing.
			const std::uint64_t pushes = rig.pushes_of< hud::ConnectionElement >( );
			run_frames( rig, 10 );
			const bool again = game.m_connection_reads == 2 && rig.pushes_of< hud::ConnectionElement >( ) == pushes;

			// the ping climbs: the next reading warns.
			game.m_connection.m_latency = 0.2f;
			run_frames( rig, 32 );
			const bool warns = game.m_connection_reads == 3 && shown( "coop_connection", "warning" ) == "1" &&
			                   shown( "coop_connection", "ping_high" ) == "1" &&
			                   shown( "coop_connection", "status" ) == "Lagging";

			// split screen: nothing to report, so held hidden (no space left) and not read; a partner online shows it
			// again, read at once and then every half second.
			rig.m_state.m_splitscreen = true;
			run_frames( rig, 32 );
			const bool split = game.m_connection_reads == 3 && registry.visible( index ) && !registry.drawn( index );

			rig.m_state.m_splitscreen = false;
			game.m_connection         = { coop_link_t::online, 0.05f, 0.0f, 0.0f };
			run_frames( rig, 35 );
			const bool online = game.m_connection_reads == 5 && registry.drawn( index );

			// out of coop, or hidden by the player: not read any more.
			rig.m_state.m_coop_role = coop_role_t::none;
			run_frames( rig, 100 );
			const bool left         = game.m_connection_reads == 5;
			rig.m_state.m_coop_role = coop_role_t::guest;
			const bool hidden       = registry.set_visible( index, false );
			run_frames( rig, 100 );
			const bool off = hidden && game.m_connection_reads == 5;

			const bool preview = connection_preview_works( rig, index );

			if( !( single && read && waits && again && warns && split && online && left && off && preview ) )
				std::printf(
				    "single=%d read=%d waits=%d again=%d warns=%d split=%d online=%d left=%d off=%d preview=%d "
				    "(%d reads, %s)\n",
				    single, read, waits, again, warns, split, online, left, off, preview, game.m_connection_reads,
				    shown( "coop_connection", "status" ).c_str( ) );

			return single && read && waits && again && warns && split && online && left && off && preview;
		}

		// whether the top right corner goes down, and how far it is: 0 in its place, 1 clear of the warning.
		struct drop_state_t {
			bool  m_lowered;
			float m_share;
		};

		drop_state_t ( *g_drop )( const hud::HudRegistry& registry ){ };

		template < auto drop >
		struct drop_of_t {
			static drop_state_t read( const hud::HudRegistry& registry ) {
				return { ( registry.*drop ).m_out, ( registry.*drop ).m_share };
			}

			static inline const bool filled_in = ( g_drop = &read, true );
		};

		template struct drop_of_t< &hud::HudRegistry::m_drop >;

		// the top right corner moves down while the game's connection warning shows and back up once its lines are
		// gone, tweened. it is asked for now and then, and only in online coop.
		bool test_connection_warning( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			const hud::HudRegistry& registry = rig.m_hud.registry( );
			FakeGame&               game     = rig.m_test_client.game( );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "mp_coop_doors" );
			game.m_connection_warning = true;

			// single player and split screen never ask.
			run_frames( rig, 100 );
			rig.m_state.m_coop_role   = coop_role_t::host;
			rig.m_state.m_splitscreen = true;
			run_frames( rig, 100 );
			const bool never = game.m_warning_reads == 0 && !g_drop( registry ).m_lowered && !registry.sliding( );

			// online without a warning: asked now and then, and nothing moves.
			rig.m_state.m_splitscreen = false;
			game.m_connection_warning = false;
			run_frames( rig, 60 );
			const bool still = game.m_warning_reads > 0 && game.m_warning_reads < 6 && !registry.sliding( ) &&
			                   g_drop( registry ).m_share == 0.0f;

			// the warning comes: down, tweened, while the bottom edge stays.
			game.m_connection_warning = true;

			for( int frame = 0; frame < 60 && g_drop( registry ).m_share == 0.0f; ++frame )
				rig.frame( );

			const bool tweened = g_drop( registry ).m_share > 0.0f && g_drop( registry ).m_share < 1.0f && registry.lift( ) == 0.0f;
			run_frames( rig, 60 );
			const bool down = g_drop( registry ).m_lowered && !registry.sliding( ) && g_drop( registry ).m_share == 1.0f;

			// packets again: it stays until the lines went, then goes back.
			game.m_connection_warning = false;
			run_frames( rig, 60 );
			const bool holds = g_drop( registry ).m_lowered && g_drop( registry ).m_share == 1.0f;
			run_frames( rig, 60 );
			const bool back = !g_drop( registry ).m_lowered && !registry.sliding( ) && g_drop( registry ).m_share == 0.0f;

			// the HUD editor shows every element in its own place.
			game.m_connection_warning = true;
			run_frames( rig, 60 );
			rig.m_hud.set_preview( true );
			run_frames( rig, 60 );
			const bool edits = !g_drop( registry ).m_lowered && g_drop( registry ).m_share == 0.0f;

			if( !( never && still && tweened && down && holds && back && edits ) )
				std::printf( "never=%d still=%d tweened=%d down=%d holds=%d back=%d edits=%d\n", never, still, tweened,
				             down, holds, back, edits );

			return never && still && tweened && down && holds && back && edits;
		}

		std::size_t lit_keys( ) {
			std::size_t lit{ };

			for( const char* key : { "key_forward", "key_left", "key_back", "key_right", "key_jump", "key_duck", "key_primary",
			                         "key_secondary", "key_use" } )
				lit += key_lit( key ) ? 1 : 0;

			return lit;
		}

		bool boards::PlaybackControls::* g_controls_showing{ };
		std::string boards::PlaybackControls::* g_controls_path{ };
		demos::DemoValues boards::PlaybackControls::* g_controls_values{ };
		std::vector< demos::demo_moment_t > demos::DemoValues::* g_moments{ };

		// a demo plays that the client started, and its player does this all through.
		demos::demo_moment_t& play_demo( hud_world_t& world ) {
			auto& controls               = world.get< boards::PlaybackControls >( );
			controls.*g_controls_path    = "made_up.dem";
			controls.*g_controls_showing = true;

			auto& moments = controls.*g_controls_values.*g_moments;
			moments.assign( 1, { } );

			return moments.front( );
		}

		// a demo's values are its recording player's, never the viewer's;
		// with the demo UI hidden nothing is pushed, and it all comes back after.
		bool test_demo_playback( ) {
			hud_world_t   world;
			game_state_t& state = world.m_state;

			if( !world.start( ) )
				return false;

			hud::HudRegistry& registry = world.m_hud.registry( );
			registry.set_visible( world.find( "inputs" ), true );

			// jumping in the demo, walking forward here.
			demos::demo_moment_t& recorded = play_demo( world );
			recorded.m_velocity            = { 300.0f, 0.0f, 0.0f };
			recorded.m_buttons             = sdk::IN_JUMP;
			state.m_map[ 0 ]               = 'x';
			state.m_demo_playback          = true;
			state.m_player.m_known         = true;
			state.m_player.m_velocity      = { 10.0f, 0.0f, 0.0f };
			state.m_player.m_buttons       = sdk::IN_FORWARD;
			world.frame( 1.0f );
			const bool shown = shown_speed( world.m_hud ) == 300 && lit_keys( ) == 1 && key_lit( "key_jump" );

			registry.set_away( true );
			recorded.m_buttons         = sdk::IN_JUMP | sdk::IN_USE;
			const std::uint64_t pushed = world.pushes( );
			world.frame( 1.0f );
			const bool away = world.pushes( ) == pushed && lit_keys( ) == 1;

			registry.set_away( false );
			world.frame( 1.0f );
			const bool back = lit_keys( ) == 2 && world.pushes( ) > pushed;

			// a demo nothing is known of shows nothing of the player here.
			( world.get< boards::PlaybackControls >( ).*g_controls_values.*g_moments ).clear( );
			world.frame( 1.0f );
			world.frame( 1.0f );
			const bool unknown = shown_speed( world.m_hud ) == 0 && lit_keys( ) == 0;

			return shown && away && back && unknown;
		}

		// the bottom elements are lifted clear of the playback bar only
		// while it shows, tweened both ways from wherever they are; nothing
		// moves until the next tick, and nothing runs once they arrived.
		bool test_playback_lift( ) {
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, nullptr );

			if( !registry.add( { "bottom_chip", "screens/hud/timer.rml", "Bottom chip", 0.4f, 0.9f, true } ) )
				return false;

			const bool still = !registry.sliding( ) && !registry.lifted( ) && registry.lift( ) == 0.0f;
			registry.set_lifted( true );
			registry.set_lifted( true );
			const bool waiting = registry.sliding( ) && registry.lifted( ) && registry.lift( ) == 0.0f;
			registry.tick( 1.0 );
			const bool started = registry.sliding( ) && registry.lift( ) == 0.0f;
			registry.tick( 1.0 + screen_fade_seconds / 2.0 );

			// eased out: past halfway at half the time.
			const float half   = registry.lift( );
			const bool  midway = registry.sliding( ) && half > 0.5f && half < 1.0f;
			registry.tick( 1.0 + screen_fade_seconds );
			const bool up = !registry.sliding( ) && registry.lift( ) == 1.0f;

			// hidden: back down from the top, and turned round midway it goes
			// back from where it is, never jumping.
			registry.set_lifted( false );
			registry.tick( 2.0 );
			registry.tick( 2.0 + screen_fade_seconds / 2.0 );
			const float going = registry.lift( );
			registry.set_lifted( true );
			registry.tick( 2.0 + screen_fade_seconds / 2.0 );
			const bool turned = registry.sliding( ) && registry.lift( ) == going && going > 0.0f && going < 0.5f;
			registry.tick( 3.0 );
			registry.set_lifted( false );
			registry.tick( 3.0 );
			registry.tick( 3.0 + screen_fade_seconds );
			const bool down = !registry.sliding( ) && !registry.lifted( ) && registry.lift( ) == 0.0f;
			registry.remove( );

			return still && waiting && started && midway && up && turned && down;
		}

		constexpr test_t tests[]{
		    { "hud demo playback", test_demo_playback },
		    { "hud playback lift", test_playback_lift },
		    { "jump_tracker", test_jump_tracker },
		    { "movement_format", test_movement_format },
		    { "movement_practice_only", test_movement_practice_only },
		    { "connection_monitor", test_connection_monitor },
		    { "connection_element", test_connection_element },
		    { "connection_warning", test_connection_warning },
		    { "hold_key", test_hold_key },
		    { "one_command_jump", test_one_command_jump },
		    { "use_key", test_use_key },
		    { "inputs_hold_moved", test_inputs_hold_moved },
		    { "held_keys", test_held_keys },
		    { "hidden_elements_unfed", test_hidden_elements_unfed },
		};
	}

	template struct private_member_t< g_controls_showing, &boards::PlaybackControls::m_showing >;
	template struct private_member_t< g_controls_path, &boards::PlaybackControls::m_path >;
	template struct private_member_t< g_controls_values, &boards::PlaybackControls::m_values >;
	template struct private_member_t< g_moments, &demos::DemoValues::m_moments >;

	const add_tests_t add{ tests };
}
