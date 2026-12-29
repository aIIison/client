#include "settings_part.h"

#include "chat_takeover.h"
#include "config.h"
#include "coop_part.h"
#include "custom_actions/place_keys.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "menus_part.h"
#include "run/rules.h"
#include "settings/settings_keys.h"
#include "triggers/triggers.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

// the options the game forgets, which the client keeps for it, and the keys that run several commands.
namespace p2sr {

	namespace {
		// -- the Action commands a key ran, as a demo records them --

		// a custom action's key: "+p2sr_action <id>", or the game's "-p2sr_action <id>" for it.
		bool custom_action_bind( std::string_view command, std::uint32_t& id ) {
			if( command.empty( ) )
				return false;

			// the parser knows the '+' form only.
			const std::string_view words = command.substr( 1 );

			char bind[ 64 ]{ };
			std::snprintf( bind, sizeof( bind ), "+%.*s", static_cast< int >( words.size( ) ), words.data( ) );

			return custom_actions::parse_action_bind( bind, id );
		}

		// the game action a custom action's press or release runs; "" for none.
		std::string game_action_of( const custom_actions::action_t* action, bool pressed ) {
			if( !action )
				return { };

			// a toggle's release does nothing.
			if( !pressed && action->m_mode == custom_actions::mode_t::toggle )
				return { };

			// the last step that is one.
			std::string command;

			for( const custom_actions::step_t& step : action->m_steps ) {
				if( step.m_kind != custom_actions::step_kind_t::game_action || step.m_row.empty( ) )
					continue;

				// only a held one has a release.
				if( !pressed && step.m_row[ 0 ] != '+' )
					continue;

				command = pressed ? step.m_row : "-" + step.m_row.substr( 1 );
			}

			return command;
		}

		// the names of the Action commands one press or release ran, with "; " between.
		struct key_record_t {
			Client*     m_client{ };
			char        m_text[ 256 ]{ };
			std::size_t m_length{ };

			// a command that runs an alias counts as the commands the alias runs.
			void add_bound( std::string_view command ) {
				EngineBridge& engine = m_client->game( ).m_engine;

				expand_aliases( command, member_callback< &EngineBridge::alias_value >, &engine,
				                member_callback< &key_record_t::add_command >, this );
			}

			// a custom action counts as the game action it runs.
			void add_command( std::string_view command ) {
				std::uint32_t id{ };

				if( !custom_action_bind( command, id ) ) {
					add_name( command );
					return;
				}

				const custom_actions::action_t* action = m_client->settings( ).m_custom_actions.find( id );
				add_name( game_action_of( action, command.front( ) == '+' ) );
			}

			void add_name( std::string_view command ) {
				if( command.empty( ) || !run_mode::action_command( command ) )
					return;

				const std::string_view name = command.substr( 0, command.find( ' ' ) );
				const std::size_t      room = sizeof( m_text ) - m_length;

				const int written = std::snprintf( m_text + m_length, room, "%s%.*s", m_length ? "; " : "",
				                                   static_cast< int >( name.size( ) ), name.data( ) );

				// one that doesn't fit is overwritten by the next.
				if( written > 0 && static_cast< std::size_t >( written ) < room )
					m_length += static_cast< std::size_t >( written );
			}
		};

		// the kept option a setting belongs to; kept_option_count for none.
		std::size_t kept_option_of( const SettingsPart& settings, setting_id_t setting ) {
			if( setting == invalid_setting )
				return game_options::kept_option_count;

			std::size_t index{ };

			while( index < game_options::kept_option_count && settings.m_remembered[ index ].setting( ) != setting )
				++index;

			return index;
		}
	}

	// -- the options the client keeps --

	// their settings are added before the feature rows, which puts them first in the list.
	void SettingsPart::install_options( ) {
		// cl_fov, fps_max and the others the game doesn't archive.
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			const game_options::remembered_cvar_t& option = *game_options::kept_options[ index ].m_option;

			const bool installed = m_remembered[ index ].install( m_client->config( ), option );

			const std::string why = std::string{ option.m_cvar } +
			                        " won't be kept across restarts: its setting couldn't be added";

			m_client->require( installed, why.c_str( ) );
		}

		// they can have values by place too.
		const bool follows = m_client->config( ).add_listener( &follow_placed_option, m_client );

		m_client->require( follows,
		                   "the FPS cap and the other kept options won't change by place: no room for their listener" );

		// slow walk and fullbright. nothing is sent to the game before its first frame.
		game_options::cvar_sources_t sources{ };

		sources.m_context = m_client;
		sources.m_read    = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_command = member_callback< &Client::run_command >;

		const bool installed = m_cvar_rows.install( m_client->config( ), sources );

