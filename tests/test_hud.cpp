#include "tests.h"

#include "config.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_picker.h"
#include "hud_test_support.h"
#include "test_support.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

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

		struct inputs_rig_t {
			Events       m_events;
			Config       m_config;
			Ui           m_ui;
			hud::Hud     m_hud;
			game_state_t m_state{ };
			const char*  m_user_data{ };

			~inputs_rig_t( ) {
				m_hud.remove( );
			}

			bool start( ) {
				hud::hud_sources_t sources{ };
				sources.m_ui        = &m_ui;
				sources.m_config    = &m_config;
				sources.m_events    = &m_events;
				sources.m_user_data = m_user_data;

				if( !m_hud.install( sources ) )
					return false;

				m_state.m_map[ 0 ]          = 'x';
				m_state.m_player.m_known    = true;
				m_state.m_interval_per_tick = default_interval_per_tick;

				return true;
			}

			// the inputs element's shortest press, in the selected layout.
			bool set_hold( std::int32_t milliseconds ) {
				hud::HudRegistry& registry = m_hud.registry( );
				const std::size_t index    = element_index( registry, "inputs" );
				if( index >= registry.count( ) )
					return false;

				return registry.set_value( index, registry.options( index ).find( "hold" ), milliseconds );
			}

			// one frame at 60 fps; jump in this frame's commands only.
			bool frame( bool jump ) {
				m_state.m_player.m_buttons_seen = jump ? sdk::IN_JUMP : 0u;
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

				return m_hud.key( hud::Hud::key_jump );
			}
		};

		// with every element off, a frame feeds the HUD's documents nothing,
		// though the values are still worked out; an element shown again gets
		// its values on its first frame.
		bool test_hidden_elements_unfed( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			std::size_t       speed    = static_cast< std::size_t >( -1 );

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				registry.set_visible( index, false );

				if( registry.element( index )->m_id == "speed" )
					speed = index;
			}

			rig.frame( false );

			const std::uint64_t before      = rig.m_hud.pushes( );
			rig.m_state.m_player.m_velocity = { 300.0f, 400.0f, 0.0f };
			const bool jumped               = rig.frame( true );
			const bool unfed                = jumped && rig.m_hud.pushes( ) == before && rig.m_hud.speed( ) == 500;

			// the speed element again: its four values (speed, horizontal,
			// vertical, fill) at once, the inputs still nothing.
			const bool          shown = registry.set_visible( speed, true );
			const std::uint64_t again = rig.m_hud.pushes( );
			rig.frame( false );

			const bool fed = shown && rig.m_hud.pushes( ) == again + 4;
			if( !unfed || !fed )
				std::printf( "  unfed=%d fed=%d pushes %llu -> %llu\n", unfed, fed,
				             static_cast< unsigned long long >( again ),
				             static_cast< unsigned long long >( rig.m_hud.pushes( ) ) );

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
			rig.m_user_data = folder.path( );

			const setting_id_t old =
			    rig.m_config.add( { "hud_inputs_hold", "client", "HUD", "Inputs: shortest press shown", "Old.",
			                        setting_type_t::integer, 100.0, 0.0, 1000.0, nullptr } );
			if( old == invalid_setting || !rig.m_config.set_integer( old, 250 ) || !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t inputs   = element_index( registry, "inputs" );

			const std::size_t hold   = registry.options( inputs ).find( "hold" );
			bool              passed = inputs < registry.count( ) && rig.m_config.integer( old ) == hud::default_input_hold_ms;

			for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
				passed = passed && registry.values( inputs, static_cast< hud::layout_id_t >( layout ) )[ hold ] == 250;

			// 250 ms: fifteen frames.
			passed = passed && lit_frames( rig ) >= 15 && lit_frames( rig ) <= 16;
			rig.m_hud.remove( );

			// a second start reads it from hud_layouts.json and moves nothing more.
			passed = passed && rig.start( ) && registry.values( inputs, hud::layout_id_t::practice )[ hold ] == 250 &&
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
			const bool held = rig.m_hud.key( 0 ) && rig.m_hud.key( 5 ) && !rig.m_hud.key( 1 ) &&
			                  !rig.m_hud.key( hud::Hud::key_jump );

			// released after ten frames: off once the hold from the press start is over.
			for( int frame = 0; frame < 10; ++frame )
				rig.frame( false );

			rig.m_state.m_player.m_buttons = 0;
			rig.frame( false );

			return held && !rig.m_hud.key( 0 ) && !rig.m_hud.key( 5 );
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
			const bool pressed = rig.m_hud.key( hud::Hud::key_use ) && !rig.m_hud.key( hud::Hud::key_jump );

			rig.m_state.m_player.m_buttons = 0;
			rig.frame( false );
			const bool still_lit = rig.m_hud.key( hud::Hud::key_use );

			for( int frame = 0; frame < 10; ++frame )
				rig.frame( false );

			const bool released = !rig.m_hud.key( hud::Hud::key_use );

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

			const bool up = hud::read_gain( gain, 17.6f, true, false ) && std::strcmp( gain.m_text, "+18" ) == 0 &&
			                !hud::read_gain( gain, 18.2f, true, false );
			const bool down = hud::read_gain( gain, -7.0f, true, false ) && std::strcmp( gain.m_text, "-7" ) == 0;
			const bool zero = hud::read_gain( gain, 0.2f, true, false ) && std::strcmp( gain.m_text, "0" ) == 0;
			const bool none = hud::read_gain( gain, 5.0f, false, false ) &&
			                  std::strcmp( gain.m_text, "\xE2\x80\x94" ) == 0;

			hud::readout_axis_t sync{ };

			const bool percent = hud::read_percent( sync, 82, false ) && std::strcmp( sync.m_text, "82%" ) == 0 &&
			                     !hud::read_percent( sync, 82, false ) && hud::read_percent( sync, 82, true ) &&
			                     std::strcmp( sync.m_text, "82%" ) == 0;
			const bool missing = hud::read_percent( sync, -1, false ) &&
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
			hud::Hud& hud = rig.m_hud;

			// the picker: not in the challenge mode layout, listed in the practice one.
			const bool opened = rig.open( );
			rig.m_editor.open_picker( );
			const std::size_t run_listed = rig.m_editor.picker( ).count( );
			rig.m_editor.pick_layout( layout_id_t::practice );
			const bool listed = opened && run_listed + 2 == rig.m_editor.picker( ).count( ) &&
			                    rig.m_editor.set_shown( jump, true ) && rig.m_editor.set_shown( sync, true ) &&
			                    std::strcmp( hud.jump_text( 0 ), "+18" ) == 0 &&
			                    std::strcmp( hud.sync_text( ), "82%" ) == 0;
			rig.m_editor.done( );

			return listed;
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
			                   std::strcmp( hud.jump_text( 0 ), "\xE2\x80\x94" ) == 0 &&
			                   std::strcmp( hud.sync_text( ), "\xE2\x80\x94" ) == 0;

			for( const recorded_tick_t& tick : recorded_jump )
				play_tick( rig, tick );

			const bool stats = std::strcmp( hud.jump_text( 0 ), "+12" ) == 0 &&
			                   std::strcmp( hud.jump_text( 1 ), "300" ) == 0 &&
			                   std::strcmp( hud.jump_text( 2 ), "50.0" ) == 0 &&
			                   std::strcmp( hud.jump_text( 3 ), "8.0" ) == 0 &&
			                   std::strcmp( hud.sync_text( ), "67%" ) == 0;
			std::uint64_t before = hud.pushes( );
			play_tick( rig, recorded_jump[ 5 ] );
			const bool quiet = hud.pushes( ) == before;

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
			                 !registry.visible( sync ) && std::strcmp( hud.jump_text( 2 ), "50.0" ) == 0;

			if( !( refused && listed && fresh && stats && quiet && run ) )
				std::printf( "refused=%d listed=%d fresh=%d stats=%d (%s %s %s %s %s) quiet=%d run=%d\n", refused,
				             listed, fresh, stats, hud.jump_text( 0 ), hud.jump_text( 1 ), hud.jump_text( 2 ),
				             hud.jump_text( 3 ), hud.sync_text( ), quiet, run );

			return refused && listed && fresh && stats && quiet && run;
		}

		// ---- coop connection ------------------------------------------------------

		// a connection reads calm with its numbers rounded, warns at a limit
		// and keeps warning for its hold, and shows what stands in for a
		// channel without one; the same numbers again change nothing.
		bool test_connection_monitor( ) {
			using hud::ConnectionMonitor;
			constexpr coop_link_t         online = coop_link_t::online;
			const char*                   dash   = "\xE2\x80\x94";
			ConnectionMonitor             monitor;
			const hud::connection_view_t& view = monitor.view( );

			const auto is = []( const char* text, const char* expected ) { return std::strcmp( text, expected ) == 0; };

			const bool good = monitor.show( { online, 0.0424f, 0.004f, 0.0f }, 0.0, true ) &&
			                  is( view.m_status, "Good" ) && !view.m_warning && is( view.m_ping.m_text, "42" ) &&
			                  is( view.m_loss.m_text, "0" ) && is( view.m_choke.m_text, "0" );
			const bool same = !monitor.show( { online, 0.0421f, 0.0f, 0.0f }, 0.5, false ) && !monitor.due( 0.9 ) &&
			                  monitor.due( 1.0 );

			// past the ping's limit, then fine again: warning for the hold, then calm.
			const bool lagging = monitor.show( { online, 0.16f, 0.0f, 0.0f }, 1.0, false ) &&
			                     is( view.m_status, "Lagging" ) && view.m_warning && view.m_ping_high &&
			                     is( view.m_ping.m_text, "160" );
			const bool held = monitor.show( { online, 0.04f, 0.0f, 0.0f }, 2.0, false ) &&
			                  is( view.m_status, "Lagging" ) && view.m_warning && !view.m_ping_high;
			const bool calm = monitor.show( { online, 0.04f, 0.0f, 0.0f }, 4.0, false ) &&
			                  is( view.m_status, "Good" ) && !view.m_warning;

			// loss and choke at their limits, and just under them.
			const bool limits = monitor.show( { online, 0.04f, 0.02f, 0.1f }, 5.0, false ) && view.m_loss_high &&
			                    view.m_choke_high && is( view.m_loss.m_text, "2" ) && is( view.m_choke.m_text, "10" ) &&
			                    view.m_warning;
			const bool under = monitor.show( { online, 0.04f, 0.014f, 0.094f }, 9.0, false ) && !view.m_loss_high &&
			                   !view.m_choke_high && !view.m_warning && is( view.m_loss.m_text, "1" ) &&
			                   is( view.m_choke.m_text, "9" );

			// no channel to the partner: em dashes, and what stands in for one.
			const bool waiting = monitor.show( { coop_link_t::waiting, 0.0f, 0.0f, 0.0f }, 10.0, false ) &&
			                     is( view.m_status, "No partner" ) && is( view.m_ping.m_text, dash ) &&
			                     is( view.m_loss.m_text, dash ) && !view.m_warning;
			const bool local = monitor.show( { coop_link_t::local, 0.0f, 0.0f, 0.0f }, 11.0, false ) &&
			                   is( view.m_status, "Split screen" ) && is( view.m_choke.m_text, dash );

			const hud::connection_reading_t reading = hud::read_connection( { online, 0.1496f, 0.026f, 0.104f } );

			const bool rounded = reading.m_ping == 150 && reading.m_loss == 3 && reading.m_choke == 10;

			if( !( good && same && lagging && held && calm && limits && under && waiting && local && rounded ) )
				std::printf( "good=%d same=%d lagging=%d held=%d calm=%d limits=%d under=%d waiting=%d local=%d "
				             "rounded=%d (%s %s %s %s)\n",
				             good, same, lagging, held, calm, limits, under, waiting, local, rounded, view.m_status,
				             view.m_ping.m_text, view.m_loss.m_text, view.m_choke.m_text );

			return good && same && lagging && held && calm && limits && under && waiting && local && rounded;
		}

		// the editor's preview shows a sample out of coop, and the element is held hidden after.
		bool connection_preview_works( editor_rig_t& rig, std::size_t index ) {
			hud::Hud&         hud      = rig.m_hud;
			hud::HudRegistry& registry = hud.registry( );

			// the editor's preview: a good sample where nothing is read; out
			// of coop it shows too, saying it is for coop only, and is
			// held hidden again once the editor closes.
			rig.m_state.m_coop_role = coop_role_t::none;
			registry.set_visible( index, true );
			rig.frame( );
			const bool opened = rig.open( );
			const bool sample = opened && std::strcmp( hud.connection( ).m_status, "Coop only" ) == 0 &&
			                    std::strcmp( hud.connection( ).m_ping.m_text, "42" ) == 0 && registry.drawn( index ) &&
			                    rig.m_connection_reads == 5;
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

			hud::Hud&         hud      = rig.m_hud;
			hud::HudRegistry& registry = hud.registry( );
			const std::size_t index    = rig.find( hud::Hud::connection_id );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "mp_coop_doors" );
			rig.m_state.m_challenge_mode = false;
			rig.settle( );

			// single player: never read, nothing pushed.
			std::uint64_t pushes = hud.pushes( );
			run_frames( rig, 100 );
			const bool single = index < registry.count( ) && registry.visible( index ) && rig.m_connection_reads == 0 &&
			                    hud.pushes( ) == pushes;

			// a coop host with its guest: read on the first frame, then every half second.
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_connection        = { coop_link_t::online, 0.05f, 0.0f, 0.0f };
			pushes                  = hud.pushes( );
			rig.frame( );
			const bool read = rig.m_connection_reads == 1 && hud.pushes( ) == pushes + 1 &&
			                  std::strcmp( hud.connection( ).m_status, "Good" ) == 0 &&
			                  std::strcmp( hud.connection( ).m_ping.m_text, "50" ) == 0;
			run_frames( rig, 25 );
			const bool waits = rig.m_connection_reads == 1;
			run_frames( rig, 10 );
			const bool again = rig.m_connection_reads == 2;

			// the ping climbs: the next reading warns.
			rig.m_connection.m_latency = 0.2f;
			run_frames( rig, 32 );
			const bool warns = rig.m_connection_reads == 3 && hud.connection( ).m_warning &&
			                   hud.connection( ).m_ping_high &&
			                   std::strcmp( hud.connection( ).m_status, "Lagging" ) == 0;

			// split screen: nothing to report, so held hidden (no space left)
			// though still read now and then; a channel again shows it.
			rig.m_connection = { coop_link_t::local, 0.0f, 0.0f, 0.0f };
			run_frames( rig, 32 );
			const bool split = rig.m_connection_reads == 4 && registry.visible( index ) && !registry.drawn( index );
			rig.m_connection = { coop_link_t::online, 0.05f, 0.0f, 0.0f };
			run_frames( rig, 32 );
			const bool online = rig.m_connection_reads == 5 && registry.drawn( index );

			// out of coop, or hidden by the player: not read any more.
			rig.m_state.m_coop_role = coop_role_t::none;
			run_frames( rig, 100 );
			const bool left         = rig.m_connection_reads == 5;
			rig.m_state.m_coop_role = coop_role_t::guest;
			const bool hidden       = registry.set_visible( index, false );
			run_frames( rig, 100 );
			const bool off = hidden && rig.m_connection_reads == 5;

			const bool preview = connection_preview_works( rig, index );

			if( !( single && read && waits && again && warns && split && online && left && off && preview ) )
				std::printf(
				    "single=%d read=%d waits=%d again=%d warns=%d split=%d online=%d left=%d off=%d preview=%d "
				    "(%u reads, %s)\n",
				    single, read, waits, again, warns, split, online, left, off, preview,
				    static_cast< unsigned >( rig.m_connection_reads ), hud.connection( ).m_status );

			return single && read && waits && again && warns && split && online && left && off && preview;
		}

		// the top right corner moves down while the game's connection warning shows and back up once its lines are
		// gone, tweened. it is asked for now and then, and only in online coop.
		bool test_connection_warning( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			const hud::HudRegistry& registry = rig.m_hud.registry( );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "mp_coop_doors" );
			rig.m_warning = true;

			// single player and split screen never ask.
			run_frames( rig, 100 );
			rig.m_state.m_coop_role   = coop_role_t::host;
			rig.m_state.m_splitscreen = true;
			run_frames( rig, 100 );
			const bool never = rig.m_warning_reads == 0 && !registry.lowered( ) && !registry.sliding( );

			// online without a warning: asked now and then, and nothing moves.
			rig.m_state.m_splitscreen = false;
			rig.m_warning             = false;
			run_frames( rig, 60 );
			const bool still = rig.m_warning_reads > 0 && rig.m_warning_reads < 6 && !registry.sliding( ) &&
			                   registry.drop( ) == 0.0f;

			// the warning comes: down, tweened, while the bottom edge stays.
			rig.m_warning = true;

			for( int frame = 0; frame < 60 && registry.drop( ) == 0.0f; ++frame )
				rig.frame( );

			const bool tweened = registry.drop( ) > 0.0f && registry.drop( ) < 1.0f && registry.lift( ) == 0.0f;
			run_frames( rig, 60 );
			const bool down = registry.lowered( ) && !registry.sliding( ) && registry.drop( ) == 1.0f;

			// packets again: it stays until the lines went, then goes back.
			rig.m_warning = false;
			run_frames( rig, 60 );
			const bool holds = registry.lowered( ) && registry.drop( ) == 1.0f;
			run_frames( rig, 60 );
			const bool back = !registry.lowered( ) && !registry.sliding( ) && registry.drop( ) == 0.0f;

			// the HUD editor shows every element in its own place.
			rig.m_warning = true;
			run_frames( rig, 60 );
			rig.m_hud.set_preview( true );
			run_frames( rig, 60 );
			const bool edits = !registry.lowered( ) && registry.drop( ) == 0.0f;

			if( !( never && still && tweened && down && holds && back && edits ) )
				std::printf( "never=%d still=%d tweened=%d down=%d holds=%d back=%d edits=%d\n", never, still, tweened,
				             down, holds, back, edits );

			return never && still && tweened && down && holds && back && edits;
		}

		std::size_t lit_keys( const hud::Hud& hud ) {
			std::size_t lit{ };

			for( std::size_t key = 0; key < hud::Hud::key_count; ++key )
				lit += hud.key( key ) ? 1 : 0;

			return lit;
		}

		// a demo's values are its recording player's, never the viewer's;
		// with the demo UI hidden nothing is pushed, and it all comes back after.
		bool test_demo_playback( ) {
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			player_state_t     recorded{ };
			hud::hud_sources_t sources{ };
			recorded.m_known              = true;
			recorded.m_velocity           = { 300.0f, 0.0f, 0.0f };
			recorded.m_buttons            = sdk::IN_JUMP;
			sources.m_ui                  = &ui;
			sources.m_events              = &events;
			sources.m_demo_player_context = &recorded;
			sources.m_demo_player         = []( void* context ) { return *static_cast< player_state_t* >( context ); };

			if( !hud.install( sources ) )
				return false;

			game_state_t state{ };
			state.m_map[ 0 ]          = 'x';
			state.m_demo_playback     = true;
			state.m_player.m_known    = true;
			state.m_player.m_velocity = { 10.0f, 0.0f, 0.0f };
			state.m_player.m_buttons  = sdk::IN_FORWARD;
			const auto frame          = [ & ] { events.dispatch( frame_event_t{ 0, 1.0f, &state } ); };
			frame( );
			const bool shown = hud.speed( ) == 300 && lit_keys( hud ) == 1;

			hud.registry( ).set_away( true );
			recorded.m_velocity        = { 400.0f, 0.0f, 0.0f };
			const std::uint64_t pushed = hud.pushes( );
			frame( );
			const bool away = hud.pushes( ) == pushed && hud.speed( ) == 300;
			hud.registry( ).set_away( false );
			frame( );
			const bool back = hud.speed( ) == 400 && hud.pushes( ) > pushed;

			// a demo nothing is known of shows nothing of the player here.
			recorded = { };
			frame( );
			frame( );
			const bool unknown = hud.speed( ) == 0 && lit_keys( hud ) == 0;
			hud.remove( );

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

	test_table_t hud_tests( ) noexcept {
		return make_table( tests );
	}
}
