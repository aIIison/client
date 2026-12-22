#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// sharing a HUD layout or a trigger set: what it holds, as a short
// code a player copies into a chat or saves as a file, and back. A code is
// one line, p2sr.<kind>.<version>.<data>.<check>: the data is the payload
// (the layout's or the set's own text) in URL-safe base64 without padding,
// the check the payload's CRC-32 in eight hex digits, so a code cut short or
// changed in a chat is refused as damaged instead of read in part. A file
// holds the same code. Pure functions on text, so the tests cover them.
namespace p2sr::share {
	// what a code holds. its name is in the code, so one pasted into the
	// other editor says where it belongs.
	enum class kind_t : std::int32_t {
		hud_layout,
		trigger_set,
		viewsnap_routes,
		count
	};

	// the kind's name in a code ("hud", "triggers") and as a player reads it
	// ("HUD layout", "trigger set"); null for count.
	const char* kind_name( kind_t kind ) noexcept;
	const char* kind_label( kind_t kind ) noexcept;

	// the code for a payload of this kind, written by a client whose format is version.
	std::string encode( kind_t kind, std::int32_t version, const std::string& payload );

	// what decode found.
	enum class decode_t : std::int32_t {
		ok,
		empty,       // nothing but blanks
		not_code,    // not a share code at all
		wrong_kind,  // a code of the other kind
		newer,       // made by a newer client: its version is above the one asked for
		damaged,     // cut short or changed
	};

	// the payload of a code of this kind, at most version. blanks anywhere
	// (a chat that wraps it) and backticks around it (a chat's code block)
	// are ignored. found is the code's kind and its version, when it has them.
	decode_t decode( const std::string& text, kind_t kind, std::int32_t version, std::string& payload,
	                 kind_t& found_kind, std::int32_t& found_version );

	// the sentence a player reads when decode refuses a code meant for
	// kind; empty for ok.
	std::string refusal( decode_t result, kind_t kind, kind_t found_kind );

	// URL-safe base64 without padding (RFC 4648, section 5). decode is
	// false for any other character or a length no encoding has.
	std::string base64_encode( const std::string& bytes );
	bool        base64_decode( const std::string& text, std::string& bytes );

	// ---- files ----

	// <user data>/shared, where shared files are saved and listed.
	std::string folder( const char* user_data );

	// a shared file's ending: ".p2sr-hud.txt", ".p2sr-triggers.txt". text,
	// so a chat or mail takes it as it is.
	const char* file_suffix( kind_t kind ) noexcept;

	// a name as a file name: letters, digits, spaces, '-', '_', '(' and ')'
	// kept, anything else '_', at most 48 bytes; "Shared" when nothing is left.
	std::string file_stem( const std::string& name );

	// writes the code into the folder as <file_stem( name )><suffix>, or
	// with " 2", " 3", ... when the name is taken, making the folder when
	// needed. path is the file written; false when it couldn't be.
	bool save_file( const char* user_data, kind_t kind, const std::string& name, const std::string& code,
	                std::string& path );

	// one shared file of a kind.
	struct file_t {
		std::string  m_name;  // without the suffix
		std::string  m_path;
		std::int64_t m_time{ };  // last written, for the order
	};

	// the kind's files in the folder, newest first, at most max.
	std::vector< file_t > list_files( const char* user_data, kind_t kind, std::size_t max );
}
