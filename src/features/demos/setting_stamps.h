#pragma once

#include "callback.h"
#include "config.h"
#include "stamp_format.h"

#include <string>
#include <vector>

namespace p2sr {
	class Client;

	namespace crosshair {
		class Crosshair;
	}
}

// the client's own settings a demo records, as the speedrun rules cover them and the console doesn't show them: the
// options of the custom crosshair and the portal indicator, and the pictures they draw. a demo has all of them at each
// file's start, then a value as it changes and pictures as they load. their on-off rows are feature rows. game thread.
namespace p2sr::demos {
	// a setting's value as a demo records it: a toggle "0" or "1", an integer or key code, a decimal with up to 6
	// significant digits, text or a choice's id as stored.
	std::string setting_text( const Config& config, setting_id_t setting );

	// whether a demo has it.
	bool setting_recorded( const Config& config, setting_id_t setting );

	// one that is recorded, with its value (stamp::message_setting).
	stamp::MessageWriter setting_message( const Config& config, setting_id_t setting );

	// the name and BLAKE3 of each file loaded for the setting (stamp::message_picture); none for one that draws none.
	std::vector< stamp::MessageWriter > picture_messages( const crosshair::Crosshair& crosshair, const char* setting );

	// every recorded setting's value and then its files.
	std::vector< stamp::MessageWriter > all_setting_messages( Client& client );

	// what a demo starting now would record: "<name> = <value>" and "picture <name> = <file> <BLAKE3>" lines.
	void print_settings( Client& client, print_fn_t print, void* context );
}
