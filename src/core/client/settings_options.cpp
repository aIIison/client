#include "settings_part.h"

#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "console/console.h"
#include "console_takeover.h"
#include "coop/chat.h"
#include "coop/remote_view.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud.h"
#include "load_hooks.h"
#include "loading/resume.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "practice/practice.h"
#include "recorded_partner/test_drive.h"
#include "run/rules.h"
#include "run/timer.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "store.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "ui_backend.h"
#include "viewsnaps/viewsnaps.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr {

	namespace {
		// the Action commands a key ran, as the demo records them.
		struct actions_t {
			Client*     m_client;
			char        m_text[ 256 ];
			std::size_t m_length;
		};

		void record_action( void* context, std::string_view command ) {
			auto&       actions = *static_cast< actions_t* >( context );
			std::string game_action;
			// "+p2sr_action <id>", or the game's "-p2sr_action <id>" for it.
			char part[ 64 ]{ };
			std::snprintf( part, sizeof( part ), "+%.*s",
			               static_cast< int >( command.size( ) > 0 ? command.size( ) - 1 : 0 ),
			               command.data( ) + ( command.empty( ) ? 0 : 1 ) );
			std::uint32_t id{ };
			if( !command.empty( ) && custom_actions::parse_action_bind( part, id ) ) {
				// a toggle's release does nothing.
				const custom_actions::action_t* action = actions.m_client->settings( ).m_custom_actions.find( id );
				if( action && ( command.front( ) == '+' || action->m_mode != custom_actions::mode_t::toggle ) ) {
					for( const custom_actions::step_t& step : action->m_steps ) {
						if( step.m_kind == custom_actions::step_kind_t::game_action && !step.m_row.empty( ) )
							game_action = command.front( ) == '+' ? step.m_row : "-" + step.m_row.substr( 1 );
					}
				}
				command = game_action;
			}
			if( command.empty( ) || !run_mode::action_command( command ) )
				return;
			const std::string_view name = command.substr( 0, command.find( ' ' ) );
			const int              written =
			    std::snprintf( actions.m_text + actions.m_length, sizeof( actions.m_text ) - actions.m_length, "%s%.*s",
			                   actions.m_length ? "; " : "", static_cast< int >( name.size( ) ), name.data( ) );
			if( written > 0 && static_cast< std::size_t >( written ) < sizeof( actions.m_text ) - actions.m_length )
				actions.m_length += static_cast< std::size_t >( written );
		}
	}

	// the options the client keeps for the game, before the feature rows:
	// their place in the list on Movement.
	void SettingsPart::install_options( ) {
		// cl_fov, cl_viewmodelfov and fps_max aren't archived by the game; the
		// client keeps them.
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			const game_options::remembered_cvar_t& option = *game_options::kept_options[ index ].m_option;
			m_client->require(
			    m_remembered[ index ].install( m_client->config( ), option ),
			    ( std::string{ option.m_cvar } + " won't be kept across restarts: its setting couldn't be added" )
			        .c_str( ) );
		}

		m_client->require( m_client->config( ).add_listener( &follow_placed_option, m_client ),
		                   "the FPS cap and the other kept options won't change by place: no room for their listener" );

		// slow walk, fullbright and their values: rows of the game's
		// Controls and Video pages, before the feature rows so Movement
		// lists them first. nothing is sent to the game before its first frame.
		game_options::cvar_sources_t cvar_sources{ };
		cvar_sources.m_context = m_client;
		cvar_sources.m_read    = member_callback< &Client::game, &GamePart::variable_value >;
		cvar_sources.m_command = member_callback< &Client::run_command >;

		m_client->require( m_cvar_rows.install( m_client->config( ), cvar_sources ),
		                   "slow walk and fullbright: the config refused a row's setting" );
	}

	void SettingsPart::follow_placed_option( void* client, setting_id_t setting ) {
		SettingsPart& self = static_cast< Client* >( client )->settings( );
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = self.m_remembered[ index ];
			if( option.setting( ) != setting || setting == invalid_setting )
				continue;

			// the player's own change: the page's row set the option already.
			const bool placed = self.m_client->config( ).overridden( setting );
			if( !placed && !self.m_placed_options[ index ] )
				return;

			// nothing kept yet (a first start): the option's value now is the
			// player's, to come back to.
			const game_options::remembered_cvar_t& range = *game_options::kept_options[ index ].m_option;
			float                                  live{ };
			if( placed && !self.m_placed_options[ index ] && self.m_client->config( ).saved( setting ) == 0.0 &&
			    self.m_client->game( ).variable_value( range.m_cvar, live ) && live >= range.m_minimum &&
			    live <= range.m_maximum )
				self.m_client->config( ).set_decimal( setting, live );

			// the place's value while it holds, the player's once it doesn't,
			// once a load is over.
			self.m_placed_options[ index ] = placed;
			self.m_placed_pending[ index ] = true;
			self.m_placed_frames           = 0;
			self.m_placed_waited           = 0;
			self.m_client->events( ).add_listener< frame_event_t >( &placed_options_frame, &self );
			return;
		}
	}

	void SettingsPart::placed_options_frame( void* client, const frame_event_t& event ) {
		// after the load, and after load_uncap gave the cap back: until then
		// fps_max reads 0, and its command would run after one queued here.
		// A player's own 0 waits only so long.
		SettingsPart& self   = static_cast< Client* >( client )->settings( );
		float         cap    = 0.0f;
		const bool    lifted = self.m_client->game( ).variable_value( "fps_max", cap ) && cap == 0.0f &&
		                    ++self.m_placed_waited < placed_wait_frames;
		if( event.m_state->m_loading || lifted ) {
			self.m_placed_frames = 0;
			return;
		}
		if( ++self.m_placed_frames < placed_settle_frames )
			return;

		self.m_placed_waited = 0;

		self.m_client->events( ).remove_listener< frame_event_t >( &placed_options_frame, &self );
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			char line[ 48 ]{ };
			if( std::exchange( self.m_placed_pending[ index ], false ) &&
			    self.m_remembered[ index ].restore_command( line, sizeof( line ) ) )
				self.m_client->run_command( line );
		}
	}

	// an option held through loads (hold_fov, hold_viewmodel_fov) is kept
	// only while its hold is active: without it, the next load resets the
	// cvar anyway.
	bool SettingsPart::keeps( const game_options::kept_option_t& option ) const {
		return option.m_hold == feature_t::count || m_client->feature_active( option.m_hold );
	}

	// the client keeps the options the game doesn't archive through restarts:
	// the live values go into its own config. a value out of
	// the option's range (fps_max 0 while load_uncap lifts it) isn't kept.
	void SettingsPart::remember_options( ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];
			float                         value{ };
			if( !option.owned( ) && keeps( game_options::kept_options[ index ] ) && option.cvar( ) &&
			    m_client->game( ).variable_value( option.cvar( ), value ) )
				option.remember( value );
		}
	}

	void SettingsPart::option_changed( const char* variable, float value ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];
			if( keeps( game_options::kept_options[ index ] ) && option.cvar( ) && variable &&
			    std::strcmp( option.cvar( ), variable ) == 0 )
				option.remember( value );
		}
	}

	// the game started at its defaults (90, 50, 300): the last session's
	// values come back. owned_only: a level start, which sets again only the
	// options the client owns, so a load or a config can't change them.
	void SettingsPart::restore_options( bool owned_only ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			char line[ 48 ]{ };
			if( ( !owned_only || m_remembered[ index ].owned( ) ) && keeps( game_options::kept_options[ index ] ) &&
			    m_remembered[ index ].restore_command( line, sizeof( line ) ) )
				m_client->game( ).m_engine.run_command( line );
		}
	}

	void SettingsPart::held_keys_frame( void* context, const frame_event_t& event ) {
		SettingsPart&                client = static_cast< Client* >( context )->settings( );
		game_options::held_sources_t sources{ };
		sources.m_binding = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		sources.m_command = member_callback< &Client::run_command >;
		sources.m_context = &client;

		// keys run their binds only while the game, not a menu or the
		// console, takes them: it isn't paused then.
		const game_state_t& state  = *event.m_state;
		const bool          stamps = client.m_client->mode( ) == run_mode_t::run &&
		                    client.m_client->demos( ).m_demo_stamps.stamping( ) && state.m_map[ 0 ] != '\0' &&
		                    !state.m_loading && !state.m_paused && !state.m_demo_playback;
		client.m_client->game( ).m_engine.key_releases( ).take(
		    [ &client, &sources, stamps ]( std::int32_t code, bool pressed ) {
			    if( stamps )
				    client.stamp_key( code, pressed );
			    if( !pressed )
				    game_options::release_key( sources, code );
		    } );
	}

	// the Action commands a key's press or release ran through its bind, the
	// client's releases of a bind's other '+' commands among them, and a
	// custom action's one game action for its bind, through the
	// aliases they run: with any, the demo records the key and them.
	void SettingsPart::stamp_key( std::int32_t code, bool pressed ) {
		const char* key = settings::engine_key_name( code );
		if( !key )
			return;

		actions_t actions{ m_client, { }, 0 };
		// a command that runs an alias counts as the commands the alias runs.
		struct bound_t {
			EngineBridge*    m_engine;
			alias_visit_fn_t m_record;
			actions_t*       m_actions;
		};
		bound_t bound{ &m_client->game( ).m_engine, &record_action, &actions };
		game_options::key_commands(
		    m_client->game( ).m_engine.key_binding( code ), pressed,
		    []( void* context, std::string_view command ) {
			    const auto& bound = *static_cast< const bound_t* >( context );
			    expand_aliases(
			        command,
			        []( void* engine, std::string_view name ) {
				        return static_cast< const EngineBridge* >( engine )->alias_value( name );
			        },
			        bound.m_engine, bound.m_record, bound.m_actions );
		    },
		    &bound );
		if( actions.m_length > 0 )
			m_client->demos( ).m_demo_stamps.input( pressed, key, actions.m_text );
	}

	void SettingsPart::follow_held_keys( ) {
		m_client->require( m_client->events( ).add_listener< frame_event_t >( &held_keys_frame, m_client ),
		                   "a key with several actions keeps some of them held: no room for its frame listener" );
	}
}
