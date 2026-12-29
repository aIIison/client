#include "key_runs.h"

#include "bridge/engine_bridge.h"
#include "chat_takeover.h"
#include "client.h"
#include "client/game_part.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "custom_actions.h"
#include "demos/demo_stamps.h"
#include "game_options/held_keys.h"
#include "place_keys.h"
#include "run/rules.h"
#include "settings/settings_keys.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace p2sr::custom_actions {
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

			return parse_action_bind( bind, id );
		}

		// the game action a custom action's press or release runs; "" for none.
		std::string game_action_of( const action_t* action, bool pressed ) {
			if( !action )
				return { };

			// a toggle's release does nothing.
			if( !pressed && action->m_mode == mode_t::toggle )
				return { };

			// the last step that is one.
			std::string command;

			for( const step_t& step : action->m_steps ) {
				if( step.m_kind != step_kind_t::game_action || step.m_row.empty( ) )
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

				const action_t* action = m_client->get< CustomActions >( ).find( id );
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
	}

	KeyRuns::KeyRuns( ) : SelfAdding{ "key_runs", stage_t::menus } {
	}

	void KeyRuns::install( ) {
		listen< &KeyRuns::on_frame >( );
	}

	void KeyRuns::filter_keys( bool active ) {
		KeyReleases::filter_fn_t filter{ };

		if( active )
			filter = component_callback< &KeyRuns::filter_key >;

		game( ).key_releases( ).set_filter( filter, &client( ) );
	}

	void KeyRuns::on_frame( const frame_event_t& ) {
		// does a demo record this run?
		const bool recording = client( ).mode( ) == run_mode_t::run && get< demos::DemoStamps >( ).recording( );
		const bool stamps    = recording && playing( );

		KeyReleases& keys = game( ).key_releases( );
		keys.take( [ this, stamps ]( std::int32_t code, bool pressed ) { key_moved( code, pressed, stamps ); } );
		m_runs.clear( );

		if( const std::uint32_t lost = keys.take_lost( ) )
			get< demos::DemoStamps >( ).keys_lost( lost );
	}

	// keys run their binds only while the game takes them, not a menu, the console or a chat box.
	bool KeyRuns::playing( ) const {
		key_way_t way;
		way.m_start_held = game( ).start_hold( ).held( );
		way.m_screen_up  = client( ).menus( ).screen_up( );
		way.m_chat_open  = get< ChatTakeover >( ).game_box_open( );

		return game_takes_keys( client( ).game_state( ), way );
	}

	command_asker_t KeyRuns::key_source( std::string_view command ) {
		constexpr auto alias = member_callback< &EngineBridge::alias_value >;

		EngineBridge&   engine = game( );
		command_asker_t source{ };

		for( const auto& [ code, pressed ] : engine.key_releases( ) ) {
			if( game_options::key_runs( engine.key_binding( code ), pressed, code, command, alias, &engine ) )
				source = { command_origin_t::key, code };
		}

		return source;
	}

	// the custom actions see a key before the game does. true keeps it from the game.
	bool KeyRuns::filter_key( std::int32_t code, bool pressed ) {
		key_run_t run;
		run.m_code    = code;
		run.m_pressed = pressed;
		run.m_taken   = get< CustomActions >( ).key_event( code, pressed, run.m_actions );

		if( run.m_taken || !run.m_actions.empty( ) )
			m_runs.push_back( run );

		return run.m_taken;
	}

	// what the custom actions did with the event, which has no code any more when they took it.
	KeyRuns::key_run_t KeyRuns::take_key_run( std::int32_t code, bool pressed ) {
		for( auto run = m_runs.begin( ); run != m_runs.end( ); ++run ) {
			const std::int32_t seen = run->m_taken ? sdk::KEY_NONE : run->m_code;
			if( seen != code || run->m_pressed != pressed )
				continue;

			const key_run_t found = *run;
			m_runs.erase( run );

			return found;
		}

		// a key they have nothing to do with.
		key_run_t plain;
		plain.m_code    = code;
		plain.m_pressed = pressed;

		return plain;
	}

	void KeyRuns::key_moved( std::int32_t code, bool pressed, bool stamps ) {
		const key_run_t run = take_key_run( code, pressed );

		if( stamps )
			stamp_key( run );

		if( pressed )
			return;

		// the game let go of the bind's first command; the client lets go of the rest.
		game_options::held_sources_t sources{ };

		sources.m_binding = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		sources.m_command = member_callback< &Client::run_command >;
		sources.m_context = &client( );

		const CommandWatch::SourceScope from{ game( ).command_watch( ),
		                                      { command_origin_t::release, code } };
		game_options::release_key( sources, code );
	}

	// the Action commands the key's press or release ran through the custom actions that have it, its bind and
	// its aliases. with any, the demo records the key and them.
	void KeyRuns::stamp_key( const key_run_t& run ) {
		const char* key = settings::engine_key_name( run.m_code );

		if( !key )
			return;

		// collect the commands: the actions' own, and the bind's when the game saw the key.
		key_record_t record{ };
		record.m_client = &client( );

		for( const std::uint32_t action : run.m_actions )
			record.add_name( game_action_of( get< CustomActions >( ).find( action ), run.m_pressed ) );

		if( !run.m_taken ) {
			const char* const bind = game( ).key_binding( run.m_code );
			game_options::key_commands( bind, run.m_pressed, member_callback< &key_record_t::add_bound >, &record );
		}

		if( record.m_length > 0 )
			get< demos::DemoStamps >( ).input( run.m_pressed, key, record.m_text );
	}
}
