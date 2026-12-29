#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

// the key that links the client to a player's account on the boards: reading it from what the boards hand out, and the
// client's own file of it.
namespace p2sr::board_submit {
	// a key is letters and digits; the old boards make 32 of them.
	inline constexpr std::size_t min_key_length{ 16 };
	inline constexpr std::size_t max_key_length{ 128 };

	// more than any key file holds.
	inline constexpr std::size_t max_key_file{ 4096 };

	bool valid_key( const std::string& key ) noexcept;

	// the key in what the player copied, or in the boards' key file: the key alone, or a host line and then its key
	// line for each board, of which host's counts. empty when there is none.
	std::string key_from_text( const std::string& text, const std::string& host );

	// how a key is shown: its last four characters after an ellipsis, "…a1b2".
	std::string key_hint( const std::string& key );

	// -- the boards' addresses --

	// the host and port of an http or https address, lowercase: "preview.portal2.sr", "127.0.0.1:8080". empty for
	// anything else.
	std::string host_of( const std::string& url );

	// the boards' page that makes a key; empty without an address.
	std::string key_page_url( const std::string& base );

	// whether an address is the boards' own: https, at portal2.sr or below it. no key goes anywhere else.
	bool real_board( const std::string& url );

	// whether an address is a test's fake board: plain http with a port, on this computer.
	bool fake_board( const std::string& url ) noexcept;

	// -- the key files, which SourceAutoRecord reads too --

	// the name host's page saves its key file under.
	const char* key_file_name( const std::string& host ) noexcept;

	// host's key in the file; empty without one.
	std::string read_key_file( const std::string& path, const std::string& host );

	// the newest file of that name in folder that was written after since. a second download of a name counts too, with
	// the number the browser gives it: "autosubmit_beta (1).key". empty without one.
	std::string newest_key_file( const std::string& folder, const std::string& name,
	                             std::filesystem::file_time_type since );

	// -- the client's own file --

	struct account_t {
		std::string m_host;     // the board the key is for: the only one it is ever sent to
		std::string m_key;      // empty: no account
		std::string m_profile;  // the player's id there; empty until the boards said that the key works
	};

	std::string write_account( const account_t& account );

	// empty for text that isn't an account with a key.
	account_t read_account( const std::string& text );
}
