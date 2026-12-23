#pragma once

#include "abi.h"
#include "module.h"

#include <cstdint>

namespace p2sr {

	// Source console color codes embedded in a format string. the engine console
	// panel renders text from the last code onward in the matching color, so a
	// single message can carry several colored segments.
	enum class console_color : std::uint8_t {
		normal = 0x01,  // default text color
		red    = 0x02,  // error
		green  = 0x03,  // success
		blue   = 0x04,  // informational
		yellow = 0x05,  // warning
	};

	// "p2sr" prefix already colored, message follows the given color codes.
	void console_print( const char* format, ... );

	// one line to the console, for the print callbacks that status and
	// command output go through (context unused).
	void console_print_line( void* context, const char* line );

	// the Console > Show client details row, off by default: whether
	// the client's own status chatter, per-event traces and debug detail
	// reach the console. errors, a feature that went off and why, and the
	// answer to a command the player ran always print.
	void set_console_details( bool shown ) noexcept;
	bool console_details( ) noexcept;

	// console_print for a detail line: while the row is off it costs one
	// flag read, no formatting. a caller that formats a line itself first
	// checks console_details( ).
	void console_detail( const char* format, ... );

	// console_print_line's shape, for a print callback whose lines are details.
	void console_detail_line( void* context, const char* line );

	// print through tier0's spew from now on, and make the calling thread the
	// main thread: text printed from any other thread is queued and printed
	// by console_flush, because tier0's spew interleaves when two threads
	// print. until then, text only goes to the debugger (os::debug_print).
	void console_connect( const Module& tier0 ) noexcept;

	// the same with the function that prints given, tier0's Msg or a test's;
	// null leaves only the debugger.
	using msg_fn_t = void( P2SR_CDECL* )( const char*, ... );
	void console_connect( msg_fn_t msg ) noexcept;

	// print queued worker-thread text; the bridge calls it at the start of
	// every frame. one flag read while nothing waits, and nothing at all off
	// the main thread.
	void console_flush( );

}
