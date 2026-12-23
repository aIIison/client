#include "game_config.h"

#include <cstddef>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr {
	namespace {
		constexpr int cvar_flag_archive{ 1 << 7 };  // FCVAR_ARCHIVE: the config has it

		// no list is longer; a damaged one ends here.
		constexpr std::size_t max_commands{ 65536 };

		// where a variable's value is.
		ConVar* value_of( ConVar* variable ) noexcept {
			return variable && variable->m_pParent ? variable->m_pParent : variable;
		}

		// the player's own values stand in for the held ones while this lives. only the text is swapped, which is
		// all the config's writer reads: no change callback runs, and the game plays on with the held value.
		class OwnValues {
		public:
			OwnValues( sdk::ICvar* cvar, player_cvars_t& held ) {
				m_swapped.reserve( held.size( ) );

				for( player_cvar_t& each : held ) {
					ConVar* variable = value_of( static_cast< ConVar* >( cvar->FindVar( each.m_name.c_str( ) ) ) );

					if( !variable || !variable->m_pszString )
						continue;

					m_swapped.push_back( { variable, variable->m_pszString, variable->m_nFlags } );
					variable->m_pszString = each.m_text.data( );

					if( each.m_unarchived )
						variable->m_nFlags |= cvar_flag_archive;
				}
			}

			// last first, so a variable held twice ends as it was.
			~OwnValues( ) {
				for( auto swapped = m_swapped.rbegin( ); swapped != m_swapped.rend( ); ++swapped ) {
					swapped->m_variable->m_pszString = swapped->m_text;
					swapped->m_variable->m_nFlags    = swapped->m_flags;
				}
			}

			OwnValues( const OwnValues& )            = delete;
			OwnValues& operator=( const OwnValues& ) = delete;

		private:
			struct swapped_t {
				ConVar* m_variable;
				char*   m_text;
				int     m_flags;
			};

			std::vector< swapped_t > m_swapped;
		};

		// whether a console line can carry the text between quotes.
		bool quotable( const std::string& text ) noexcept {
			return text.find_first_of( "\"\r\n" ) == std::string::npos;
		}

		std::string quoted( const std::string& text ) {
			return " \"" + text + "\"";
		}
	}

	std::vector< const char* > with_restart_variables( std::vector< const char* > names ) {
		// they go back in this order: switching cheats off resets the speed, and the speed needs them on.
		names.insert( names.begin( ), { "sv_cheats", "host_timescale" } );

		return names;
	}

	GameConfig*            GameConfig::m_instance{ };
	GameConfig::write_fn_t GameConfig::m_original{ };

	GameConfig::~GameConfig( ) {
		remove( );
	}

	// -- finding the settings --

	bool GameConfig::install( sdk::ICvar* cvar, sdk::IVEngineClient* engine, sdk::IInputSystem* input_system ) {
		remove( );

		if( !cvar || !engine || game::portal2_engine_signatures( ).cvar_command_list <= 0 )
			return false;

		m_write = code_command( cvar, "host_writeconfig" );

		if( !m_write )
			return false;

		m_cvar         = cvar;
		m_engine       = engine;
		m_input_system = input_system;
		m_instance     = this;

		// the archived variables; a command has no such flag.
		const ConCommandBase* command = cvar->m_pConCommandList( );

		for( std::size_t count = 0; command && count < max_commands; ++count, command = command->m_pNext ) {
			if( !( command->m_nFlags & cvar_flag_archive ) || !command->m_pszName )
				continue;

			if( auto* variable = static_cast< ConVar* >( cvar->FindVar( command->m_pszName ) ) )
				m_variables.push_back( variable );
		}

		read( m_written );
		m_last = m_written;

		return true;
	}

	bool GameConfig::hook_writer( void* function, std::size_t prologue ) {
		if( !m_cvar || !function ||
		    !m_writer.install( function, prologue, reinterpret_cast< void* >( &WriteConfiguration ) ) )
			return false;

		m_original = reinterpret_cast< write_fn_t >( m_writer.trampoline( ) );
		return true;
	}

	void GameConfig::remove( ) {
		m_writer.remove( );
		m_variables.clear( );
		m_kept_cvars.clear( );

		m_cvar         = nullptr;
		m_engine       = nullptr;
		m_input_system = nullptr;
		m_write        = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void GameConfig::read( values_t& values ) const {
		values.m_cvars.resize( m_variables.size( ) );
		values.m_binds.resize( sdk::IVEngineClient::button_code_count );

		for( std::size_t index = 0; index < m_variables.size( ); ++index )
			values.m_cvars[ index ] = m_variables[ index ]->GetString( );

		for( std::size_t code = 0; code < values.m_binds.size( ); ++code ) {
			const char* bind       = m_engine->Key_BindingForKey( static_cast< int >( code ) );
			values.m_binds[ code ] = bind ? bind : "";
		}
	}

	player_cvars_t GameConfig::held( ) const {
		player_cvars_t held;

		if( m_held )
			m_held( m_held_context, held );

		return held;
	}

	// -- writing them --

	// the engine writes no read-only config. one that isn't there yet can be written.
	bool GameConfig::writable( ) const {
		namespace fs = std::filesystem;

		std::error_code error;
		const fs::path  file   = fs::path{ m_engine->GetGameDirectory( ) } / "cfg/config.cfg";
		const fs::perms rights = fs::status( file, error ).permissions( );

		return rights == fs::perms::unknown || ( rights & fs::perms::owner_write ) != fs::perms::none;
	}

	bool GameConfig::write_changes( bool settled ) {
		if( !m_cvar )
			return false;

		// the settings as the config would get them.
		player_cvars_t  held_now = held( );
		const OwnValues own{ m_cvar, held_now };
		read( m_now );

		const bool steady = m_now == m_last;
		std::swap( m_now, m_last );

		if( m_last == m_written || ( settled && !steady ) || !writable( ) )
			return false;

		// its callback, not a console line: a demo that records gets no command.
		m_writing = true;
		m_write->m_fnCommandCallback( sdk::CCommand{ } );
		m_writing = false;
		m_written = m_last;

		return true;
	}

	void P2SR_CDECL GameConfig::WriteConfiguration( int player, const char* file ) {
		const GameConfig* config = m_instance;

		if( !config || config->m_writing ) {
			m_original( player, file );
			return;
		}

		player_cvars_t  held_now = config->held( );
		const OwnValues own{ config->m_cvar, held_now };

		m_original( player, file );
	}

	// -- through a savestate's load --

	void GameConfig::keep( const std::vector< const char* >& names ) {
		if( !m_cvar )
			return;

		read( m_kept );
		m_kept_cvars.clear( );

		for( const char* name : names ) {
			if( const auto* variable = static_cast< const ConVar* >( m_cvar->FindVar( name ) ) )
				m_kept_cvars.push_back( { name, variable->GetString( ) } );
		}
	}

	// null for a key the console can't name: one of the second controller's, whose names are the first one's.
	const char* GameConfig::key_name( int code ) const {
		const char* name = m_input_system ? m_input_system->ButtonCodeToString( code ) : nullptr;

		return name && m_input_system->StringToButtonCode( name ) == code ? name : nullptr;
	}

	void GameConfig::put_back( ) {
		if( !m_cvar || m_kept.m_cvars.size( ) != m_variables.size( ) )
			return;

		// the archived cvars join the others.
		for( std::size_t index = 0; index < m_variables.size( ); ++index )
			m_kept_cvars.push_back( { m_variables[ index ]->m_pszName, m_kept.m_cvars[ index ] } );

		// at once: a frame with the savestate's sensitivity would turn the view.
		for( const player_cvar_t& kept : m_kept_cvars ) {
			const auto* variable = static_cast< const ConVar* >( m_cvar->FindVar( kept.m_name.c_str( ) ) );

			if( variable && kept.m_text != variable->GetString( ) && quotable( kept.m_text ) )
				m_engine->ExecuteClientCmd( ( kept.m_name + quoted( kept.m_text ) ).c_str( ) );
		}

		read( m_now );

		for( std::size_t code = 0; code < m_now.m_binds.size( ); ++code ) {
			const std::string& bind = m_kept.m_binds[ code ];

			if( bind == m_now.m_binds[ code ] || !quotable( bind ) )
				continue;

			const char* key = key_name( static_cast< int >( code ) );

			if( !key )
				continue;

			const std::string line = bind.empty( ) ? "unbind" + quoted( key ) : "bind" + quoted( key ) + quoted( bind );
			m_engine->ExecuteClientCmd( line.c_str( ) );
		}

		m_kept_cvars.clear( );
		m_kept = { };
	}
}