		m_client->require( installed, "slow walk and fullbright: the config refused a row's setting" );
	}

	// an option held through loads (hold_fov, hold_viewmodel_fov) is kept only while its hold is
	// active: without it, the next load resets the cvar anyway.
	bool SettingsPart::keeps( const game_options::kept_option_t& option ) const {
		return !option.m_hold || m_client->feature_active( row_named( option.m_hold ) );
	}

	bool SettingsPart::held( const game_options::RememberedCvar& option ) const {
		return option.cvar( ) && m_held_values.holds( settings::held_kind_t::option, option.cvar( ) );
	}

	void SettingsPart::remember_options( ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];

			// only its row changes an option the client owns.
			if( option.owned( ) || !keeps( game_options::kept_options[ index ] ) || !option.cvar( ) )
				continue;

			// a custom action's value isn't the player's.
			if( held( option ) )
				continue;

			// a value out of its range, such as fps_max 0 while load_uncap lifts it, isn't kept.
			float value{ };

			if( m_client->game( ).variable_value( option.cvar( ), value ) )
				option.remember( value );
		}
	}

	void SettingsPart::option_changed( const char* variable, float value ) {
		// a custom action sets it for a while.
		if( m_held_values.setting( ) )
			return;

		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];

			if( !keeps( game_options::kept_options[ index ] ) || !option.cvar( ) || !variable )
				continue;

			if( std::strcmp( option.cvar( ), variable ) == 0 )
				option.remember( value );
		}
	}

	// the game started at its defaults, so the last session's values come back.
	void SettingsPart::restore_options( bool owned_only ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];

			if( owned_only && !option.owned( ) )
				continue;

			if( !keeps( game_options::kept_options[ index ] ) || held( option ) )
				continue;

			// is there a value to set?
			char command[ 48 ]{ };

			if( option.restore_command( command, sizeof( command ) ) )
				m_client->game( ).m_engine.run_command( command );
		}
	}

	// -- their values by place --

	void SettingsPart::follow_placed_option( void* client, setting_id_t setting ) {
		static_cast< Client* >( client )->settings( ).place_option( setting );
	}

	void SettingsPart::place_option( setting_id_t setting ) {
		// is it a kept option's?
		const std::size_t index = kept_option_of( *this, setting );

		if( index == game_options::kept_option_count )
			return;

		// the player's own change needs nothing: the page's row set the option already.
		const bool was_placed = m_placed_options[ index ];
		const bool placed     = m_client->config( ).overridden( setting );

		if( !placed && !was_placed )
			return;

		// a place's value takes over from the player's, which has to come back later.
		if( placed && !was_placed )
			keep_players_value( index );

		// send the option once a load is over: the place's value, or the player's again.
		m_placed_options[ index ] = placed;
		m_placed_pending[ index ] = true;
		m_placed_frames           = 0;
		m_placed_waited           = 0;

		m_client->events( ).add_listener< frame_event_t >( settings_callback< &SettingsPart::send_placed_options >,
		                                                   m_client );
	}

	// nothing is kept yet at a first start: the option's value now is the player's.
	void SettingsPart::keep_players_value( std::size_t index ) {
		const game_options::remembered_cvar_t& option  = *game_options::kept_options[ index ].m_option;
		const setting_id_t                     setting = m_remembered[ index ].setting( );

		if( m_client->config( ).saved( setting ) != 0.0 )
			return;

		// does the game know it, and is it in the option's range?
		float live{ };

		if( !m_client->game( ).variable_value( option.m_cvar, live ) )
			return;

		if( live >= option.m_minimum && live <= option.m_maximum )
			m_client->config( ).set_decimal( setting, live );
	}

	void SettingsPart::send_placed_options( const frame_event_t& event ) {
		// load_uncap holds fps_max at 0 for a load, and its command would run after one queued here.
		// a player's own 0 waits only so long.
		float      cap    = 0.0f;
		const bool capped = !m_client->game( ).variable_value( "fps_max", cap ) || cap != 0.0f;
		const bool lifted = !capped && ++m_placed_waited < placed_wait_frames;

		if( event.m_state->m_loading || lifted ) {
			m_placed_frames = 0;
			return;
		}

		// a few frames more, until the load has settled.
		if( ++m_placed_frames < placed_settle_frames )
			return;

		// a demo says where their commands come from.
		const CommandWatch::SourceScope from{ m_client->game( ).m_engine.command_watch( ), { command_origin_t::place } };

		m_placed_waited = 0;
		m_client->events( ).remove_listener< frame_event_t >( settings_callback< &SettingsPart::send_placed_options >,
		                                                      m_client );

		// send the ones that changed.
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			const bool pending = std::exchange( m_placed_pending[ index ], false );
			char       command[ 48 ]{ };

			if( pending && m_remembered[ index ].restore_command( command, sizeof( command ) ) )
				m_client->run_command( command );
		}
	}

	// -- the keys --

	void SettingsPart::follow_held_keys( ) {
		const bool listens = m_client->events( ).add_listener< frame_event_t >( &held_keys_frame, m_client );

		m_client->require( listens,
		                   "a key with several actions keeps some of them held: no room for its frame listener" );
	}

	void SettingsPart::held_keys_frame( void* client, const frame_event_t& ) {
		static_cast< Client* >( client )->settings( ).release_keys( );
	}

	void SettingsPart::release_keys( ) {
		// does a demo record this run?
		const bool recording = m_client->mode( ) == run_mode_t::run && m_client->get< demos::DemoStamps >( ).recording( );
		const bool stamps    = recording && playing( );

		KeyReleases& keys = m_client->game( ).m_engine.key_releases( );
		keys.take( [ this, stamps ]( std::int32_t code, bool pressed ) { key_moved( code, pressed, stamps ); } );
		m_key_runs.clear( );

		if( const std::uint32_t lost = keys.take_lost( ) )
			m_client->get< demos::DemoStamps >( ).keys_lost( lost );
	}

	// keys run their binds only while the game takes them, not a menu, the console or a chat box.
	bool SettingsPart::playing( ) const {
		custom_actions::key_way_t way;
		way.m_start_held = m_client->game( ).m_engine.start_hold( ).held( );
		way.m_screen_up  = m_client->menus( ).screen_up( );
		way.m_chat_open  = m_client->get< ChatTakeover >( ).game_box_open( );

		return custom_actions::game_takes_keys( m_client->game_state( ), way );
	}

	command_asker_t SettingsPart::key_source( std::string_view command ) {
		constexpr auto alias = member_callback< &EngineBridge::alias_value >;

		EngineBridge&   engine = m_client->game( ).m_engine;
		command_asker_t source{ };

		for( const auto& [ code, pressed ] : engine.key_releases( ) ) {
			if( game_options::key_runs( engine.key_binding( code ), pressed, code, command, alias, &engine ) )
				source = { command_origin_t::key, code };
		}

		return source;
	}

	// the custom actions see a key before the game does. true keeps it from the game.
	bool SettingsPart::filter_key( std::int32_t code, bool pressed ) {
		key_run_t run;
		run.m_code    = code;
		run.m_pressed = pressed;
		run.m_taken   = m_custom_actions.key_event( code, pressed, run.m_actions );

		if( run.m_taken || !run.m_actions.empty( ) )
			m_key_runs.push_back( run );

		return run.m_taken;
	}

	// what the custom actions did with the event, which has no code any more when they took it.
	SettingsPart::key_run_t SettingsPart::take_key_run( std::int32_t code, bool pressed ) {
		for( auto run = m_key_runs.begin( ); run != m_key_runs.end( ); ++run ) {
			const std::int32_t seen = run->m_taken ? sdk::KEY_NONE : run->m_code;
			if( seen != code || run->m_pressed != pressed )
				continue;

			const key_run_t found = *run;
			m_key_runs.erase( run );

			return found;
		}

		// a key they have nothing to do with.
		key_run_t plain;
		plain.m_code    = code;
		plain.m_pressed = pressed;

		return plain;
	}

	void SettingsPart::key_moved( std::int32_t code, bool pressed, bool stamps ) {
		const key_run_t run = take_key_run( code, pressed );

		if( stamps )
			stamp_key( run );

		if( pressed )
			return;

		// the game let go of the bind's first command; the client lets go of the rest.
		game_options::held_sources_t sources{ };

		sources.m_binding = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		sources.m_command = member_callback< &Client::run_command >;
		sources.m_context = m_client;

		const CommandWatch::SourceScope from{ m_client->game( ).m_engine.command_watch( ),
		                                      { command_origin_t::release, code } };
		game_options::release_key( sources, code );
	}

	// the Action commands the key's press or release ran through the custom actions that have it, its bind and
	// its aliases. with any, the demo records the key and them.
	void SettingsPart::stamp_key( const key_run_t& run ) {
		const char* key = settings::engine_key_name( run.m_code );

		if( !key )
			return;

		// collect the commands: the actions' own, and the bind's when the game saw the key.
		key_record_t record{ };
		record.m_client = m_client;

		for( const std::uint32_t action : run.m_actions )
			record.add_name( game_action_of( m_custom_actions.find( action ), run.m_pressed ) );

		if( !run.m_taken ) {
			const char* const bind = m_client->game( ).m_engine.key_binding( run.m_code );
			game_options::key_commands( bind, run.m_pressed, member_callback< &key_record_t::add_bound >, &record );
		}

		if( record.m_length > 0 )
			m_client->get< demos::DemoStamps >( ).input( run.m_pressed, key, record.m_text );
	}
}
