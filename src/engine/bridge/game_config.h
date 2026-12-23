#pragma once

#include "console_commands.h"
#include "detour.h"
#include "player_cvar.h"
#include "sdk.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	// the player's settings the game keeps itself, its archived cvars and the keys' binds, and config.cfg, where
	// they go (docs/re/loads.md, "The config writer"). the game writes that file only as it quits; the client has
	// it written with the game's own host_writeconfig when they changed. whoever has it written, a cvar the client
	// holds goes in with the player's value. the settings also stay as they are through a savestate's load. game
	// thread only.
	class GameConfig {
	public:
		// adds every cvar held at another value than the player's now.
		using held_fn_t = void ( * )( void* context, player_cvars_t& held );

		// the console's name for a key code; null for none.
		using key_name_fn_t = const char* (*)( std::int32_t code );

		GameConfig( ) = default;
		~GameConfig( );
		GameConfig( const GameConfig& )            = delete;
		GameConfig& operator=( const GameConfig& ) = delete;

		// what they are now counts as written: the game has just run its config. false, and nothing is written
		// or kept, when the console's list or the writer's command isn't known.
		bool install( sdk::ICvar* cvar, sdk::IVEngineClient* engine );
		void remove( );

		// the engine's writer, which the quit calls itself. without it a held value gets into the config the game
		// writes as it quits. false when it can't be hooked.
		bool hook_writer( void* function, std::size_t prologue );

		void set_held( held_fn_t held, void* context ) noexcept {
			m_held         = held;
			m_held_context = context;
		}

		// writes the config if anything in it changed since the last write. settled: only once nothing changed
		// since the call before, so a dragged slider is one write.
		bool write_changes( bool settled );

		// before a savestate's load: what the settings are, and these cvars, which the game doesn't archive.
		void keep( const std::vector< const char* >& names );

		// after it: what the load changed goes back.
		void put_back( key_name_fn_t key_name );

	private:
		// the settings' texts, in m_variables' order and by key code.
		struct values_t {
			std::vector< std::string > m_cvars;
			std::vector< std::string > m_binds;

			bool operator==( const values_t& other ) const {
				return m_cvars == other.m_cvars && m_binds == other.m_binds;
			}
		};

		// Host_WriteConfiguration: a splitscreen player's slot, -1 for the config of the whole game, and the file's
		// name under cfg/.
		using write_fn_t = void( P2SR_CDECL* )( int player, const char* file );
		static void P2SR_CDECL WriteConfiguration( int player, const char* file );

		player_cvars_t held( ) const;
		void           read( values_t& values ) const;

		static GameConfig* m_instance;

		// stays after remove: another tool's hook over ours may still call it.
		static write_fn_t m_original;

		sdk::ICvar*            m_cvar{ };
		sdk::IVEngineClient*   m_engine{ };
		ConCommand*            m_write{ };   // host_writeconfig
		Detour                 m_writer;     // what it runs, and the quit
		std::vector< ConVar* > m_variables;  // the archived ones

		held_fn_t m_held{ };
		void*     m_held_context{ };

		values_t       m_written;  // in the file
		values_t       m_last;     // at the last look
		values_t       m_now;
		values_t       m_kept;  // through a savestate's load, and the cvars that aren't archived
		player_cvars_t m_kept_cvars;
	};
}
