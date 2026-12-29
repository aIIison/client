#pragma once

#include "callback.h"
#include "config.h"
#include "stamp_format.h"

#include <string>
#include <vector>

namespace p2sr {
	class Client;
}

// the client's own settings a demo records, because the speedrun rules cover them and the console doesn't show
// them: the custom crosshair's and the portal indicator's options and the pictures they draw. The demo stamps
// write all_setting_messages( ) at each file's start and setting_messages( ) at each change. Game thread.
namespace p2sr::demos {
	// a file a setting's value draws: its name in its folder ('/') and its full path, to hash.
	struct setting_file_t {
		std::string m_name;
		std::string m_path;
	};

	// the files setting's value draws now; none for a setting that draws none.
	using setting_files_fn_t = void ( * )( void* context, const char* setting, std::vector< setting_file_t >& files );

	// which settings, and how a value maps to files: crosshair_settings( )'s. the rows that
	// turn them on (custom_crosshair, custom_quickhud, crosshair_pixels) are feature rows, recorded with the others.
	struct recorded_settings_t {
		Config*                    m_config{ };
		std::vector< std::string > m_names;  // recorded in this order; one not in the Config is skipped
		setting_files_fn_t         m_files{ };
		void*                      m_context{ };
	};

	// the crosshair's and the portal indicator's options, with the pictures they draw (setting_stamps_client.cpp).
	recorded_settings_t crosshair_settings( Client& client );

	// a setting's value as a demo records it: a toggle "0" or "1", an integer or key code, a decimal with up to 6
	// significant digits, text or a choice's id as stored.
	std::string setting_text( const Config& config, setting_id_t setting );

	// setting's messages: its value (stamp::message_setting), then its name and BLAKE3 for each file it draws
	// (stamp::message_picture; a file that can't be read has a zero hash). reads those files from disk.
	// false for a setting recorded doesn't cover.
	bool setting_messages( const recorded_settings_t& recorded, setting_id_t setting,
	                       std::vector< stamp::MessageWriter >& out );

	// every recorded setting's messages, in m_names' order.
	void all_setting_messages( const recorded_settings_t& recorded, std::vector< stamp::MessageWriter >& out );

	// what a demo starting now would record: "<name> = <value>" and "picture <name> = <file> <BLAKE3>" lines.
	void print_settings( const recorded_settings_t& recorded, print_fn_t print, void* context );
}
