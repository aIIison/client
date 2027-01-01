#pragma once

#include "console_log.h"
#include "vstdlib/cvar.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace p2sr {

	// the game's console output, as the console itself gets it (docs/re/console.md): vstdlib's ICvar hands every
	// printed line to each installed IConsoleDisplayFunc. the capture installs one more through the public interface
	// and copies each line into a ConsoleLog, so nothing is hooked.
	class ConsoleCapture {
	public:
		ConsoleCapture( ) = default;
		~ConsoleCapture( );
		ConsoleCapture( const ConsoleCapture& )            = delete;
		ConsoleCapture& operator=( const ConsoleCapture& ) = delete;

		// makes the log (once) and installs the display function. false without the interface, or when the log can't be
		// made.
		bool install( sdk::ICvar* cvar );

		// the lines the log leaves out. it may come before the install, so that the first line is filtered too.
		void set_filter( std::vector< console_rule_t > rules );

		// takes the display function out again. the log stays, so a reader never sees it go. safe to call twice.
		void remove( );

		bool installed( ) const noexcept {
			return m_cvar != nullptr;
		}

		// the captured output; null before the first install or filter.
		ConsoleLog* log( ) noexcept {
			return m_log.get( );
		}

	private:
		bool make_log( );

		// what the engine gets. it copies each line into the log.
		class Display final : public sdk::IConsoleDisplayFunc {
		public:
			explicit Display( const ConsoleCapture& owner ) noexcept : m_owner{ owner } {
			}

			void ColorPrint( const std::uint8_t* color, const char* text ) override;
			void Print( const char* text ) override;
			void DPrint( const char* text ) override;

			// the capture keeps no text for the engine.
			void GetConsoleText( char* text, std::size_t size ) const override;

		private:
			const ConsoleCapture& m_owner;
		};

		Display                       m_display{ *this };
		sdk::ICvar*                   m_cvar{ };
		std::unique_ptr< ConsoleLog > m_log;
	};

	// visits every console command and variable the engine has registered, through vstdlib's command list. it walks a
	// few thousand entries, so it is for when the console opens. false when there is no list, or it has no end.
	using console_command_visit_fn_t = void ( * )( void* context, const char* name, const char* help, int flags );
	bool visit_console_commands( sdk::ICvar* cvar, console_command_visit_fn_t visit, void* context );

	// visits the lines the game's own completion offers for a typed line, in the game's order (docs/re/console.md): for
	// "map sp_a1" whole lines such as "map sp_a1_intro1". false when the first word has no completion function. game
	// thread, and only when the line changes: it may look through the game's files.
	using console_argument_visit_fn_t = void ( * )( void* context, const char* line );
	bool visit_command_arguments( sdk::ICvar* cvar, const char* line, console_argument_visit_fn_t visit,
	                              void* context );

}
