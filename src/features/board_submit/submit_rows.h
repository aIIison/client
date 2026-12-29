#pragma once

#include "config.h"

#include <cstddef>
#include <cstdint>

// the two rows in Settings: the account with its buttons, and whether runs are submitted.
namespace p2sr::board_submit {
	inline constexpr const char* rows_section{ "Submitting runs" };
	inline constexpr const char* account_setting{ "tool_board_account" };  // only the row's place in Settings
	inline constexpr const char* submit_setting{ "board_submit" };

	setting_info_t account_setting_info( );
	setting_info_t submit_setting_info( );

	// how the account stands.
	enum class link_state_t : std::uint8_t {
		loading,    // its file isn't read yet
		unlinked,   // no key
		waiting,    // the page that makes one is open: a key file in Downloads, or a copied key
		checking,   // the boards are asked whether the key works
		linked,     // it does
		unreached,  // the boards didn't answer: the key is kept
		refused,    // the boards didn't take the key, and it is gone
		count
	};

	// what a button does.
	enum class link_action_t : std::uint8_t {
		none,
		make_key,
		use_sar_key,
		paste_key,
		check_again,
		cancel,
		unlink,
		count
	};

	// the first button stands at the right.
	inline constexpr std::size_t link_buttons{ 2 };

	// the account's row.
	struct account_row_t {
		link_state_t m_state{ link_state_t::loading };
		bool         m_sar_has_key{ };  // SourceAutoRecord has a key for these boards

		link_action_t action( std::size_t button ) const noexcept;

		// "" for no button.
		const char* label( std::size_t button ) const noexcept;

		// the line. name is the player's on the boards, when it is known, and hint the key's last characters.
		void note( const char* name, const char* hint, char* out, std::size_t size ) const;

		// the state in p2sr_status: "linked".
		const char* state_text( ) const noexcept;
	};
}
