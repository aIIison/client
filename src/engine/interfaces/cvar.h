#pragma once

#include "interface.h"

namespace p2sr::sdk {

	// VEngineCvar007 owns all engine console commands and variables.
	class ICvar final : public Interface {
	public:
		static constexpr const char* version{ "VEngineCvar007" };
		static constexpr std::size_t register_command_slot{ 9 };
		static constexpr std::size_t unregister_command_slot{ 10 };
		static constexpr std::size_t find_command_slot{ 13 };
		// the console's display functions (#276, docs/re/console.md): every
		// line printed to the console reaches each installed one.
		static constexpr std::size_t find_var_slot{ 15 };
		static constexpr std::size_t install_console_display_func_slot{ 22 };
		static constexpr std::size_t remove_console_display_func_slot{ 23 };

		void RegisterCommand( void* command ) {
			call_virtual< void, void* >( this, register_command_slot, command );
		}

		void UnregisterCommand( void* command ) {
			call_virtual< void, void* >( this, unregister_command_slot, command );
		}

		void* FindCommand( const char* name ) {
			return call_virtual< void*, const char* >( this, find_command_slot, name );
		}

		// the variable of that name; null for a command or an unknown name.
		void* FindVar( const char* name ) {
			return call_virtual< void*, const char* >( this, find_var_slot, name );
		}

		// display is an IConsoleDisplayFunc: a VMT of ColorPrint, Print and DPrint.
		void InstallConsoleDisplayFunc( void* display ) {
			call_virtual< void, void* >( this, install_console_display_func_slot, display );
		}

		void RemoveConsoleDisplayFunc( void* display ) {
			call_virtual< void, void* >( this, remove_console_display_func_slot, display );
		}
	};

}
