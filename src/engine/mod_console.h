#pragma once

#include "abi.h"
#include "console_commands.h"
#include "mod_loader.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace p2sr {

	// the engine side of the mod API's console (#91, mods/mod_loader.h):
	// a mod's commands become engine ConCommands through the bridge's
	// registry, all answered by one dispatcher that looks the name up. A mod's
	// cvar is a value the client keeps, behind a ConCommand of its name: with
	// no argument it prints the value, with one it sets it. That keeps the
	// engine's ConVar layout and allocator out of mod code; mods read and set
	// the value through cvar_text / set_cvar_text. Names arrive with the mod
	// id prefix already added. Game thread only.
	class EngineModConsole final : public mods::ModConsole {
	public:
		static constexpr std::size_t max_arguments{ 64 };  // CCommand's own limit

		explicit EngineModConsole( ConsoleCommandRegistry& registry ) noexcept;
		~EngineModConsole( ) override;
		EngineModConsole( const EngineModConsole& )            = delete;
		EngineModConsole& operator=( const EngineModConsole& ) = delete;

		// false before the console is connected, for an empty name, or when
		// the engine already has a command or cvar of that name.
		bool add_command( const char* name, const char* help, command_fn_t callback, void* context ) override;
		void remove_command( const char* name ) override;
		bool add_cvar( const char* name, const char* help, const char* default_value ) override;
		void remove_cvar( const char* name ) override;

		const char* cvar_text( const char* name ) override;
		bool        set_cvar_text( const char* name, const char* value ) override;

	private:
		struct command_t {
			std::string  m_name;
			std::string  m_help;
			command_fn_t m_callback{ };
			void*        m_context{ };
		};

		struct cvar_t {
			std::string m_name;
			std::string m_help;
			std::string m_value;
		};

		static void P2SR_CDECL Dispatch( const sdk::CCommand& command );
		static void P2SR_CDECL CvarDispatch( const sdk::CCommand& command );

		command_t* find_command( const char* name ) noexcept;
		cvar_t*    find_cvar( const char* name ) noexcept;

		static EngineModConsole* m_instance;

		ConsoleCommandRegistry&                     m_registry;
		std::vector< std::unique_ptr< command_t > > m_commands;  // stable addresses: the engine keeps the name pointers
		std::vector< std::unique_ptr< cvar_t > >    m_cvars;
	};

}
