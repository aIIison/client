#include "submit_rules.h"

#include "board_key.h"
#include "challenge_mode/cm_finish.h"
#include "json.h"

// the rules a run is held against before it goes to the boards, and reading what the boards say.
namespace p2sr::board_submit {
	bool runs_may_go_to( const std::string& base ) noexcept {
		return submitting_approved || fake_board( base );
	}

	const char* refusal( const run_check_t& check ) noexcept {
		// the player's choices.
		if( !check.m_enabled )
			return "submitting is off";

		if( !check.m_linked )
			return "no account is linked";

		// the attempt has to count.
		if( !check.m_finished )
			return "it isn't your finished run";

		if( const char* reason = cm::not_counted_reason( check.m_practice, check.m_not_legal ) )
			return reason;

		if( !check.m_verified )
			return "something that isn't verified was on";

		if( !check.m_saved )
			return "it wasn't saved";

		if( !check.m_has_demo )
			return "no demo was recorded";

		// and to be of use to the boards.
		if( !check.m_board_map )
			return "the boards don't list this chamber";

		if( check.m_coop )
			return "coop runs aren't submitted yet";

		if( !check.m_faster )
			return "your time on the boards is as fast";

		return nullptr;
	}

	outcome_t outcome( const os::http_response_t& response ) noexcept {
		if( response.m_status == os::http_status_t::ok )
			return outcome_t::taken;

		// only a 4xx is an answer, and two of those just ask for patience.
		const std::int32_t code     = response.m_code;
		const bool         answered = response.m_status == os::http_status_t::http_error && code >= 400 && code < 500;
		const bool         patience = code == 408 || code == 429;

		return answered && !patience ? outcome_t::refused : outcome_t::unreached;
	}

	std::string parse_user( const std::string& body ) {
		json::value_t root;
		return json::parse( body.data( ), body.size( ), root ) ? json::text( root, "userId" ) : std::string{ };
	}

	bool parse_current_pb( const std::string& body, std::int64_t& score ) {
		score = 0;

		json::value_t root;
		if( !json::parse( body.data( ), body.size( ), root ) || root.m_type != json::type_t::object )
			return false;

		// {} is no time yet; a row without a score is an answer the client doesn't know.
		if( root.m_keys.empty( ) )
			return true;

		score = json::integer( root, "score" );
		return score > 0;
	}
}
