#pragma once

#include "callback.h"
#include "config.h"
#include "stamp_format.h"

#include <string>
#include <vector>

// the client's own settings the speedrun rules cover that the console doesn't
// show: the custom crosshair's and the portal indicator's options and
// the pictures they draw. A demo records every one at each file's start and
// each change at its tick (stamp::message_setting), and for a setting whose
// value draws files, each file's name and BLAKE3 (stamp::message_picture).
// The rows that turn them on (custom_crosshair, custom_quickhud,
// crosshair_pixels) are feature rows, recorded with the others. Which settings
// and how a value maps to files is the caller's (core, which knows the
// crosshair); this only reads the Config. Game thread; the disk is read only
// for a picture, at a file's start or when its setting changes.
namespace p2sr::demos {
	// a file a setting's value draws: its name in its folder ('/') and its
	// full path, to hash.
	struct setting_file_t {
		std::string m_name;
		std::string m_path;
	};

	// the files setting's value draws now; none for a setting that draws none.
	using setting_files_fn_t = void ( * )( void* context, const char* setting, std::vector< setting_file_t >& files );

	struct recorded_settings_t {
		Config*                    m_config{ };
		std::vector< std::string > m_names;  // recorded in this order; one not in the Config is skipped
		setting_files_fn_t         m_files{ };
		void*                      m_context{ };
	};

	// a setting's value as a demo records it: a toggle "0" or "1", an integer
	// or key code, a decimal with up to 6 significant digits, text or a
	// choice's id as stored.
	std::string setting_text( const Config& config, setting_id_t setting );

	// setting's messages: its value, then a picture message for each file it
	// draws (a file that can't be read has a zero hash). false for a setting
	// recorded isn't covering.
	bool setting_messages( const recorded_settings_t& recorded, setting_id_t setting,
	                       std::vector< stamp::MessageWriter >& out );

	// every recorded setting's messages, in m_names' order.
	void all_setting_messages( const recorded_settings_t& recorded, std::vector< stamp::MessageWriter >& out );

	// what a demo starting now would record: "<name> = <value>" and
	// "picture <name> = <file> <BLAKE3>" lines.
	void print_settings( const recorded_settings_t& recorded, print_fn_t print, void* context );
}
