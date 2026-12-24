#pragma once

#include "abi.h"
#include "interface.h"
#include "virtual.h"

#include <cstddef>

namespace p2sr {
	struct ConCommandBase;
}

namespace p2sr::sdk {

	// VEngineCvar007: every console command and variable the game has.
	class ICvar final : public Interface {
	public:
		static constexpr const char* version{ "VEngineCvar007" };

		// gets the variable's IConVar (ConVar::of), then its old text and its old value.
		using change_callback_fn_t = void( P2SR_CDECL* )( void* variable, const char* old_text, float old_value );

		union {
			Virtual< void( void* command ), 9 >  RegisterConCommand;
			Virtual< void( void* command ), 10 > UnregisterConCommand;

			// the command or the variable of that name.
			Virtual< void*( const char* name ), 13 > FindCommandBase;

			// the variable; null for a command or an unknown name.
			Virtual< void*( const char* name ), 15 > FindVar;

			// a callback gets every change of any variable (docs/re/coop.md, "Coop level timing").
			Virtual< void( change_callback_fn_t callback ), 19 > InstallGlobalChangeCallback;
			Virtual< void( change_callback_fn_t callback ), 20 > RemoveGlobalChangeCallback;

			// display is an IConsoleDisplayFunc, a method table of ColorPrint, Print and DPrint: every line printed to
			// the console reaches it (docs/re/console.md).
			Virtual< void( void* display ), 22 > InstallConsoleDisplayFunc;
			Virtual< void( void* display ), 23 > RemoveConsoleDisplayFunc;
		};

		// how far into it the first of every registered command and variable is.
		static constexpr std::ptrdiff_t command_list_offset{ 0x30 };

		const ConCommandBase* m_pConCommandList( ) noexcept {
			return field< const ConCommandBase* >( command_list_offset );
		}
	};
	static_assert( sizeof( ICvar ) == 1, "nothing may stand before a Virtual" );

}
