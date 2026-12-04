#pragma once

#include "engine_signatures.h"
#include "interface.h"

namespace p2sr {
	struct con_command_base_t;
}

namespace p2sr::sdk {

	// VEngineCvar007 owns all engine console commands and variables.
	class ICvar final : public Interface {
	public:
		static constexpr const char* version{ "VEngineCvar007" };
		static constexpr std::size_t register_command_slot{ 9 };
		static constexpr std::size_t unregister_command_slot{ 10 };
		static constexpr std::size_t find_command_slot{ 13 };
		static constexpr std::size_t find_var_slot{ 15 };
		// every ConVar set reaches each installed global change callback
		// (#395, docs/re/coop.md "Coop level timing").
		static constexpr std::size_t install_global_change_callback_slot{ 19 };
		static constexpr std::size_t remove_global_change_callback_slot{ 20 };
		// the console's display functions (#276, docs/re/console.md): every
		// line printed to the console reaches each installed one.
		static constexpr std::size_t install_console_display_func_slot{ 22 };
		static constexpr std::size_t remove_console_display_func_slot{ 23 };

		// a global change callback gets the variable's IConVar
		// (con_var_t::of), then its old text and its old value.
		using change_callback_fn_t = void( P2SR_CDECL* )( void* variable, const char* old_text, float old_value );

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

		// the first of every registered command and variable, where
		// cvar_command_list is known.
		const con_command_base_t* m_pConCommandList( ) noexcept {
			return field< const con_command_base_t* >( game::portal2_engine_signatures( ).cvar_command_list );
		}

		void InstallGlobalChangeCallback( change_callback_fn_t callback ) {
			call_virtual< void, change_callback_fn_t >( this, install_global_change_callback_slot, callback );
		}

		void RemoveGlobalChangeCallback( change_callback_fn_t callback ) {
			call_virtual< void, change_callback_fn_t >( this, remove_global_change_callback_slot, callback );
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
