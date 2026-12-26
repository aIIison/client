#pragma once

#include "exported.h"
#include "game_modules.h"
#include "interface.h"
#include "interface_factory.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	struct ConCommandBase;
	struct ConVar;

	// gets every line printed to the console, once an object of ours is installed (docs/re/console.md).
	class IConsoleDisplayFunc {
	public:
		// color is a Source Color: red, green, blue and alpha bytes.
		virtual void ColorPrint( const std::uint8_t* color, const char* text ) = 0;
		virtual void Print( const char* text )                                 = 0;
		virtual void DPrint( const char* text )                                = 0;

		// the text the console shows, for a dump.
		virtual void GetConsoleText( char* text, std::size_t size ) const = 0;

	protected:
		// the engine never destroys one, and the interface has no destructor in its method table.
		~IConsoleDisplayFunc( ) = default;
	};

	// VEngineCvar007: every console command and variable the game has.
	class ICvar final : public Interface {
	public:
		static constexpr const char* version{ "VEngineCvar007" };

		// gets the variable's IConVar (ConVar::of), then its old text and its old value.
		using change_callback_fn_t = void ( * )( void* variable, const char* old_text, float old_value );

		union {
			Virtual< void( ConCommandBase* command ), 9 >  RegisterConCommand;
			Virtual< void( ConCommandBase* command ), 10 > UnregisterConCommand;

			// the command or the variable of that name.
			Virtual< ConCommandBase*( const char* name ), 13 > FindCommandBase;

			// the variable; null for a command or an unknown name.
			Virtual< ConVar*( const char* name ), 15 > FindVar;

			// a callback gets every change of any variable (docs/re/coop.md, "Coop level timing").
			Virtual< void( change_callback_fn_t callback ), 19 > InstallGlobalChangeCallback;
			Virtual< void( change_callback_fn_t callback ), 20 > RemoveGlobalChangeCallback;

			Virtual< void( IConsoleDisplayFunc* display ), 22 > InstallConsoleDisplayFunc;
			Virtual< void( IConsoleDisplayFunc* display ), 23 > RemoveConsoleDisplayFunc;
		};

		// the first of every registered command and variable.
		const ConCommandBase* m_pConCommandList( ) noexcept {
			return field< const ConCommandBase* >( 0x30 );
		}
	};
	static_assert( sizeof( ICvar ) == 1, "nothing may stand before a Virtual" );

	// older Source branches also give out the ICvar through this.
	inline constexpr Exported< Free< create_interface_fn_t( ) > > VStdLib_GetICVarFactory{ vstdlib, "VStdLib_GetICVarFactory" };

}
