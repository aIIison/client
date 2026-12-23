#include "tests.h"
#include "abi.h"
#include "bridge/game_config.h"
#include "engine_signatures.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a game in miniature for GameConfig: two archived cvars and one that isn't, the binds, the writer's
		// command, which records what the file would get, and an engine that runs lines at once.
		struct fake_game_t {
			struct cvar_t {
				ConVar      m_variable{ { "", "", 0 } };
				std::string m_text;

				void set( const char* text ) {
					m_text                 = text;
					m_variable.m_pszString = m_text.data( );
				}
			};

			static inline cvar_t      cvars[ 3 ];
			static inline std::string binds[ 4 ];
			static inline std::string written;  // the last file: the archived cvars, a space after each
			static inline int         writes{ };
			static inline ConCommand* writer{ };

			static void P2SR_CDECL write( const sdk::CCommand& ) {
				++writes;
				written.clear( );

				for( const cvar_t& cvar : cvars ) {
					if( cvar.m_variable.m_nFlags & ( 1 << 7 ) )
						written += std::string{ cvar.m_variable.m_pszString } + " ";
				}
			}

			static void* P2SR_THISCALL_HOOK find( void* P2SR_EDX, const char* name ) {
				if( std::strcmp( name, "host_writeconfig" ) == 0 )
					return writer;

				for( cvar_t& cvar : cvars ) {
					if( std::strcmp( cvar.m_variable.m_pszName, name ) == 0 )
						return &cvar.m_variable;
				}

				return nullptr;
			}

			static const char* P2SR_THISCALL_HOOK binding( void* P2SR_EDX, int code ) {
				return code >= 1 && code < 4 ? binds[ code ].c_str( ) : nullptr;
			}

			// name "value", bind "key" "command" or unbind "key".
			static void P2SR_THISCALL_HOOK execute( void* P2SR_EDX, const char* line ) {
				std::vector< std::string > words;
				std::string                rest = line;

				for( std::size_t at = rest.find( '"' ); at != std::string::npos; at = rest.find( '"' ) ) {
					const std::size_t end = rest.find( '"', at + 1 );
					words.push_back( rest.substr( at + 1, end - at - 1 ) );
					rest = rest.substr( end + 1 );
				}

				if( std::strncmp( line, "bind ", 5 ) == 0 || std::strncmp( line, "unbind ", 7 ) == 0 ) {
					binds[ words[ 0 ][ 1 ] - '0' ] = words.size( ) > 1 ? words[ 1 ] : "";
					return;
				}

				const std::string name{ line, std::strchr( line, ' ' ) };
				for( cvar_t& cvar : cvars ) {
					if( name == cvar.m_variable.m_pszName )
						cvar.set( words[ 0 ].c_str( ) );
				}
			}

			static const char* key_name( std::int32_t code ) {
				static constexpr const char* names[]{ nullptr, "k1", "k2", "k3" };
				return code >= 0 && code < 4 ? names[ code ] : nullptr;
			}

			static void hold_sensitivity( void*, player_cvars_t& held ) {
				held.push_back( { "sensitivity", "3" } );
			}
		};

		// the game's config is written once a change has settled, with the player's own value of a held cvar;
		// a savestate's load leaves options and binds alone.
		bool test_game_config( ) {
			using game_t = fake_game_t;
			bool passed  = true;

			const auto expect = [ &passed ]( bool value ) { passed = passed && value; };

			// the cvars, linked as the engine's list.
			constexpr const char* names[]{ "sensitivity", "name2", "fps_max" };
			for( std::size_t index = 0; index < 3; ++index ) {
				ConVar& variable   = game_t::cvars[ index ].m_variable;
				variable.m_pszName = names[ index ];
				variable.m_nFlags  = index < 2 ? 1 << 7 : 0;
				variable.m_pParent = &variable;
				variable.m_pNext   = index < 2 ? &game_t::cvars[ index + 1 ].m_variable : nullptr;
				game_t::cvars[ index ].set( "1" );
			}

			void*      command_vmt[ 1 ]{ };
			ConCommand writer{ "host_writeconfig", "", &game_t::write };
			writer.m_vmt   = command_vmt;
			game_t::writer = &writer;
			game_t::writes = 0;

			// the engine's two interfaces.
			void* cvar_table[ 16 ]{ };
			cvar_table[ sdk::ICvar::find_command_base_slot ] = reinterpret_cast< void* >( &game_t::find );
			cvar_table[ sdk::ICvar::find_var_slot ]          = reinterpret_cast< void* >( &game_t::find );

			void* cvar_object[ 32 ]{ cvar_table };
			cvar_object[ game::portal2_engine_signatures( ).cvar_command_list / sizeof( void* ) ] =
			    &game_t::cvars[ 0 ].m_variable;

			std::vector< void* > engine_table( 256 );
			engine_table[ sdk::IVEngineClient::key_binding_for_key_slot ] =
			    reinterpret_cast< void* >( &game_t::binding );
			engine_table[ sdk::IVEngineClient::execute_client_cmd_slot ] =
			    reinterpret_cast< void* >( &game_t::execute );
			void** engine_object = engine_table.data( );

			GameConfig config;
			expect( config.install( reinterpret_cast< sdk::ICvar* >( cvar_object ),
			                        reinterpret_cast< sdk::IVEngineClient* >( &engine_object ) ) );

			// nothing changed: no write. a change: once it stood still for a look, and once only.
			expect( !config.write_changes( false ) );
			game_t::cvars[ 0 ].set( "3" );
			expect( !config.write_changes( true ) );
			expect( config.write_changes( true ) && game_t::written == "3 1 " );
			expect( !config.write_changes( true ) );

			// a bind counts too; one that isn't archived doesn't.
			game_t::binds[ 1 ] = "+duck";
			expect( config.write_changes( false ) );
			game_t::cvars[ 2 ].set( "90" );
			expect( !config.write_changes( false ) && game_t::writes == 2 );

			// a held value: no change of the player's, and the writer gets theirs.
			game_t::cvars[ 0 ].set( "0.76" );
			config.set_held( &game_t::hold_sensitivity, nullptr );
			expect( !config.write_changes( false ) );
			game_t::cvars[ 1 ].set( "2" );
			expect( config.write_changes( false ) && game_t::written == "3 2 " );
			expect( std::strcmp( game_t::cvars[ 0 ].m_variable.GetString( ), "0.76" ) == 0 );

			// a savestate's load brings old values and binds back; they go again.
			config.keep( { "fps_max" } );
			game_t::cvars[ 0 ].set( "5" );
			game_t::cvars[ 2 ].set( "60" );
			game_t::binds[ 1 ] = "";
			game_t::binds[ 2 ] = "+use";
			config.put_back( &game_t::key_name );
			expect( game_t::cvars[ 0 ].m_text == "0.76" && game_t::cvars[ 1 ].m_text == "2" );
			expect( game_t::cvars[ 2 ].m_text == "90" );
			expect( game_t::binds[ 1 ] == "+duck" && game_t::binds[ 2 ].empty( ) );

			return passed;
		}

		constexpr test_t tests[]{
		    { "game_config", test_game_config },
		};
	}

	test_table_t game_config_tests( ) noexcept {
		return make_table( tests );
	}
}
