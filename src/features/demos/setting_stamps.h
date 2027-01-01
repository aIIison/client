#pragma once

#include "blake3.h"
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
// write all_setting_messages( ) at each file's start, a value as it changes and pictures as they are loaded. Game thread.
namespace p2sr::demos {
	// a file a setting's value draws: its name in its folder ('/') and the BLAKE3 of the bytes that were loaded from it.
	// zeros: it couldn't be used, so it isn't drawn.
	struct setting_file_t {
		std::string     m_name;
		blake3_digest_t m_digest;
	};

	// the files loaded for setting's value now; none for a setting that draws none.
	using setting_files_fn_t = void ( * )( void* context, const char* setting, std::vector< setting_file_t >& files );

	// which settings, and how a value maps to files (crosshair_settings( )). the rows that turn them on
	// (crosshair, portal_indicator, crosshair_pixels) are feature rows, recorded with the others.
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

	// setting's value (stamp::message_setting). false for a setting recorded doesn't cover.
	bool setting_message( const recorded_settings_t& recorded, setting_id_t setting,
	                      std::vector< stamp::MessageWriter >& out );

	// the name and BLAKE3 of each file loaded for setting (stamp::message_picture).
	void picture_messages( const recorded_settings_t& recorded, const char* setting,
	                       std::vector< stamp::MessageWriter >& out );

	// every recorded setting's value and then its files, in m_names' order.
	void all_setting_messages( const recorded_settings_t& recorded, std::vector< stamp::MessageWriter >& out );

	// what a demo starting now would record: "<name> = <value>" and "picture <name> = <file> <BLAKE3>" lines.
	void print_settings( const recorded_settings_t& recorded, print_fn_t print, void* context );
}
