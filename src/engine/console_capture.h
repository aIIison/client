#pragma once

#include "abi.h"
#include "console_log.h"
#include "interfaces.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace p2sr {

	// the game's console output, as the console itself gets it (docs/re/console.md). vstdlib's ICvar hands every printed
	// line to each installed IConsoleDisplayFunc, the stock console panel among them. the capture installs one more
	// through the public interface and copies each line into a ConsoleLog, so nothing is hooked, and the stock console,
	// the net console and -condebug keep getting the same text.
	class ConsoleCapture {
	public:
		ConsoleCapture( ) = default;
		~ConsoleCapture( );
		ConsoleCapture( const ConsoleCapture& )            = delete;
		ConsoleCapture& operator=( const ConsoleCapture& ) = delete;

		// makes the log (once) and installs the display function. false without the interface, or when the log can't be
		// made.
		bool install( sdk::ICvar* cvar );

		// takes the display function out again. the log stays, so a reader never sees it go. safe to call twice.
		void remove( );

		bool installed( ) const noexcept {
			return m_cvar != nullptr;
		}

		// the captured output; null before the first install.
		ConsoleLog* log( ) noexcept {
			return m_log.get( );
		}

	private:
		// what the engine gets: a VMT pointer first, like any C++ interface, and the capture after it.
		struct display_t {
			void* const*    m_vmt;
			ConsoleCapture* m_owner;
		};

		// IConsoleDisplayFunc's methods, in its VMT order. color is a Source Color: red, green, blue and alpha bytes.
		static void P2SR_THISCALL_HOOK ColorPrint( display_t* self P2SR_EDX, const std::uint8_t* color,
		                                           const char* text );
		static void P2SR_THISCALL_HOOK Print( display_t* self P2SR_EDX, const char* text );
		static void P2SR_THISCALL_HOOK DPrint( display_t* self P2SR_EDX, const char* text );

		// the console's text for a dump; the capture keeps none for the engine.
		static void P2SR_THISCALL_HOOK GetConsoleText( display_t* self P2SR_EDX, char* text, std::size_t size );

		display_t                     m_display{ };
		sdk::ICvar*                   m_cvar{ };
		std::unique_ptr< ConsoleLog > m_log;
	};

	// visits every console command and variable the engine has registered, through vstdlib's command list
	// (engine_signatures_t::cvar_command_list). it walks a few thousand entries, so it is for when the console opens.
	// false when the list's offset isn't known on this OS.
	using console_command_visit_fn_t = void ( * )( void* context, const char* name, const char* help, int flags );
	bool visit_console_commands( sdk::ICvar* cvar, console_command_visit_fn_t visit, void* context );

	// visits the lines the game's own completion offers for a command's arguments, in the game's order
	// (docs/re/console.md): for the typed line "map sp_a1" whole lines such as "map sp_a1_intro1". false when the first
	// word isn't a command with a completion function.
	//
	// game thread only, and only when the typed line changes: the function may look through the game's files.
	using console_argument_visit_fn_t = void ( * )( void* context, const char* line );
	bool visit_command_arguments( sdk::ICvar* cvar, const char* line, console_argument_visit_fn_t visit,
	                              void* context );

}
