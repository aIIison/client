#include "config.h"
#include "events.h"
#include "tests.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps_test_support.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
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
			bool                                 m_challenge{ true };
			std::uint32_t                        m_divider_x{ 1 };
			std::uint32_t                        m_divider_y{ 1 };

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
				challenge = static_cast< engine_rig_t* >( context )->m_challenge;
				here      = { challenge ? single_player | challenge_mode : single_player | fullgame, "sp_a3_crazy_box" };
				category  = challenge ? "sp_cm" : "fullgame";
			}

			static void set_divider( void* context, std::uint32_t x, std::uint32_t y ) {
				auto& self       = *static_cast< engine_rig_t* >( context );
				self.m_divider_x = x;
				self.m_divider_y = y;
			}

			bool install( ) {
				static const std::string routes = base_folder( );
				viewsnaps::sources_t     sources{ };
				sources.m_events      = &m_events;
				sources.m_config      = &m_config;
				sources.m_context     = this;
				sources.m_base_folder = routes.c_str( );
				sources.m_run         = run_command;
				sources.m_cvar        = read_cvar;
				sources.m_held        = &m_held;
				sources.m_where       = where;
				sources.m_set_divider = set_divider;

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

		// Arm at a challenge mode load off: the load arms nothing, and a key press still does.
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
				rig.m_cvars[ "sensitivity" ]   = sensitivity;
				rig.m_cvars[ "m_customaccel" ] = "1";
				rig.m_cvars[ "m_rawinput" ]    = "0";

				if( !rig.install( ) )
					return false;

				rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
				rig.m_snaps.set_enabled( true );

				if( !restores_on_reset( rig, sensitivity ) || !restores_on_cm_restart( rig, sensitivity ) ||
				    !restores_at_the_next_start( rig, sensitivity ) )
					return false;

				rig.m_snaps.remove( );
			}

			return auto_arm_off_arms_nothing( );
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
			       feature_info( feature_t::viewsnaps ).m_default == 1 ) )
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

		constexpr test_t tests[]{
		    { "viewsnaps restore the exact sensitivity", test_restore_verbatim },
		    { "viewsnaps a CM load arms before the first input", test_cm_load_arms_first },
		    { "viewsnaps raw input and arming by hand", test_arm_flow },
		};
	}

	test_table_t viewsnaps_arm_tests( ) noexcept {
		return make_table( tests );
	}
}
