#pragma once

#include "http.h"

#include <cstdint>
#include <string>

// which runs the client submits to the boards, and what the boards' answers mean.
namespace p2sr::board_submit {
	// the boards' verifiers have approved the client for submitting runs. until then nothing is sent and no run is kept
	// for later, whatever a settings file says; only a scripted test with its fake board on this computer gets past it.
	inline constexpr bool submitting_approved{ false };

	// whether anything about a run may be sent to the board at this address: until then only to a test's fake one.
	bool runs_may_go_to( const std::string& base ) noexcept;

	// what the row in Settings says until then.
	inline constexpr const char* approval_note{ "Waits for the boards' verifiers to approve the client" };

	// what decides whether a finished attempt goes to the boards.
	struct run_check_t {
		// the player's choices.
		bool m_enabled;
		bool m_linked;

		// the attempt.
		bool          m_finished;   // the player's own challenge mode attempt, not a demo's or a coop host's
		bool          m_practice;   // the timer's practice( )
		std::uint32_t m_not_legal;  // the timer's not_legal( )
		bool          m_verified;   // every feature that was on is approved for runs
		bool          m_saved;
		bool          m_has_demo;

		// its chamber.
		bool m_board_map;  // the boards list it
		bool m_coop;
		bool m_faster;  // than the player's time on the boards, or none is known
	};

	// why it doesn't, to follow "Not submitted: ". null when it does. any doubt refuses.
	const char* refusal( const run_check_t& check ) noexcept;

	// -- the boards' answers --

	enum class outcome_t : std::uint8_t {
		taken,
		refused,    // the boards said no
		unreached,  // the boards weren't reached or failed themselves: worth another try
	};

	outcome_t outcome( const os::http_response_t& response ) noexcept;

	// validate-user's answer: the player's id on the boards; empty when it doesn't say.
	std::string parse_user( const std::string& body );

	// current-pb's answer: the player's time there in centiseconds, 0 without one. false when it doesn't say.
	bool parse_current_pb( const std::string& body, std::int64_t& score );
}
