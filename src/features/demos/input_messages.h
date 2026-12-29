#pragma once

#include "bridge/command_watch.h"
#include "stamp_format.h"

#include <cstdint>
#include <string>

// the messages of what the player and the client did: the console's commands, the custom actions' runs, the buttons
// that are held, and what came before the recording.
namespace p2sr::demos::stamp {
	struct message_reader_t;

	// the first message of what a demo has from before its recording. why: what the history begins with ("the level
	// before it ended"). lost: what there was no room for; empty for nothing.
	MessageWriter history_start( const char* why, const std::string& buttons, const std::string& lost ) noexcept;

	// a command that the console ran, or that the game refused. refusal: why, or null.
	MessageWriter command( const seen_command_t& seen, const char* refusal );

	// a result of its own for a refusal: "blocked (a cheat, and sv_cheats is 0)". flags are the game's FCVAR_* values.
	const char* refusal_text( int flags, bool guest, bool cheats ) noexcept;

	// what the client hears of the console: a null problem is all of it.
	MessageWriter command_sight( const char* problem, const char* refusals_problem );

	// a custom action ran, ended or could run: its number, and what it is and did (custom_actions::run_text and
	// ready_actions).
	MessageWriter custom_action( std::uint32_t id, const std::string& run ) noexcept;

	// the buttons that are down as the file starts or ends.
	MessageWriter buttons_held( const std::string& buttons ) noexcept;

	// -- reading --

	// one of the messages above, after its type byte. false for another type, or one that doesn't read.
	bool input_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry );

	// what the client heard of the console, and how much there was.
	std::string commands_text( const report_t& report );
}
