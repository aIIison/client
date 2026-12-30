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
#include "ui.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps_test_support.h"
#include "visuals/crosshair_scale.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a single player chamber, in Practice or not, loaded in challenge mode or not.
		settings::play_t chamber( bool in_practice, bool in_challenge ) {
			settings::play_t play{ };
			play.m_in_level       = true;
			play.m_blue           = true;
			play.m_challenge_mode = in_challenge;
			play.m_practice       = in_practice;

			return play;
		}

		// an engine for the restore paths: the console sets a cvar's text
		// verbatim, as the game does, and the float is read from it.
		struct engine_rig_t {
			Events                               m_events;
			Config                               m_config;
			settings::HeldValues                 m_held;
			viewsnaps::Viewsnaps                 m_snaps;
			std::map< std::string, std::string > m_cvars{ { "sensitivity", "3" },
			                                              { "m_yaw", "0.022" },
			                                              { "m_customaccel", "0" },
			                                              { "m_rawinput", "1" },
			                                              { "m_pitch", "0.022" } };
			std::vector< std::string >           m_commands;
			std::vector< std::string >           m_toasts;
			const char*                          m_map{ "sp_a3_crazy_box" };
			bool                                 m_challenge{ true };
			bool                                 m_practice{ };
			std::uint32_t                        m_divider_x{ 1 };
			std::uint32_t                        m_divider_y{ 1 };
			bool                                 m_key_set{ true };  // Arm next snap has a key
			int                                  m_asked{ };         // how often that was asked
			std::uint64_t                        m_frame{ };
			std::string                          m_user;  // the folder of the player's own routes; empty for none

			void run_console( ) {
				for( const std::string& command : m_commands ) {
					const std::size_t space = command.find( ' ' );
					if( space != std::string::npos )
						m_cvars[ command.substr( 0, space ) ] = command.substr( space + 1 );
				}

				m_commands.clear( );
			}

			static bool run_command( void* context, const char* command ) {
				static_cast< engine_rig_t* >( context )->m_commands.emplace_back( command );

				return true;
			}

			static bool read_cvar( void* context, const char* name, float& value ) {
				std::string text;

				if( !read_cvar_text( context, name, text ) )
					return false;

				value = static_cast< float >( std::atof( text.c_str( ) ) );

				return true;
			}

			static bool read_held( void* context, settings::held_kind_t, const char* name, std::string& text ) {
				return read_cvar_text( context, name, text );
			}

			static bool send_held( void* context, settings::held_kind_t, const char* name, const char* text, bool ) {
				return run_command( context, ( std::string{ name } + " " + text ).c_str( ) );
			}

			static bool read_cvar_text( void* context, const char* name, std::string& text ) {
				const auto& self  = *static_cast< const engine_rig_t* >( context );
				const auto  found = self.m_cvars.find( name );

				if( found == self.m_cvars.end( ) )
					return false;

				text = found->second;

				return true;
			}

			static void where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
				const auto& self = *static_cast< const engine_rig_t* >( context );

				challenge = self.m_challenge;
				here      = { route_conditions( chamber( self.m_practice, challenge ) ), self.m_map };
				category  = srconfigs_category( challenge, false, false );
			}

			static void set_divider( void* context, std::uint32_t x, std::uint32_t y ) {
				auto& self       = *static_cast< engine_rig_t* >( context );
				self.m_divider_x = x;
				self.m_divider_y = y;
			}

			static bool arm_key_set( void* context ) {
				auto& self = *static_cast< engine_rig_t* >( context );
				++self.m_asked;

				return self.m_key_set;
			}

			static void toast( void* context, const char* text, bool ) {
				static_cast< engine_rig_t* >( context )->m_toasts.emplace_back( text );
			}

			void frame( float seconds = 0.016f ) {
				m_events.dispatch( frame_event_t{ ++m_frame, seconds, nullptr } );
			}

			void load( ) {
				m_events.dispatch( map_loaded_event_t{ m_map } );
				m_events.dispatch( level_start_event_t{ m_map, 1 } );
			}

			// a player with their own mouse values and Viewsnaps on, in no map yet.
			bool start( const char* sensitivity ) {
				m_cvars[ "sensitivity" ]   = sensitivity;
				m_cvars[ "m_customaccel" ] = "1";
				m_cvars[ "m_rawinput" ]    = "0";
				if( !install( ) )
					return false;

				frame( );
				m_snaps.set_enabled( true );
				return true;
			}

			setting_id_t row( const char* name ) const {
				return m_config.find( name );
			}

			bool install( ) {
				static const std::string routes = base_folder( );
				viewsnaps::sources_t     sources{ };
				sources.m_events      = &m_events;
				sources.m_config      = &m_config;
				sources.m_context     = this;
				sources.m_base_folder = routes.c_str( );
				sources.m_user_folder = m_user.empty( ) ? nullptr : m_user.c_str( );
				sources.m_run         = run_command;
				sources.m_cvar        = read_cvar;
				sources.m_held        = &m_held;
				sources.m_where       = where;
				sources.m_set_divider = set_divider;

				sources.m_arm_key_set = arm_key_set;
				sources.m_toast       = toast;

				return m_held.install( m_config, { this, read_held, send_held } ) && m_snaps.install( sources );
			}

			// the player's own values, exactly as they set them (raw input off too).
			bool own( const char* sensitivity ) const {
				return m_cvars.at( "sensitivity" ) == sensitivity && m_cvars.at( "m_yaw" ) == "0.022" &&
				       m_cvars.at( "m_customaccel" ) == "1" && m_cvars.at( "m_rawinput" ) == "0";
			}
		};

		// armed: the console has the snap's values, with acceleration off and raw input on.
		bool armed( engine_rig_t& rig, const char* sensitivity ) {
			rig.run_console( );

			return rig.m_snaps.armed( ) && rig.m_cvars[ "sensitivity" ] != sensitivity &&
			       rig.m_cvars[ "m_customaccel" ] == "0" && rig.m_cvars[ "m_rawinput" ] == "1";
		}

		// a key press arms; Reset mouse, a restart and a run's timer reset put the values back.
		bool restores_on_reset( engine_rig_t& rig, const char* sensitivity ) {
			// a key press arms, Reset mouse puts it back.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( armed( rig, sensitivity ) && rig.m_snaps.action( "reset" ) ) )
				return false;

			rig.run_console( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			// a restart and a run's timer reset.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_events.dispatch( restart_event_t{ "sp_a3_crazy_box", 2 } );
			rig.run_console( );
			if( !( !rig.m_snaps.armed( ) && rig.own( sensitivity ) ) )
				return false;

			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			rig.run_console( );
			if( !( !rig.m_snaps.armed( ) && rig.own( sensitivity ) ) )
				return false;

			return true;
		}

		// the CM restart: the load puts the values back and arms again; the level end's reset whose commands still wait
		// in the console when the next load arms keeps the player's own.
		bool restores_on_cm_restart( engine_rig_t& rig, const char* sensitivity ) {
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			// the load sends the player's value back, then arms.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			if( !( std::find( rig.m_commands.begin( ), rig.m_commands.end( ),
			                  std::string{ "sensitivity " } + sensitivity ) != rig.m_commands.end( ) &&
			       armed( rig, sensitivity ) ) )
				return false;

			// a level end's reset, then the next load.
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 3 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 200 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( armed( rig, sensitivity ) && rig.m_snaps.action( "reset" ) ) )
				return false;

			rig.run_console( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			return true;
		}

		// the game ends while armed, its commands never run: the config gets the player's values, and a start with the
		// snap's ones puts them back.
		bool restores_at_the_next_start( engine_rig_t& rig, const char* sensitivity ) {
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			player_cvars_t held;
			rig.m_held.add_held( held );
			if( !( held.size( ) == 4 && held[ 0 ].m_name == "sensitivity" && held[ 0 ].m_text == sensitivity ) )
				return false;

			rig.m_held.end_rows( );

			engine_rig_t next;
			next.m_cvars = rig.m_cvars;
			if( !( next.install( ) ) )
				return false;

			const char* record = settings::HeldValues::record_setting;
			if( !( next.m_config.set_text( next.m_config.find( record ),
			                               rig.m_config.text( rig.m_config.find( record ) ) ) ) )
				return false;

			next.m_held.put_back_record( );
			next.run_console( );
			next.m_held.end_record( );
			if( !( next.own( sensitivity ) ) )
				return false;

			next.m_snaps.remove( );

			return true;
		}

		// Arm when the map loads off: the load arms nothing, and a key press still does.
		bool auto_arm_off_arms_nothing( ) {
			// the row is off.
			engine_rig_t rig;
			if( !( rig.install( ) ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			rig.m_snaps.set_enabled( true );
			const setting_id_t auto_arm = rig.m_config.find( auto_arm_setting );
			if( !( auto_arm != invalid_setting && rig.m_config.toggle( auto_arm ) &&
			       rig.m_config.set_toggle( auto_arm, false ) ) )
				return false;

			// the load arms nothing; a key press does.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( !rig.m_snaps.armed( ) && rig.m_snaps.action( "next" ) && rig.m_snaps.armed( ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// every path that disarms puts the player's sensitivity back as the very text they had.
		bool test_restore_verbatim( ) {
			for( const char* sensitivity : { "0.76", "1.2", "3" } ) {
				// the player's own values, with acceleration and raw input as they are not when armed.
				engine_rig_t rig;
				if( !rig.start( sensitivity ) )
					return false;

				if( !restores_on_reset( rig, sensitivity ) || !restores_on_cm_restart( rig, sensitivity ) ||
				    !restores_at_the_next_start( rig, sensitivity ) )
					return false;

				rig.m_snaps.remove( );
			}

			return auto_arm_off_arms_nothing( );
		}

		// a load armed a snap: the row off puts the player's values back, also after a divider row armed it again.
		bool row_off_puts_back( engine_rig_t& rig ) {
			const setting_id_t auto_arm = rig.row( auto_arm_setting );
			if( !armed( rig, "0.76" ) )
				return false;

			// other dividers: still the load's snap, and still armed.
			const std::uint32_t before = rig.m_divider_x * rig.m_divider_y;
			if( !( rig.m_config.set_toggle( rig.row( auto_divider_setting ), false ) &&
			       rig.m_config.set_integer( rig.row( divider_setting ), 750 ) ) )
				return false;

			if( !( armed( rig, "0.76" ) && rig.m_divider_x * rig.m_divider_y != before ) )
				return false;

			if( !rig.m_config.set_toggle( auto_arm, false ) || rig.m_snaps.armed( ) )
				return false;

			rig.run_console( );
			const bool back = rig.own( "0.76" ) && rig.m_divider_x == 1 && rig.m_divider_y == 1;

			// the rows as they were, for the next load.
			return back && rig.m_config.set_toggle( auto_arm, true ) &&
			       rig.m_config.set_toggle( rig.row( auto_divider_setting ), true );
		}

		// Arm when the map loads switched off puts back what a load armed, at the map load or only at the level's
		// start. a snap the player armed stays.
		bool test_auto_arm_off( ) {
			engine_rig_t rig;
			if( !rig.start( "0.76" ) )
				return false;

			// armed at the map load.
			rig.load( );
			if( !row_off_puts_back( rig ) )
				return false;

			// Viewsnaps came on after it: armed at the level's start.
			rig.m_snaps.set_enabled( false );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_snaps.set_enabled( true );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !row_off_puts_back( rig ) )
				return false;

			// the player armed one by hand after it: the row leaves that one alone.
			rig.load( );
			const setting_id_t auto_arm = rig.row( auto_arm_setting );
			const bool         stays    = armed( rig, "0.76" ) && rig.m_snaps.action( "reset" ) &&
			                   rig.m_snaps.action( "next" ) && rig.m_config.set_toggle( auto_arm, false ) &&
			                   armed( rig, "0.76" );

			rig.m_snaps.remove( );
			return stays;
		}

		// -- without a key for Arm next snap --

		constexpr const char* unarmed_title{ "Viewsnap not armed" };
		constexpr const char* no_key_text{ "Arm next snap has no key. Bind one in Settings > Keys & mouse." };

		// the card says why a load armed nothing, and nothing else.
		bool says_unarmed( const engine_rig_t& rig ) {
			const hint_view_t& hint = rig.m_snaps.hint( );

			return hint.m_shown && text_is( hint.m_title.c_str( ), unarmed_title ) &&
			       text_is( hint.m_note.c_str( ), no_key_text ) && hint.m_move.empty( ) && hint.m_steps == 0;
		}

		bool shows_snap( const engine_rig_t& rig ) {
			const hint_view_t& hint = rig.m_snaps.hint( );

			return hint.m_shown && text_is( hint.m_title.c_str( ), "Snap" ) && !hint.m_move.empty( );
		}

		// a load leaves the player's mouse alone and the card says why. the key itself always arms, and one bound in the
		// chamber counts from the next load on.
		bool test_no_key( ) {
			engine_rig_t rig;
			rig.m_key_set = false;
			if( !rig.start( "0.76" ) || rig.m_snaps.hint( ).m_shown )
				return false;

			// the load sends the console nothing and sets no divider.
			rig.load( );
			const bool alone = rig.m_commands.empty( ) && rig.own( "0.76" ) && rig.m_divider_x == 1 &&
			                   rig.m_divider_y == 1;
			if( !( alone && !rig.m_snaps.armed( ) && says_unarmed( rig ) ) )
				return false;

			// the key arms, and past the last snap it gives the mouse back.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, "0.76" ) && shows_snap( rig ) ) )
				return false;

			rig.m_snaps.action( "next" );
			rig.run_console( );
			if( rig.m_snaps.armed( ) || !rig.own( "0.76" ) || rig.m_snaps.hint( ).m_shown )
				return false;

			// a key now: nothing arms before the next load.
			rig.m_key_set = true;
			rig.frame( );
			if( rig.m_snaps.armed( ) )
				return false;

			rig.load( );
			return armed( rig, "0.76" ) && shows_snap( rig );
		}

		// the seconds until the card has gone, in frames of a fiftieth: at most 20.
		float seconds_shown( engine_rig_t& rig ) {
			float seconds{ };

			for( int frame = 0; frame < 1000 && says_unarmed( rig ); ++frame ) {
				rig.frame( 0.02f );
				seconds += 0.02f;
			}

			return seconds;
		}

		// the card shows for about ten seconds, once per chamber and not again at a restart.
		bool test_no_key_card( ) {
			engine_rig_t rig;
			rig.m_key_set = false;
			if( !rig.start( "3" ) )
				return false;

			const std::size_t listeners = rig.m_events.listener_count( event_t::frame );
			rig.load( );

			// a frame that took half a minute to load the level isn't half a minute of reading.
			rig.frame( 30.0f );
			const float seconds = seconds_shown( rig );
			if( !( seconds > 9.0f && seconds < 11.0f && !rig.m_snaps.hint( ).m_shown ) )
				return false;

			// no frame is followed after it, and only a load looks through the keys.
			const int asked = rig.m_asked;
			rig.frame( );
			if( rig.m_events.listener_count( event_t::frame ) != listeners || rig.m_asked != asked )
				return false;

			// a restart, from the disk and as challenge mode tells it.
			rig.load( );
			rig.m_events.dispatch( restart_event_t{ rig.m_map, 2 } );
			rig.m_events.dispatch( level_start_event_t{ rig.m_map, 2 } );
			if( rig.m_snaps.hint( ).m_shown )
				return false;

			// another chamber says so too, one without routes takes the card away, and back in the chamber it shows again.
			for( const char* map : { "sp_a2_bts3", "sp_a1_intro1", "sp_a2_bts3" } ) {
				rig.m_map = map;
				rig.load( );

				const bool expected = rig.m_snaps.route( ) != nullptr;
				if( says_unarmed( rig ) != expected || rig.m_snaps.hint( ).m_shown != expected )
					return false;
			}

			return rig.m_snaps.route( ) != nullptr;
		}

		// no card where no load would have armed: a map without routes, the full game, and the loads' row, the hint or
		// Viewsnaps off. switching one off takes it away.
		bool test_no_key_rows( ) {
			// where nothing arms.
			engine_rig_t rig;
			rig.m_key_set = false;
			rig.m_map     = "sp_a1_intro1";
			if( !rig.start( "3" ) )
				return false;

			rig.load( );
			const bool no_route = !rig.m_snaps.route( ) && !rig.m_snaps.hint( ).m_shown;

			rig.m_map       = "sp_a3_crazy_box";
			rig.m_challenge = false;
			rig.load( );
			if( !no_route || rig.m_snaps.hint( ).m_shown )
				return false;

			// the hint off at the load: no card, also once it's on. the next attempt says so.
			rig.m_challenge = true;
			rig.m_config.set_toggle( rig.row( hint_setting ), false );
			rig.load( );
			const bool off = !rig.m_snaps.hint( ).m_shown;

			rig.m_config.set_toggle( rig.row( hint_setting ), true );
			if( !off || rig.m_snaps.hint( ).m_shown )
				return false;

			rig.load( );
			if( !says_unarmed( rig ) )
				return false;

			// the hint off and on while it shows, then the loads' row off and on.
			rig.m_config.set_toggle( rig.row( hint_setting ), false );
			const bool hidden = !rig.m_snaps.hint( ).m_shown;

			rig.m_config.set_toggle( rig.row( hint_setting ), true );
			if( !hidden || !says_unarmed( rig ) )
				return false;

			rig.m_config.set_toggle( rig.row( auto_arm_setting ), false );
			rig.m_config.set_toggle( rig.row( auto_arm_setting ), true );
			if( rig.m_snaps.hint( ).m_shown )
				return false;

			// Viewsnaps off and on.
			rig.m_map = "sp_a2_bts3";
			rig.load( );
			const bool shown = says_unarmed( rig );
			rig.m_snaps.set_enabled( false );
			rig.m_snaps.set_enabled( true );

			return shown && !rig.m_snaps.hint( ).m_shown;
		}

		// Try snap says the same, and leaves the mouse and the map's route as they are.
		bool test_try_without_key( ) {
			engine_rig_t rig;
			rig.m_key_set = false;
			if( !rig.start( "3" ) )
				return false;

			rig.load( );
			const snap_route_t* const own  = rig.m_snaps.route( );
			const snap_route_t* const hard = find_route( rig.m_snaps.routes( ), "sp_a3_crazy_box", "hard" );
			if( !own || !hard || own == hard || rig.m_snaps.try_step( *hard, 0 ) )
				return false;

			const std::string said = std::string{ unarmed_title } + ": " + no_key_text;
			if( !( rig.m_toasts == std::vector< std::string >{ said } && !rig.m_snaps.armed( ) &&
			       rig.m_snaps.route( ) == own && rig.m_commands.empty( ) ) )
				return false;

			// with a key it arms.
			rig.m_key_set = true;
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
			unarmed.m_title = unarmed_title;
			unarmed.m_note  = no_key_text;
			card.show( unarmed );

			return text_is( card.label_text( ), "Move" );
		}

		// the game's binds, by key code.
		using binds_t = std::map< std::int32_t, const char* >;

		const char* bind_of( void* context, std::int32_t code ) {
			const binds_t& binds = *static_cast< const binds_t* >( context );
			const auto     found = binds.find( code );

			return found == binds.end( ) ? nullptr : found->second;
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

		// whether Arm next snap has a key in single player challenge mode.
		bool key_set( binds_t binds, const std::vector< custom_actions::action_t >& actions = { } ) {
			return arm_key_set( bind_of, &binds, actions, { single_player | challenge_mode, "sp_a3_crazy_box" } );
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
			const std::string              bind          = custom_actions::action_bind( anywhere_here.m_id );
			const binds_t                  bound{ { 9, bind.c_str( ) } };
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

		// turning the feature on leaves m_rawinput alone; arming sets it to 1 and Reset mouse puts the player's 0
		// back. like srconfigs, an armed snap never notices the mouse: nothing says it landed and the next snap arms
		// only when the player asks.
		struct flow_rig_t {
			Events                     m_events;
			Config                     m_config;
			settings::HeldValues       m_held;
			viewsnaps::Viewsnaps       m_snaps;
			float                      m_rawinput{ 0.0f };
			std::uint32_t              m_divider_x{ 1 };
			std::uint32_t              m_divider_y{ 1 };
			std::vector< std::string > m_toasts;
			std::vector< std::string > m_commands;
		};

		bool flow_run( void* context, const char* command ) {
			auto& self = *static_cast< flow_rig_t* >( context );
			self.m_commands.emplace_back( command );

			if( std::string( command ).rfind( "m_rawinput ", 0 ) == 0 )
				self.m_rawinput = std::strtof( command + 11, nullptr );

			return true;
		}

		bool flow_cvar( void* context, const char* name, float& value ) {
			const std::string cvar = name;
			value                  = 0.022f;

			if( cvar == "m_rawinput" )
				value = static_cast< flow_rig_t* >( context )->m_rawinput;

			if( cvar == "sensitivity" )
				value = 3.0f;

			if( cvar == "m_filter" )
				value = 0.0f;

			return true;
		}

		void flow_toast( void* context, const char* text, bool ) {
			static_cast< flow_rig_t* >( context )->m_toasts.emplace_back( text );
		}

		void flow_where( void*, settings::here_t& here, bool& challenge, std::string& category ) {
			here      = { single_player, "sp_a2_bts4" };
			challenge = false;
			category  = "fullgame";
		}

		void flow_divider( void* context, std::uint32_t x, std::uint32_t y ) {
			auto& self       = *static_cast< flow_rig_t* >( context );
			self.m_divider_x = x;
			self.m_divider_y = y;
		}

		// the armed snap shows its hint and stays however the player moves; the player arms the next, then resets.
		bool arms_and_steps( flow_rig_t& rig ) {
			// the first step's hint, and a divider armed for it.
			if( !( rig.m_snaps.hint( ).m_title == "Snap" && rig.m_snaps.hint( ).m_step == 1 &&
			       rig.m_snaps.hint( ).m_steps == 2 && rig.m_snaps.hint( ).m_label == "Move" &&
			       !rig.m_snaps.hint( ).m_move.empty( ) && rig.m_snaps.hint( ).m_note.empty( ) &&
			       rig.m_snaps.hint( ).m_shown ) )
				return false;

			if( !( rig.m_divider_x > 1 || rig.m_divider_y > 1 ) )
				return false;

			// frames pass and the player moves: nothing advances, the same snap stays armed.
			for( std::uint64_t frame = 2; frame < 100; ++frame )
				rig.m_events.dispatch( frame_event_t{ frame, 0.016f, nullptr } );

			if( !( rig.m_snaps.armed( ) && rig.m_snaps.hint( ).m_step == 1 ) )
				return false;

			// the player arms the next snap, then resets: the mouse comes back.
			if( !( rig.m_snaps.action( "next" ) && rig.m_snaps.hint( ).m_step == 2 &&
			       rig.m_snaps.hint( ).m_steps == 2 ) )
				return false;

			if( !( rig.m_snaps.action( "reset" ) && !rig.m_snaps.armed( ) && rig.m_divider_x == 1 &&
			       rig.m_divider_y == 1 && rig.m_rawinput == 0.0f ) )
				return false;

			return true;
		}

		// a restarted map and a reset run disarm and put the mouse values back at once.
		bool disarms_on_reset( flow_rig_t& rig ) {
			// a restarted map and a reset run disarm and put the mouse values back at once.
			for( int reset = 0; reset < 2; ++reset ) {
				if( !( rig.m_snaps.action( "next" ) && rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 ) )
					return false;

				rig.m_commands.clear( );

				if( reset == 0 )
					rig.m_events.dispatch( restart_event_t{ "sp_a2_bts4", 2 } );
				else
					rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );

				const bool sensitivity = std::find( rig.m_commands.begin( ), rig.m_commands.end( ),
				                                    std::string{ "sensitivity 3" } ) != rig.m_commands.end( );
				if( !( !rig.m_snaps.armed( ) && sensitivity && rig.m_divider_x == 1 && rig.m_divider_y == 1 ) )
					return false;
			}

			return true;
		}

		// turning the feature on leaves m_rawinput alone; arming sets it to 1 and Reset mouse puts the player's 0 back.
		// like srconfigs, an armed snap never notices the mouse: the next one arms only when the player asks.
		bool test_arm_flow( ) {
			flow_rig_t           rig;
			const std::string    routes = base_folder( );
			viewsnaps::sources_t sources{ };

			// everything goes to the flow rig.
			sources.m_events      = &rig.m_events;
			sources.m_config      = &rig.m_config;
			sources.m_context     = &rig;
			sources.m_base_folder = routes.c_str( );
			sources.m_run         = flow_run;
			sources.m_held        = &rig.m_held;
			sources.m_cvar        = flow_cvar;
			sources.m_toast       = flow_toast;
			sources.m_where       = flow_where;
			sources.m_set_divider = flow_divider;

			// in a map with the feature on.
			using values_t = rig_values_t< flow_run, flow_cvar >;
			if( !( rig.m_held.install( rig.m_config, { &rig, values_t::read, values_t::send } ) &&
			       rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a2_bts4", 1 } );
			rig.m_snaps.set_enabled( true );

			// the hint, like viewsnaps, is on by default.
			const setting_id_t hint = rig.m_config.find( hint_setting );
			if( !( hint != invalid_setting && rig.m_config.toggle( hint ) &&
			       feature_info( viewsnaps::Viewsnaps::which( ) ).m_default == 1 ) )
				return false;

			// the mouse is untouched until Arm next snap.
			if( !( rig.m_rawinput == 0.0f && rig.m_toasts.empty( ) ) )
				return false;

			if( !( rig.m_snaps.route( ) && rig.m_snaps.route( )->m_steps.size( ) == 2 && rig.m_snaps.action( "next" ) &&
			       rig.m_snaps.armed( ) && rig.m_rawinput == 1.0f ) )
				return false;

			if( !( arms_and_steps( rig ) && disarms_on_reset( rig ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a challenge mode load arms Crazy Box's first snap at its map load, before any frame reads the mouse; the
		// restart and timer reset told at the level start, and the start itself, leave it armed and set the divider no
		// second time. a level end's reset puts the mouse back, and a fullgame load arms nothing.
		struct cm_rig_t : flow_rig_t {
			bool         m_challenge{ true };
			std::int32_t m_divider_sets{ };
			float        m_sensitivity{ 3.0f };
			float        m_yaw{ 0.022f };

			// the console runs the queued commands, as the game does later in its frame.
			void run_console( ) {
				for( const std::string& command : m_commands ) {
					const std::size_t space = command.find( ' ' );
					const std::string name  = command.substr( 0, space );
					const float       value =
                        space == std::string::npos ? 0.0f : std::strtof( command.c_str( ) + space + 1, nullptr );

					if( name == "sensitivity" )
						m_sensitivity = value;
					else if( name == "m_yaw" )
						m_yaw = value;
				}

				m_commands.clear( );
			}
		};

		bool cm_run( void* context, const char* command ) {
			static_cast< cm_rig_t* >( context )->m_commands.emplace_back( command );

			return true;
		}

		bool cm_cvar( void* context, const char* name, float& value ) {
			const auto&       self = *static_cast< const cm_rig_t* >( context );
			const std::string cvar = name;
			value                  = 0.022f;

			if( cvar == "sensitivity" )
				value = self.m_sensitivity;

			if( cvar == "m_yaw" )
				value = self.m_yaw;

			if( cvar == "m_rawinput" )
				value = 1.0f;

			return cvar != "m_filter" && cvar != "m_customaccel";
		}

		void cm_where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
			challenge = static_cast< cm_rig_t* >( context )->m_challenge;
			here      = { challenge ? single_player | challenge_mode : single_player | fullgame, "sp_a3_crazy_box" };
			category  = challenge ? "sp_cm" : "fullgame";
		}

		void cm_divider( void* context, std::uint32_t x, std::uint32_t y ) {
			auto& self       = *static_cast< cm_rig_t* >( context );
			self.m_divider_x = x;
			self.m_divider_y = y;
			++self.m_divider_sets;
		}

		// the map load arms, setting the divider before the level's first frame; a CM restart's level start changes
		// nothing.
		bool load_arms_before_first_frame( cm_rig_t& rig ) {
			// the map load arms: the divider is set before the level's first frame.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 && rig.m_divider_sets == 1 &&
			       std::find( rig.m_commands.begin( ), rig.m_commands.end( ), std::string{ "m_customaccel 0" } ) !=
			           rig.m_commands.end( ) ) )
				return false;

			// a CM restart's level start: the restart and its timer reset come first; nothing changes.
			rig.m_events.dispatch( restart_event_t{ "sp_a3_crazy_box", 2 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 2 } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 && rig.m_divider_sets == 1 ) )
				return false;

			rig.run_console( );
			if( !( rig.m_sensitivity != 3.0f ) )
				return false;

			return true;
		}

		// the level end's timer reset disarms; its commands still wait in the console when the next map load arms,
		// which keeps the player's values.
		bool level_end_disarms( cm_rig_t& rig ) {
			// the level end's timer reset disarms; its commands still wait in the
			// console when the next map load arms, which keeps the player's values.
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 200 } );
			if( !( !rig.m_snaps.armed( ) && rig.m_divider_x == 1 && rig.m_divider_y == 1 ) )
				return false;

			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 && rig.m_divider_sets == 3 ) )
				return false;

			rig.run_console( );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 3 } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_sets == 3 ) )
				return false;

			// Reset mouse gives the player's own back.
			if( !( rig.m_snaps.action( "reset" ) && !rig.m_snaps.armed( ) ) )
				return false;

			rig.run_console( );
			if( !( rig.m_sensitivity == 3.0f && rig.m_yaw == 0.022f ) )
				return false;

			return true;
		}

		// outside challenge mode neither event arms.
		bool fullgame_load_arms_nothing( cm_rig_t& rig ) {
			// outside challenge mode neither event arms.
			rig.m_challenge = false;
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 4 } );
			if( !( !rig.m_snaps.armed( ) && rig.m_divider_x == 1 && rig.m_divider_y == 1 ) )
				return false;

			return true;
		}

		// a challenge mode load arms Crazy Box's first snap at its map load, before any frame of the map reads the
		// mouse. a level end's timer reset puts the mouse back, and a fullgame load arms nothing.
		bool test_cm_load_arms_first( ) {
			cm_rig_t             rig;
			const std::string    routes = base_folder( );
			viewsnaps::sources_t sources{ };
			rig.m_rawinput = 1.0f;

			// everything goes to the CM rig.
			sources.m_events      = &rig.m_events;
			sources.m_config      = &rig.m_config;
			sources.m_context     = &rig;
			sources.m_base_folder = routes.c_str( );
			sources.m_run         = cm_run;
			sources.m_held        = &rig.m_held;
			sources.m_cvar        = cm_cvar;
			sources.m_where       = cm_where;
			sources.m_set_divider = cm_divider;

			// the feature on, no map yet.
			using values_t = rig_values_t< cm_run, cm_cvar >;
			if( !( rig.m_held.install( rig.m_config, { &rig, values_t::read, values_t::send } ) &&
			       rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			rig.m_snaps.set_enabled( true );

			if( !( load_arms_before_first_frame( rig ) && level_end_disarms( rig ) &&
			       fullgame_load_arms_nothing( rig ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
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
					engine_rig_t rig;
					rig.m_map       = "sp_a2_bts3";
					rig.m_practice  = in_practice;
					rig.m_challenge = in_challenge;
					if( !rig.start( "3" ) )
						return false;

					rig.load( );
					if( rig.m_snaps.armed( ) != in_challenge )
						return false;

					rig.m_snaps.remove( );
				}
			}

			return true;
		}

		// a player with two routes of their own for a map: Careful for Practice only, then Fast.
		struct two_routes_rig_t : engine_rig_t {
			TempFolder m_folder{ "viewsnaps_two_routes" };

			// a route of two snaps, to this yaw and back.
			static snap_route_t turning( const char* name, settings::condition_t where, float yaw ) {
				snap_route_t route;
				route.m_name           = name;
				route.m_places.m_where = where;
				route.m_places.m_maps  = { "sp_a3_crazy_box" };
				route.m_steps          = { step_of( 0.0f, 0.0f, 0.0f, yaw ), step_of( 0.0f, yaw, 0.0f, 0.0f ) };

				return route;
			}

			// in the map's challenge mode, with the first snap armed.
			bool start_in( bool in_practice ) {
				const std::vector< snap_route_t > routes{
				    turning( "Careful", settings::only_in::practice, 90.0f ), turning( "Fast", anywhere, -45.0f ) };
				m_user     = m_folder.file( "viewsnaps/user" );
				m_practice = in_practice;
				if( !write_route_folder( m_user, routes ) || !start( "0.76" ) )
					return false;

				load( );
				return armed( *this, "0.76" );
			}

			void switch_to( bool in_practice ) {
				const run_mode_t before = m_practice ? run_mode_t::practice : run_mode_t::run;
				const run_mode_t now    = in_practice ? run_mode_t::practice : run_mode_t::run;

				m_practice = in_practice;
				m_events.dispatch( mode_changed_event_t{ now, before } );
			}

			bool route_is( const char* name ) const {
				return m_snaps.route( ) && m_snaps.route( )->m_name == name;
			}

			// the mouse is set for this snap, with the dividers that the rows ask for.
			bool set_for( const snap_step_t& step ) {
				run_console( );

				const auto    divider = static_cast< std::uint32_t >( m_config.integer( row( divider_setting ) ) );
				snap_values_t values;
				if( !m_snaps.armed( ) || !snap_values( step, 0.76f, divider, values ) )
					return false;

				const bool            automatic = m_config.toggle( row( auto_divider_setting ) );
				const axis_dividers_t dividers  = snap_dividers( step, values, 0.76f, 0.022f, automatic );

				return m_cvars[ "sensitivity" ] == value_text( values.m_sensitivity ) &&
				       m_cvars[ "m_yaw" ] == value_text( values.m_yaw ) && m_divider_x == dividers.m_x &&
				       m_divider_y == dividers.m_y;
			}
		};

		// a route for Practice only is the map's as soon as Practice is on, also in the level, and no longer than that.
		bool test_practice_switched( ) {
			two_routes_rig_t rig;
			if( !rig.start_in( false ) || !rig.route_is( "Fast" ) )
				return false;

			rig.switch_to( true );
			if( !rig.route_is( "Careful" ) )
				return false;

			rig.switch_to( false );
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
			rig.switch_to( false );
			const hint_view_t& hint = rig.m_snaps.hint( );
			if( !( rig.set_for( second ) && hint.m_shown && hint.m_title == "Armed" && hint.m_label == "Reset" &&
			       hint.m_steps == 0 ) )
				return false;

			// another divider is for the same snap.
			if( !( rig.m_config.set_toggle( rig.row( auto_divider_setting ), false ) &&
			       rig.m_config.set_integer( rig.row( divider_setting ), 750 ) && rig.set_for( second ) &&
			       rig.m_divider_x == 750 ) )
				return false;

			// it has none before it here, and the next one is the first.
			if( !( rig.m_snaps.action( "prev" ) && rig.set_for( second ) ) )
				return false;

			if( !( rig.m_snaps.action( "next" ) && rig.set_for( first ) && hint.m_step == 1 ) )
				return false;

			// Reset mouse still gives the player their own.
			rig.switch_to( true );
			rig.m_snaps.action( "reset" );
			rig.run_console( );
			return !rig.m_snaps.armed( ) && rig.own( "0.76" );
		}

		// a snap that a load armed is for that level: the next load puts the mouse back when it arms none, as in the full
		// game or while a demo plays. one the player armed stays until they reset it.
		bool test_next_load_puts_back( ) {
			engine_rig_t rig;
			if( !rig.start( "0.76" ) )
				return false;

			rig.load( );
			if( !armed( rig, "0.76" ) )
				return false;

			rig.m_challenge = false;
			rig.load( );
			rig.run_console( );
			if( rig.m_snaps.armed( ) || !rig.own( "0.76" ) )
				return false;

			if( !( rig.m_snaps.action( "next" ) && armed( rig, "0.76" ) ) )
				return false;

			rig.load( );
			return armed( rig, "0.76" );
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

				return m_client->startup( { m_folder.path( ), false, false } );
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

			// as if the game's mouse read were there, which viewsnaps need to be on.
			Client& client = *rig.m_client;
			client.events( ).dispatch( frame_event_t{ 1, 1.0f / 60.0f, &client.game_state( ) } );
			client.available( )[ static_cast< std::size_t >( viewsnaps::Viewsnaps::which( ) ) ] = true;
			client.apply_enabled_state( );

			// no key is bound here: a load that would arm says so.
			const Viewsnaps& snaps = client.get< Viewsnaps >( );
			rig.load( "sp_a3_crazy_box", false, true );
			const bool would_arm = snaps.hint( ).m_shown && snaps.hint( ).m_title == unarmed_title;

			rig.m_demo = true;
			rig.load( "sp_a2_bts3", false, true );
			const bool quiet = snaps.route( ) && !snaps.armed( ) && !snaps.hint( ).m_shown;

			client.shutdown( );
			return would_arm && quiet;
		}

		// -- what a demo says of a load --

		// a client with Viewsnaps on and the hints off, as if the game's mouse read were there.
		bool start_without_hints( client_rig_t& rig ) {
			if( !rig.start( ) )
				return false;

			Client& client = *rig.m_client;
			client.events( ).dispatch( frame_event_t{ 1, 1.0f / 60.0f, &client.game_state( ) } );
			client.available( )[ static_cast< std::size_t >( viewsnaps::Viewsnaps::which( ) ) ] = true;
			client.apply_enabled_state( );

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
		    { "viewsnaps the card for a missing key", test_no_key_card },
		    { "viewsnaps the rows of that card", test_no_key_rows },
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
