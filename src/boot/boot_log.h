#pragma once

#include <string>

// the boot log. the engine console isn't up while the boot step and the
// core's early start-up run, so their messages go to the debugger and to
// <user data>/logs/p2sr.log, in the folder the run uses
// (os::user_data_folder( data_switch )). the core appends to the same file.
namespace p2sr::boot {
	// moves the last run's log in folder to p2sr.previous.log and starts a
	// new one. logging is best effort: without a log file, lines still reach
	// the debugger.
	void open_log( const std::string& folder );

	// the log file's path; empty when it couldn't be opened.
	const std::string& log_path( );

	// writes one printf-style line, with the time in front and a newline after.
	void write_log( const char* format, ... );

	// logs every module the process loads or unloads from now on, so the log
	// shows the core loading before the engine.
	void log_module_loads( );
}
