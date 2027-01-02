#include "client.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "events.h"
#include "hud_test_support.h"
#include "latency/mouse_reads.h"
#include "report_test_support.h"
#include "settings/feature_settings.h"
#include "settings/settings_keys.h"
#include "tests.h"
#include "text.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps_panel_test_support.h"
#include "viewsnaps_test_support.h"
#include "visuals/crosshair_scale.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the label that the card draws.
		char ( ViewsnapHud::*g_label )[ 16 ]{ };
	}

	template struct private_member_t< g_label, &ViewsnapHud::m_label >;

	namespace {
		constexpr const char* crazy_box{ "sp_a3_crazy_box" };

		// a single player chamber, in Practice or not, loaded in challenge mode or not.
		settings::play_t chamber( bool in_practice, bool in_challenge ) {
			settings::play_t play{ };
			play.m_in_level       = true;
			play.m_blue           = true;
			play.m_challenge_mode = in_challenge;
			play.m_practice       = in_practice;

			return play;
		}

		// a player in Crazy Box with a mouse of their own. the console runs its lines when the test says so, as the game does
		// later in its frame.
		struct mouse_rig_t : snaps_rig_t {
			std::map< std::string, std::string >& m_cvars{ m_game.m_variables };

			// with Viewsnaps on, before the client hears of a level.
			bool start( const char* sensitivity ) {
				m_cvars[ "sensitivity" ]   = sensitivity;
				m_cvars[ "m_customaccel" ] = "1";
				m_cvars[ "m_rawinput" ]    = "0";
				enter( crazy_box );

				return start_client( );
			}

			bool sent( const std::string& line ) const {
				const std::vector< std::string >& lines = m_game.m_commands;
				return std::find( lines.begin( ), lines.end( ), line ) != lines.end( );
			}

			// the mode, as its key switches it.
			void play_in( bool practising ) {
				m_client.client( ).apply_mode( practising ? run_mode_t::practice : run_mode_t::run );
			}

			setting_id_t row( const char* name ) const {
				return m_config.find( name );
			}

			// the player's own values, exactly as they set them (raw input off too).
			bool own( const char* sensitivity ) const {
				return m_cvars.at( "sensitivity" ) == sensitivity && m_cvars.at( "m_yaw" ) == "0.022" &&
				       m_cvars.at( "m_customaccel" ) == "1" && m_cvars.at( "m_rawinput" ) == "0";
			}
		};

		// armed: the console has the snap's values, with acceleration off and raw input on.
		bool armed( mouse_rig_t& rig, const char* sensitivity ) {
			rig.m_game.run_commands( );

			return rig.m_snaps.armed( ) && rig.m_cvars[ "sensitivity" ] != sensitivity &&
			       rig.m_cvars[ "m_customaccel" ] == "0" && rig.m_cvars[ "m_rawinput" ] == "1";
		}

		// a key press arms; Reset mouse, a restart and a run's timer reset put the values back.
		bool restores_on_reset( mouse_rig_t& rig, const char* sensitivity ) {
			// a key press arms, Reset mouse puts it back.
			rig.m_events.dispatch( map_loaded_event_t{ crazy_box } );
			rig.m_events.dispatch( level_start_event_t{ crazy_box, 1 } );
			if( !( armed( rig, sensitivity ) && rig.m_snaps.action( "reset" ) ) )
				return false;

			rig.m_game.run_commands( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			// a restart and a run's timer reset.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_events.dispatch( restart_event_t{ crazy_box, 2 } );
			rig.m_game.run_commands( );
			if( !( !rig.m_snaps.armed( ) && rig.own( sensitivity ) ) )
				return false;

			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			rig.m_game.run_commands( );
			if( !( !rig.m_snaps.armed( ) && rig.own( sensitivity ) ) )
				return false;

			return true;
		}

		// the CM restart: the load puts the values back and arms again; the level end's reset whose commands still wait
		// in the console when the next load arms keeps the player's own.
		bool restores_on_cm_restart( mouse_rig_t& rig, const char* sensitivity ) {
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			// the load sends the player's value back, then arms.
			rig.m_events.dispatch( map_loaded_event_t{ crazy_box } );
			if( !rig.sent( std::string{ "sensitivity \"" } + sensitivity + "\"" ) || !armed( rig, sensitivity ) )
				return false;

			// a level end's reset, then the next load.
			rig.m_events.dispatch( level_start_event_t{ crazy_box, 3 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 200 } );
			rig.m_events.dispatch( map_loaded_event_t{ crazy_box } );
			rig.m_events.dispatch( level_start_event_t{ crazy_box, 1 } );
			if( !( armed( rig, sensitivity ) && rig.m_snaps.action( "reset" ) ) )
				return false;

			rig.m_game.run_commands( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			return true;
		}

		// the game ends while armed, its commands never run: the config gets the player's values, and a start with the
		// snap's ones puts them back.
		bool restores_at_the_next_start( mouse_rig_t& rig, const char* sensitivity ) {
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			auto&          values = rig.m_client.get< settings::HeldValues >( );
			player_cvars_t held;
			values.add_held( held );
			if( !( held.size( ) == 4 && held[ 0 ].m_name == "sensitivity" && held[ 0 ].m_text == sensitivity ) )
				return false;

			values.end_rows( );

			mouse_rig_t next;
			next.m_cvars = rig.m_cvars;
			if( !next.install( ) )
				return false;

			const char* record = settings::HeldValues::record_setting;
			if( !( next.m_config.set_text( next.m_config.find( record ),
			                               rig.m_config.text( rig.m_config.find( record ) ) ) ) )
				return false;

			// the first frame sends them, and the first level ends the record.
			next.m_client.frame( );
			next.m_game.run_commands( );
			next.m_events.dispatch( level_start_event_t{ crazy_box, 1 } );

			return next.own( sensitivity ) && text_is( next.m_config.text( next.m_config.find( record ) ), "" );
		}

		// Arm when the map loads off: the load arms nothing, and a key press still does.
		bool auto_arm_off_arms_nothing( ) {
			// the row is off.
			mouse_rig_t rig;
			if( !rig.start( "3" ) )
				return false;

			const setting_id_t auto_arm = rig.m_config.find( auto_arm_setting );
			if( !( auto_arm != invalid_setting && rig.m_config.toggle( auto_arm ) &&
			       rig.m_config.set_toggle( auto_arm, false ) ) )
				return false;

			// the load arms nothing; a key press does.
			rig.load( crazy_box );
			return !rig.m_snaps.armed( ) && rig.m_snaps.action( "next" ) && rig.m_snaps.armed( );
		}

		// every path that disarms puts the player's sensitivity back as the very text they had.
		bool test_restore_verbatim( ) {
			for( const char* sensitivity : { "0.76", "1.2", "3" } ) {
				// the player's own values, with acceleration and raw input as they are not when armed.
				mouse_rig_t rig;
				if( !rig.start( sensitivity ) )
					return false;

				if( !restores_on_reset( rig, sensitivity ) || !restores_on_cm_restart( rig, sensitivity ) ||
				    !restores_at_the_next_start( rig, sensitivity ) )
					return false;
			}

			return auto_arm_off_arms_nothing( );
		}

		// a load armed a snap: the row off puts the player's values back, also after a divider row armed it again.
		bool row_off_puts_back( mouse_rig_t& rig ) {
			const setting_id_t auto_arm = rig.row( auto_arm_setting );
			if( !armed( rig, "0.76" ) )
				return false;

			// other dividers: still the load's snap, and still armed.
			const std::uint32_t before = rig.divider( ).divider_x( ) * rig.divider( ).divider_y( );
			if( !( rig.m_config.set_toggle( rig.row( auto_divider_setting ), false ) &&
			       rig.m_config.set_integer( rig.row( divider_setting ), 750 ) ) )
				return false;

			if( !armed( rig, "0.76" ) || rig.divider( ).divider_x( ) * rig.divider( ).divider_y( ) == before )
				return false;

			if( !rig.m_config.set_toggle( auto_arm, false ) || rig.m_snaps.armed( ) )
				return false;

			rig.m_game.run_commands( );
			const bool back = rig.own( "0.76" ) && !rig.divides( );

			// the rows as they were, for the next load.
			return back && rig.m_config.set_toggle( auto_arm, true ) &&
			       rig.m_config.set_toggle( rig.row( auto_divider_setting ), true );
		}

		// Arm when the map loads switched off puts back what a load armed, at the map load or only at the level's
		// start. a snap the player armed stays.
		bool test_auto_arm_off( ) {
			mouse_rig_t rig;
			if( !rig.start( "0.76" ) )
				return false;

			// armed at the map load.
			rig.load( crazy_box );
			if( !row_off_puts_back( rig ) )
				return false;

			// Viewsnaps came on after it: armed at the level's start.
			rig.turn( false );
			rig.m_events.dispatch( map_loaded_event_t{ crazy_box } );
			rig.turn( true );
			rig.m_events.dispatch( level_start_event_t{ crazy_box, 1 } );
			if( !row_off_puts_back( rig ) )
				return false;

			// the player armed one by hand after it: the row leaves that one alone.
			rig.load( crazy_box );
			const setting_id_t auto_arm = rig.row( auto_arm_setting );
			return armed( rig, "0.76" ) && rig.m_snaps.action( "reset" ) && rig.m_snaps.action( "next" ) &&
			       rig.m_config.set_toggle( auto_arm, false ) && armed( rig, "0.76" );
		}

		// -- without a key for Arm next snap --

		constexpr const char* unarmed_title{ "Viewsnap not armed" };
		constexpr const char* offer_title{ "Viewsnap available" };
		constexpr const char* no_key_text{ "Arm next snap has no key. Bind one in Settings > Keys & mouse." };

		// the card offers a snap: with the key that arms it, or saying that there is none.
		bool offers( const mouse_rig_t& rig, const char* key = "F" ) {
			const hint_view_t& hint = rig.hint( );
			const bool         none = !*key;

			return hint.m_shown && text_is( hint.m_title.c_str( ), offer_title ) && hint.m_key == key &&
			       hint.m_note == ( none ? no_key_text : "" ) && hint.m_steps == 0;
		}

		bool shows_snap( const mouse_rig_t& rig ) {
			const hint_view_t& hint = rig.hint( );

			return hint.m_shown && text_is( hint.m_title.c_str( ), "Snap" ) && !hint.m_move.empty( );
		}

		// a load leaves the player's mouse alone and the card says why. the key itself always arms, and one bound in the
		// chamber counts from the next load on.
		bool test_no_key( ) {
			mouse_rig_t rig;
			rig.m_game.m_keys.clear( );
			if( !rig.start( "0.76" ) || rig.hint( ).m_shown )
				return false;

			// the load sends the console nothing and sets no divider.
			rig.load( crazy_box );
			const bool alone = rig.m_game.m_commands.empty( ) && rig.own( "0.76" ) && !rig.divides( );
			if( !( alone && !rig.m_snaps.armed( ) && offers( rig, "" ) ) )
				return false;

			// the key arms, and past the last snap it gives the mouse back.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, "0.76" ) && shows_snap( rig ) ) )
				return false;

			// played through: the card doesn't come back in this level.
			rig.m_snaps.action( "next" );
			rig.m_game.run_commands( );
			if( rig.m_snaps.armed( ) || !rig.own( "0.76" ) || rig.hint( ).m_shown )
				return false;

			// a key now: nothing arms before the next load.
			rig.m_game.m_keys[ sdk::KEY_F ] = "p2sr_snap next";
			rig.m_client.frame( );
			if( rig.m_snaps.armed( ) )
				return false;

			rig.load( crazy_box );
			return armed( rig, "0.76" ) && shows_snap( rig );
		}

		// in the full game and with the loads' row off nothing arms by itself: the card says a snap is there until the
		// player arms it, and again at the next load. a demo, a map without routes, the hint or Viewsnaps off: none.
		bool test_offer( ) {
			mouse_rig_t rig;
			rig.m_challenge = false;
			if( !rig.start( "3" ) )
				return false;

			const std::size_t listeners = rig.m_events.listener_count( event_t::frame );
			rig.load( crazy_box );

			// a route of more than one snap.
			const snap_route_t* const hard = find_route( rig.m_snaps.routes( ), "sp_a3_crazy_box", "hard" );
			if( !hard || hard->m_steps.size( ) < 2 || !rig.m_snaps.pick( *hard ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 2, 30.0f, &rig.m_state } );
			if( !offers( rig ) || rig.m_events.listener_count( event_t::frame ) != listeners )
				return false;

			// armed: the snap. Reset mouse part way: offered again.
			if( !( rig.m_snaps.action( "next" ) && shows_snap( rig ) && rig.m_snaps.action( "reset" ) && offers( rig ) ) )
				return false;

			// played through: not again until the next load.
			for( int press = 0; press < 20 && ( press == 0 || rig.m_snaps.armed( ) ); ++press )
				rig.m_snaps.action( "next" );

			const bool done = !rig.m_snaps.armed( ) && !rig.hint( ).m_shown;
			rig.load( crazy_box );
			if( !done || !offers( rig ) )
				return false;

			// the loads' row off in challenge mode.
			rig.m_challenge = true;
			rig.m_config.set_toggle( rig.row( auto_arm_setting ), false );
			rig.load( crazy_box );
			if( !offers( rig ) || rig.m_snaps.armed( ) )
				return false;

			// the hint, and Viewsnaps, off and on.
			rig.m_config.set_toggle( rig.row( hint_setting ), false );
			const bool hidden = !rig.hint( ).m_shown;

			rig.m_config.set_toggle( rig.row( hint_setting ), true );
			rig.turn( false );
			const bool off = !rig.hint( ).m_shown;

			rig.turn( true );
			if( !hidden || !off || !offers( rig ) )
				return false;

			// a route with an intro keeps its own card, with the key.
			rig.m_challenge = false;
			rig.load( "sp_a3_portal_intro" );
			const hint_view_t& intro = rig.hint( );
			if( !( intro.m_shown && intro.m_label == "Setup" && intro.m_key == "F" ) )
				return false;

			// a demo, then a map without routes.
			rig.m_demo = true;
			rig.load( crazy_box );
			const bool demo = !rig.hint( ).m_shown;

			rig.m_demo = false;
			rig.load( "sp_a1_intro1" );

			return demo && !rig.m_snaps.route( ) && !rig.hint( ).m_shown;
		}

		// Try snap says the same, and leaves the mouse and the map's route as they are.
		bool test_try_without_key( ) {
			mouse_rig_t rig;
			rig.m_game.m_keys.clear( );
			if( !rig.start( "3" ) )
				return false;

			rig.load( crazy_box );
			const snap_route_t* const own  = rig.m_snaps.route( );
			const snap_route_t* const hard = find_route( rig.m_snaps.routes( ), "sp_a3_crazy_box", "hard" );
			if( !own || !hard || own == hard || rig.m_snaps.try_step( *hard, 0 ) )
				return false;

			const std::string said = std::string{ unarmed_title } + ": " + no_key_text + "\n";
			if( !( rig.m_client.toasts( ) == said && !rig.m_snaps.armed( ) && rig.m_snaps.route( ) == own &&
			       rig.m_game.m_commands.empty( ) ) )
				return false;

			// with a key it arms.
			rig.m_game.m_keys[ sdk::KEY_F ] = "p2sr_snap next";
			return rig.m_snaps.try_step( *hard, 0 ) && rig.m_snaps.route( ) == hard && armed( rig, "3" );
		}

		// a row of the card that goes keeps its text and its label while it fades out.
		bool test_card_label( ) {
			hud_world_t world;
			if( !world.start( ) )
				return false;

			auto& card = world.get< ViewsnapHud >( );

			// a snap, then the card that says why none is armed.
			hint_view_t snap;
			snap.m_shown = true;
			snap.m_label = "Move";
			snap.m_move  = "1 up 1 right";
			card.show( snap );

			hint_view_t unarmed;
			unarmed.m_shown = true;
			unarmed.m_title = offer_title;
			unarmed.m_note  = no_key_text;
			card.show( unarmed );

			return text_is( card.*g_label, "Move" );
		}

		// a custom action that runs a command in a place.
		custom_actions::action_t snap_action( const char* command, settings::condition_t where ) {
			custom_actions::action_t action;
			action.m_id            = 7;
			action.m_name          = "Snaps";
			action.m_place.m_where = where;
			action.m_steps         = { { custom_actions::step_kind_t::game_action, command, "" } };

			return action;
		}

		// the game's binds, by key code.
		using binds_t = std::map< std::int32_t, std::string >;

		// whether Arm next snap has a key in single player challenge mode.
		bool key_set( const binds_t& binds, const std::vector< custom_actions::action_t >& actions = { } ) {
			TestClient client;
			client.game( ).m_keys = binds;

			return arm_key( client.client( ).game( ), actions, { single_player | challenge_mode, crazy_box } ) !=
			       sdk::KEY_NONE;
		}

		// Arm next snap has a key: a bind of its own, a part of one, or a custom action's that works here. Reset mouse
		// alone isn't one.
		bool test_arm_key_set( ) {
			// the binds.
			if( key_set( { } ) || key_set( { { 5, "p2sr_snap reset" }, { 6, "p2sr_snap prev" }, { 7, "+jump" } } ) )
				return false;

			if( !( key_set( { { 5, "p2sr_snap next" } } ) &&
			       key_set( { { settings::key_last, "+jump; p2sr_snap next" } } ) ) )
				return false;

			// one from before the command was renamed, which only a level start moves.
			if( !key_set( { { 5, "p2sr_viewsnap next" } } ) || key_set( { { 5, "p2sr_viewsnap reset" } } ) )
				return false;

			// a custom action, through its bind.
			const custom_actions::action_t anywhere_here = snap_action( "p2sr_snap next", anywhere );
			const binds_t                  bound{ { 9, custom_actions::action_bind( anywhere_here.m_id ) } };
			if( key_set( { }, { anywhere_here } ) || !key_set( bound, { anywhere_here } ) )
				return false;

			// one for another place, and one that resets the mouse.
			if( key_set( bound, { snap_action( "p2sr_snap next", settings::only_in::coop ) } ) ||
			    key_set( bound, { snap_action( "p2sr_snap reset", anywhere ) } ) )
				return false;

			// a key of its own, which only works in its place.
			custom_actions::action_t here = snap_action( "p2sr_snap next", challenge_mode );
			custom_actions::action_t away = snap_action( "p2sr_snap next", settings::only_in::coop );
			here.m_keys                   = { 12 };
			away.m_keys                   = { 12 };

			return key_set( { }, { here } ) && !key_set( { }, { away } );
		}

		// a map with a route of two snaps, where no load arms.
		constexpr const char* two_snaps{ "sp_a2_bts4" };

		// the armed snap shows its hint and stays however the player moves; the player arms the next, then resets.
		bool arms_and_steps( mouse_rig_t& rig ) {
			// the first step's hint, and a divider armed for it.
			const hint_view_t& hint = rig.hint( );
			if( !shows_snap( rig ) || hint.m_step != 1 || hint.m_steps != 2 || hint.m_label != "Move" ||
			    !hint.m_note.empty( ) || !rig.divides( ) )
				return false;

			// frames pass and the player moves: nothing advances, the same snap stays armed.
			for( std::uint64_t frame = 2; frame < 100; ++frame ) {
				rig.look( static_cast< float >( frame ) - 50.0f, 1.5f * static_cast< float >( frame ) );
				rig.m_events.dispatch( frame_event_t{ frame, 0.016f, &rig.m_state } );
			}

			if( !rig.m_snaps.armed( ) || hint.m_step != 1 )
				return false;

			// the player arms the next snap zoomed in, which the card warns of.
			rig.m_state.m_player.m_buttons = sdk::IN_ZOOM;
			if( !rig.m_snaps.action( "next" ) || hint.m_step != 2 || hint.m_steps != 2 || hint.m_note.empty( ) )
				return false;

			// Reset mouse: the mouse comes back.

			if( !rig.m_snaps.action( "reset" ) || rig.m_snaps.armed( ) || rig.divides( ) )
				return false;

			rig.m_game.run_commands( );
			return rig.m_cvars[ "m_rawinput" ] == "0";
		}

		// a restarted map and a reset run disarm and put the mouse values back at once.
		bool disarms_on_reset( mouse_rig_t& rig ) {
			for( int reset = 0; reset < 2; ++reset ) {
				if( !( rig.m_snaps.action( "next" ) && rig.m_snaps.armed( ) && rig.divides( ) ) )
					return false;

				rig.m_game.run_commands( );

				if( reset == 0 )
					rig.m_events.dispatch( restart_event_t{ two_snaps, 2 } );
				else
					rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );

				if( rig.m_snaps.armed( ) || !rig.sent( "sensitivity \"3\"" ) || rig.divides( ) )
					return false;
			}

			return true;
		}

		// turning the feature on leaves m_rawinput alone; arming sets it to 1 and Reset mouse puts the player's 0 back.
		// like srconfigs, an armed snap never notices the mouse: the next one arms only when the player asks.
		bool test_arm_flow( ) {
			mouse_rig_t rig;
			rig.m_challenge                        = false;
			rig.m_game.m_variables[ "m_rawinput" ] = "0";
			if( !rig.install( ) )
				return false;

			// Viewsnaps come on in the level.
			rig.m_client.frame( );
			rig.load( two_snaps );
			add_mouse_read( rig.m_client.client( ) );

			// the hint, like viewsnaps, is on by default.
			const setting_id_t hint = rig.m_config.find( hint_setting );
			if( !( hint != invalid_setting && rig.m_config.toggle( hint ) &&
			       feature_info( viewsnaps::Viewsnaps::which( ) ).m_default == 1 ) )
				return false;

			// the mouse is untouched until Arm next snap.
			if( !rig.m_game.m_commands.empty( ) || !rig.m_client.toasts( ).empty( ) )
				return false;

			if( !( rig.m_snaps.route( ) && rig.m_snaps.route( )->m_steps.size( ) == 2 && rig.m_snaps.action( "next" ) &&
			       rig.m_snaps.armed( ) ) )
				return false;

			rig.m_game.run_commands( );
			return rig.m_cvars[ "m_rawinput" ] == "1" && arms_and_steps( rig ) && disarms_on_reset( rig );
		}

		// how often a snap was armed since the console ran its lines: each time turns raw input on.
		std::ptrdiff_t times_armed( const mouse_rig_t& rig ) {
			const std::vector< std::string >& lines = rig.m_game.m_commands;
			return std::count( lines.begin( ), lines.end( ), "m_rawinput 1" );
		}

		// the map load arms, setting the divider before the level's first frame; a CM restart's level start changes
		// nothing.
		bool load_arms_before_first_frame( mouse_rig_t& rig ) {
			rig.m_events.dispatch( map_loaded_event_t{ crazy_box } );
			if( !( rig.m_snaps.armed( ) && rig.divides( ) && times_armed( rig ) == 1 && rig.sent( "m_customaccel 0" ) ) )
				return false;

			// a CM restart's level start: the restart and its timer reset come first; nothing changes.
			rig.m_events.dispatch( restart_event_t{ crazy_box, 2 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			rig.m_events.dispatch( level_start_event_t{ crazy_box, 2 } );
			if( !( rig.m_snaps.armed( ) && rig.divides( ) && times_armed( rig ) == 1 ) )
				return false;

			rig.m_game.run_commands( );
			return rig.m_cvars[ "sensitivity" ] != "3";
		}

		// the level end's timer reset disarms; its commands still wait in the console when the next map load arms,
		// which keeps the player's values.
		bool level_end_disarms( mouse_rig_t& rig ) {
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 200 } );
			if( rig.m_snaps.armed( ) || rig.divides( ) )
				return false;

			rig.m_events.dispatch( map_loaded_event_t{ crazy_box } );
			if( !( rig.m_snaps.armed( ) && rig.divides( ) && times_armed( rig ) == 1 ) )
				return false;

			rig.m_game.run_commands( );
			rig.m_events.dispatch( level_start_event_t{ crazy_box, 3 } );
			if( !rig.m_snaps.armed( ) || times_armed( rig ) != 0 )
				return false;

			// Reset mouse gives the player's own back.
			if( !( rig.m_snaps.action( "reset" ) && !rig.m_snaps.armed( ) ) )
				return false;

			rig.m_game.run_commands( );
			return rig.m_cvars[ "sensitivity" ] == "3" && rig.m_cvars[ "m_yaw" ] == "0.022";
		}

		// outside challenge mode neither event arms.
		bool fullgame_load_arms_nothing( mouse_rig_t& rig ) {
			rig.m_challenge = false;
			rig.load( crazy_box );

			return !rig.m_snaps.armed( ) && !rig.divides( );
		}

		// a challenge mode load arms Crazy Box's first snap at its map load, before any frame of the map reads the
		// mouse. a level end's timer reset puts the mouse back, and a fullgame load arms nothing.
		bool test_cm_load_arms_first( ) {
			mouse_rig_t rig;
			rig.m_cvars.erase( "m_customaccel" );
			rig.enter( crazy_box );

			return rig.start_client( ) && load_arms_before_first_frame( rig ) && level_end_disarms( rig ) &&
			       fullgame_load_arms_nothing( rig );
		}

		// -- Practice --

		// a route for challenge mode only is there in challenge mode, one for the full game out of it, in Practice as in
		// Run mode.
		bool test_practice_routes( ) {
			const std::vector< snap_route_t > routes = read_route_folder( base_folder( ), true );

			for( const bool in_practice : { false, true } ) {
				for( const bool in_challenge : { false, true } ) {
					const settings::condition_t possible = route_conditions( chamber( in_practice, in_challenge ) );
					const std::string           category = srconfigs_category( in_challenge, false, false );

					const bool blocker = route_for( routes, { possible, "sp_a2_column_blocker" }, category, "" );
					const bool jump    = route_for( routes, { possible, "sp_a3_jump_intro" }, category, "" );
					if( blocker != in_challenge || jump == in_challenge )
						return false;
				}
			}

			// Run mode is as the rows' places have it. a route for Practice only stays one.
			const settings::play_t run = chamber( false, true );
			return route_conditions( run ) == settings::possible_conditions( run ) &&
			       settings::condition_holds( settings::only_in::practice, route_conditions( chamber( true, true ) ) );
		}

		// a load in Practice arms the first snap as it does out of it: with the chamber's challenge mode on.
		bool test_practice_load( ) {
			for( const bool in_practice : { false, true } ) {
				for( const bool in_challenge : { false, true } ) {
					mouse_rig_t rig;
					rig.m_challenge = in_challenge;
					if( !rig.start( "3" ) )
						return false;

					rig.play_in( in_practice );
					rig.load( "sp_a2_bts3" );
					if( rig.m_snaps.armed( ) != in_challenge )
						return false;
				}
			}

			return true;
		}

		// a player with two routes of their own for a map: Careful for Practice only, then Fast.
		struct two_routes_rig_t : mouse_rig_t {
			// a route of two snaps, to this yaw and back.
			static snap_route_t turning( const char* name, settings::condition_t where, float yaw ) {
				snap_route_t route;
				route.m_name           = name;
				route.m_places.m_where = where;
				route.m_places.m_maps  = { crazy_box };
				route.m_steps          = { step_of( 0.0f, 0.0f, 0.0f, yaw ), step_of( 0.0f, yaw, 0.0f, 0.0f ) };

				return route;
			}

			// in the map's challenge mode, with the first snap armed.
			bool start_in( bool in_practice ) {
				const std::vector< snap_route_t > routes{
				    turning( "Careful", settings::only_in::practice, 90.0f ), turning( "Fast", anywhere, -45.0f ) };
				play_in( in_practice );
				if( !write_route_folder( m_user, routes ) || !start( "0.76" ) )
					return false;

				load( crazy_box );
				return armed( *this, "0.76" );
			}

			bool route_is( const char* name ) const {
				return m_snaps.route( ) && m_snaps.route( )->m_name == name;
			}

			// the mouse is set for this snap, with the dividers that the rows ask for.
			bool set_for( const snap_step_t& step ) {
				m_game.run_commands( );

				const auto    divider = static_cast< std::uint32_t >( m_config.integer( row( divider_setting ) ) );
				snap_values_t values;
				if( !m_snaps.armed( ) || !snap_values( step, 0.76f, divider, values ) )
					return false;

				const bool            automatic = m_config.toggle( row( auto_divider_setting ) );
				const axis_dividers_t dividers  = snap_dividers( step, values, 0.76f, 0.022f, automatic );

				return m_cvars[ "sensitivity" ] == viewsnaps::value_text( values.m_sensitivity ) &&
				       m_cvars[ "m_yaw" ] == viewsnaps::value_text( values.m_yaw ) &&
				       this->divider( ).divider_x( ) == dividers.m_x && this->divider( ).divider_y( ) == dividers.m_y;
			}
		};

		// a route for Practice only is the map's as soon as Practice is on, also in the level, and no longer than that.
		bool test_practice_switched( ) {
			two_routes_rig_t rig;
			if( !rig.start_in( false ) || !rig.route_is( "Fast" ) )
				return false;

			rig.play_in( true );
			if( !rig.route_is( "Careful" ) )
				return false;

			rig.play_in( false );
			return rig.route_is( "Fast" );
		}

		// the armed snap's route isn't the map's any more: the mouse stays set for that snap, also with another divider,
		// until the player puts it back or goes on, with the first snap of the route the map has now.
		bool test_armed_route_gone( ) {
			const snap_step_t second = two_routes_rig_t::turning( "", anywhere, 90.0f ).m_steps[ 1 ];
			const snap_step_t first  = two_routes_rig_t::turning( "", anywhere, -45.0f ).m_steps[ 0 ];

			two_routes_rig_t rig;
			if( !( rig.start_in( true ) && rig.m_snaps.action( "next" ) && rig.set_for( second ) ) )
				return false;

			// the card only says how to put the mouse back.
			rig.play_in( false );
			const hint_view_t& hint = rig.hint( );
			if( !( rig.set_for( second ) && hint.m_shown && hint.m_title == "Armed" && hint.m_label == "Reset" &&
			       hint.m_steps == 0 ) )
				return false;

			// another divider is for the same snap.
			if( !( rig.m_config.set_toggle( rig.row( auto_divider_setting ), false ) &&
			       rig.m_config.set_integer( rig.row( divider_setting ), 750 ) && rig.set_for( second ) &&
			       rig.divider( ).divider_x( ) == 750 ) )
				return false;

			// it has none before it here, and the next one is the first.
			if( !( rig.m_snaps.action( "prev" ) && rig.set_for( second ) ) )
				return false;

			if( !( rig.m_snaps.action( "next" ) && rig.set_for( first ) && hint.m_step == 1 ) )
				return false;

			// Reset mouse still gives the player their own.
			rig.play_in( true );
			rig.m_snaps.action( "reset" );
			rig.m_game.run_commands( );
			return !rig.m_snaps.armed( ) && rig.own( "0.76" );
		}

		// a snap that a load armed is for that level: the next load puts the mouse back when it arms none, as in the full
		// game or while a demo plays. one the player armed stays until they reset it.
		bool test_next_load_puts_back( ) {
			mouse_rig_t rig;
			if( !rig.start( "0.76" ) )
				return false;

			// the game may still be in challenge mode while a demo plays.
			for( const bool demo : { true, false } ) {
				rig.m_demo      = false;
				rig.m_challenge = true;
				rig.load( crazy_box );
				if( !armed( rig, "0.76" ) )
					return false;

				rig.m_demo      = demo;
				rig.m_challenge = demo;
				rig.load( crazy_box );
				rig.m_game.run_commands( );
				if( rig.m_snaps.armed( ) || !rig.own( "0.76" ) )
					return false;
			}

			// the player's own.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, "0.76" ) ) )
				return false;

			rig.load( crazy_box );
			if( !armed( rig, "0.76" ) )
				return false;

			// Viewsnaps off puts that one back too.
			rig.turn( false );
			rig.m_game.run_commands( );
			return !rig.m_snaps.armed( ) && rig.own( "0.76" );
		}

		// a started client, in the chamber as the engine would tell it.
		struct client_rig_t {
			bool                      m_demo{ };  // the levels are a demo's
			TempFolder                m_folder{ "viewsnaps_client" };
			std::unique_ptr< Client > m_client{ std::make_unique< Client >( ) };

			// the community's routes as the player's own (they lie beside the client's library, not the tests), a size of
			// the crosshair for Practice, and nothing goes online.
			bool start( ) {
				write_route_folder( m_folder.file( "viewsnaps/user" ), read_route_folder( base_folder( ), true ) );
				write_file( m_folder.file( "settings.ini" ),
				            "version = 3\ntriggers_base_updates = 0\nviewsnaps_base_updates = 0\n"
				            "feature_crosshair_pixels = 32\nfeature_crosshair_pixels @ practice = 48\n" );

				return m_client->startup( { m_folder.path( ), false } );
			}

			void load( const char* map, bool in_practice, bool in_challenge ) {
				auto& state            = const_cast< game_state_t& >( m_client->game_state( ) );
				state.m_challenge_mode = in_challenge;
				state.m_demo_playback  = m_demo;
				copy_text( state.m_map, map );

				m_client->set_mode( in_practice ? run_mode_t::practice : run_mode_t::run );
				m_client->events( ).dispatch( map_loaded_event_t{ state.m_map } );
				m_client->events( ).dispatch( level_start_event_t{ state.m_map, 1 } );
			}

			bool works( settings::condition_t where ) const {
				return custom_actions::works_here( { where, {} }, m_client->get< settings::FeatureSettings >( ).here( ) );
			}
		};

		// the route follows the chamber's mode; a row's value and a custom action for Practice hold in Practice, and an
		// action for challenge mode only out of it.
		bool places_follow( client_rig_t& rig, bool in_practice, bool in_challenge ) {
			rig.load( "sp_a2_column_blocker", in_practice, in_challenge );

			const bool routed    = rig.m_client->get< Viewsnaps >( ).route( ) != nullptr;
			const int  pixels    = rig.m_client->feature( CrosshairScale::which( ) );
			const bool route     = routed == in_challenge;
			const bool row       = pixels == ( in_practice ? 48 : 32 );
			const bool action    = rig.works( settings::only_in::practice ) == in_practice;
			const bool cm_action = rig.works( challenge_mode ) == ( in_challenge && !in_practice );
			const bool right     = route && row && action && cm_action;

			if( !right )
				std::printf( "\n  practice %d, challenge mode %d: route=%d row=%d action=%d cm_action=%d\n", in_practice,
				             in_challenge, route, row, action, cm_action );

			return right;
		}

		// in Practice Column Blocker has its challenge mode route with its challenge mode on, and none with it off, as in
		// Run mode. the places of the settings rows and the custom actions keep Practice as a mode of its own.
		bool test_practice_in_client( ) {
			client_rig_t rig;
			if( !rig.start( ) )
				return false;

			bool follow = true;

			for( const bool in_practice : { true, false } ) {
				for( const bool in_challenge : { true, false } )
					follow = places_follow( rig, in_practice, in_challenge ) && follow;
			}

			rig.m_client->shutdown( );
			return follow;
		}

		// a demo's load arms no snap, although the game stays in challenge mode after the player's last session.
		bool test_demo_in_client( ) {
			client_rig_t rig;
			if( !rig.start( ) )
				return false;

			Client& client = *rig.m_client;
			client.events( ).dispatch( frame_event_t{ 1, 1.0f / 60.0f, &client.game_state( ) } );
			add_mouse_read( client );

			// no key is bound here: a load that would arm says so.
			const Viewsnaps& snaps = client.get< Viewsnaps >( );
			rig.load( "sp_a3_crazy_box", false, true );
			const hint_view_t& hint      = snaps.*g_hint;
			const bool         would_arm = hint.m_shown && hint.m_title == offer_title;

			rig.m_demo = true;
			rig.load( "sp_a2_bts3", false, true );
			const bool quiet = snaps.route( ) && !snaps.armed( ) && !hint.m_shown;

			client.shutdown( );
			return would_arm && quiet;
		}

		// -- what a demo says of a load --

		// a client with Viewsnaps on and the hints off.
		bool start_without_hints( client_rig_t& rig ) {
			if( !rig.start( ) )
				return false;

			Client& client = *rig.m_client;
			client.events( ).dispatch( frame_event_t{ 1, 1.0f / 60.0f, &client.game_state( ) } );
			add_mouse_read( client );

			Config&            config = client.config( );
			const setting_id_t hint   = config.find( hint_setting );

			return hint != invalid_setting && config.set_toggle( hint, false );
		}

		// what the demo says of the load is so: the reason, the step, the mouse's divider and no hint.
		bool load_told( client_rig_t& rig, const char* load, bool arms ) {
			Client&           client = *rig.m_client;
			states_t          states = states_of( client.get< Viewsnaps >( ) );
			const std::string route  = states[ "viewsnaps" ];
			const std::string armed  = states[ "viewsnap_armed" ];

			// what the mouse really has.
			const CountDivider& divider = client.get< MouseReads >( ).mouse( ).count_divider( );
			const bool          divides = divider.divider_x( ) * divider.divider_y( ) > 1;

			const bool reason = route.find( std::string{ " last_load=" } + load ) != std::string::npos;
			const bool step   = ( armed != "off" ) == arms && client.get< Viewsnaps >( ).armed( ) == arms;
			const bool right  = reason && step && divides == arms && states[ "viewsnap_hint" ] == "off card=none";

			if( !right )
				std::printf( "\n  %s: %s; %s; %s; divides %d\n", load, route.c_str( ), armed.c_str( ),
				             states[ "viewsnap_hint" ].c_str( ), divides );

			return right;
		}

		// a demo has why a load armed nothing, with the hints off and at the same chamber again. a custom action with a key
		// here counts as one, and what the player does later leaves the load's answer.
		bool test_load_in_a_demo( ) {
			client_rig_t rig;
			if( !start_without_hints( rig ) )
				return false;

			// the same chamber twice without a key.
			for( int load = 0; load < 2; ++load ) {
				rig.load( "sp_a3_crazy_box", false, true );

				if( !load_told( rig, "no_key", false ) )
					return false;
			}

			// an action with a key of its own there.
			auto&               actions = rig.m_client->get< custom_actions::CustomActions >( );
			const std::uint32_t snaps   = actions.add( "Snaps" );
			const bool          bound   = actions.add_step( snaps, { custom_actions::step_kind_t::game_action, "p2sr_snap next", "" } ) &&
			                   actions.add_key( snaps, settings::key_named( "f" ) );

			rig.load( "sp_a3_crazy_box", false, true );
			if( !bound || !load_told( rig, "armed", true ) )
				return false;

			// the player's own reset and snap.
			Viewsnaps& viewsnaps = rig.m_client->get< Viewsnaps >( );
			viewsnaps.action( "reset" );
			const bool put_back = load_told( rig, "armed", false );

			viewsnaps.action( "next" );
			const bool by_player = load_told( rig, "armed", true ) &&
			                       states_of( viewsnaps )[ "viewsnap_armed" ].rfind( "by_player ", 0 ) == 0;
			viewsnaps.action( "reset" );

			// a load out of challenge mode has its own answer.
			rig.load( "sp_a3_crazy_box", false, false );
			const bool outside = load_told( rig, "not_challenge_mode", false );

			rig.m_client->shutdown( );
			return put_back && by_player && outside;
		}

		constexpr test_t tests[]{
		    { "viewsnaps restore the exact sensitivity", test_restore_verbatim },
		    { "viewsnaps a CM load arms before the first input", test_cm_load_arms_first },
		    { "viewsnaps raw input and arming by hand", test_arm_flow },
		    { "viewsnaps the load row off puts the mouse back", test_auto_arm_off },
		    { "viewsnaps no key, no snap", test_no_key },
		    { "viewsnaps a snap is offered while none is armed", test_offer },
		    { "viewsnaps Try snap without a key", test_try_without_key },
		    { "viewsnaps the card's label fades with its row", test_card_label },
		    { "viewsnaps a key for Arm next snap", test_arm_key_set },
		    { "viewsnaps routes in Practice", test_practice_routes },
		    { "viewsnaps a load in Practice", test_practice_load },
		    { "viewsnaps Practice in the client", test_practice_in_client },
		    { "viewsnaps Practice switched in the level", test_practice_switched },
		    { "viewsnaps an armed snap whose route is gone", test_armed_route_gone },
		    { "viewsnaps the next load puts a load's snap back", test_next_load_puts_back },
		    { "viewsnaps no snap arms at a demo's load", test_demo_in_client },
		    { "viewsnaps a load's answer in a demo", test_load_in_a_demo },
		};
	}

	const add_tests_t add{ tests };
}
