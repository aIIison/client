#include "coop_link.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// savestates in online coop (docs/re/savestates_online.md): the host's game saves and loads, also for a
// guest that asks, and both players' timers go back with it.
namespace p2sr::coop {
	namespace {
		constexpr const char* save_word{ "save" };
		constexpr const char* load_word{ "load" };

		// a reason as one token of a line, which leaves room for the words before it.
		constexpr std::size_t max_reason_token{ 150 };

		// "<words> <why>", or only the words without a why.
		void with_reason( const char* words, const char* why, char* buffer, std::size_t size ) noexcept {
			char token[ max_reason_token ]{ };
			if( why )
				encode_token( why, token, sizeof( token ) );

			std::snprintf( buffer, size, "%s%s%s", words, token[ 0 ] ? " " : "", token );
		}

		// the reason back from its token; empty without one.
		void read_reason( const char* token, char ( &why )[ max_savestate_reason ] ) noexcept {
			if( !token || !decode_token( token, why, sizeof( why ) ) )
				why[ 0 ] = '\0';
		}
	}

	// ---- the words -----------------------------------------------------------------

	const char* savestate_news_name( coop_savestate_news_t news ) noexcept {
		switch( news ) {
		case coop_savestate_news_t::saved:
			return "saved";

		case coop_savestate_news_t::loaded:
			return "loaded";

		default:
			return "failed";
		}
	}

	bool parse_savestate_news( const char* text, coop_savestate_news_t& news ) noexcept {
		for( const auto candidate :
		     { coop_savestate_news_t::saved, coop_savestate_news_t::loaded, coop_savestate_news_t::failed } ) {
			if( text && std::strcmp( text, savestate_news_name( candidate ) ) == 0 ) {
				news = candidate;
				return true;
			}
		}

		return false;
	}

	const char* savestate_answer_name( coop_savestate_answer_t answer ) noexcept {
		switch( answer ) {
		case coop_savestate_answer_t::taken:
			return "taken";

		case coop_savestate_answer_t::refused:
			return "refused";

		case coop_savestate_answer_t::run_mode:
			return "run";

		case coop_savestate_answer_t::busy:
			return "busy";

		case coop_savestate_answer_t::empty:
			return "empty";

		case coop_savestate_answer_t::failed:
			return "failed";

		default:
			return "off";
		}
	}

	bool parse_savestate_answer( const char* text, coop_savestate_answer_t& answer ) noexcept {
		constexpr coop_savestate_answer_t answers[]{
		    coop_savestate_answer_t::taken, coop_savestate_answer_t::refused, coop_savestate_answer_t::run_mode,
		    coop_savestate_answer_t::off, coop_savestate_answer_t::busy, coop_savestate_answer_t::empty,
		    coop_savestate_answer_t::failed };
		for( const coop_savestate_answer_t candidate : answers ) {
			if( text && std::strcmp( text, savestate_answer_name( candidate ) ) == 0 ) {
				answer = candidate;
				return true;
			}
		}

		return false;
	}

	bool parse_savestate_slot( const char* text, std::size_t& slot ) noexcept {
		// one digit, and not 0.
		if( !text || text[ 0 ] < '1' || text[ 0 ] > '9' || text[ 1 ] )
			return false;

		slot = static_cast< std::size_t >( text[ 0 ] - '0' );
		return true;
	}

	// ---- both sides ----------------------------------------------------------------

	const char* Link::savestate_problem( ) const {
		if( !m_sources.m_events )
			return "the coop link isn't running";

		const bool guest = m_sources.m_role( m_sources.m_context ) == coop_role_t::guest;
		const bool old   = partner_protocol( ) < coop_savestate_protocol;

		// does the partner run the client?
		switch( m_sources.m_partner( m_sources.m_context ) ) {
		case coop_partner_t::p2sr:
			break;

		case coop_partner_t::stock:
			return guest ? "your host doesn't run P2SR, and only the host's game can save and load"
			             : "your partner doesn't run P2SR, and its game has to follow";

		default:
			return "your partner isn't in the game yet";
		}

		// one that knows of savestates?
		if( old )
			return guest ? "your host's P2SR is older; both players need this version"
			             : "your partner's P2SR is older; both players need this version";

		if( guest && m_ask_window_count >= max_asks_per_second )
			return "more than 10 requests in one second; wait a moment";

		return nullptr;
	}

	void Link::keep_attempt( std::size_t slot ) {
		m_kept_attempts[ slot - 1 ] = std::make_unique< kept_attempt_t >( );

		kept_attempt_t& kept       = *m_kept_attempts[ slot - 1 ];
		kept.m_host                = m_host;
		kept.m_guest               = m_guest;
		kept.m_partner_pb          = m_partner_pb;
		kept.m_partner_splits      = m_partner_splits;
		kept.m_partner_split_count = m_partner_split_count;
	}

	// the attempt's number goes back too: the guest's went back with it, so the lines after the load fit.
	void Link::bring_back_attempt( std::size_t slot ) {
		if( !m_kept_attempts[ slot - 1 ] )
			return;

		const kept_attempt_t& kept = *m_kept_attempts[ slot - 1 ];

		m_host                = kept.m_host;
		m_guest               = kept.m_guest;
		m_partner_pb          = kept.m_partner_pb;
		m_partner_splits      = kept.m_partner_splits;
		m_partner_split_count = kept.m_partner_split_count;
	}

	// ---- the host ------------------------------------------------------------------

	bool Link::savestate_done( bool load, std::size_t slot ) {
		if( !m_sources.m_events || slot < 1 || slot > max_savestate_slot )
			return false;

		// this side's half of the attempt.
		follow_role( );
		if( load )
			bring_back_attempt( slot );
		else
			keep_attempt( slot );

		if( !connected( coop_role_t::host ) || partner_protocol( ) < coop_savestate_protocol )
			return false;

		// the host's copy of the guest's settings went back too.
		if( load && m_restart_ready )
			note_restart( );

		// the guest does the same when it hears of it.
		const coop_savestate_news_t news = load ? coop_savestate_news_t::loaded : coop_savestate_news_t::saved;
		char                        message[ 32 ];
		std::snprintf( message, sizeof( message ), "%s %u", savestate_news_name( news ),
		               static_cast< unsigned >( slot ) );

		return send_words( savestate_line_kind, message );
	}

	bool Link::savestate_failed( std::size_t slot, const char* why ) {
		if( !connected( coop_role_t::host ) || partner_protocol( ) < coop_savestate_protocol )
			return false;

		char words[ 32 ];
		char message[ max_coop_line ];
		std::snprintf( words, sizeof( words ), "%s %u", savestate_news_name( coop_savestate_news_t::failed ),
		               static_cast< unsigned >( slot ) );
		with_reason( words, why, message, sizeof( message ) );

		return send_words( savestate_line_kind, message );
	}

	bool Link::host_take_savestate( std::int32_t count, const char* const* arguments ) {
		if( count != 3 || partner_protocol( ) < coop_savestate_protocol )
			return false;

		// what does the guest want?
		const char* const   id   = arguments[ 0 ];
		const char* const   verb = arguments[ 1 ];
		savestate_request_t request{ };
		if( !request_id( id ) || std::strlen( id ) >= sizeof( m_savestate_pending ) || !verb )
			return false;

		request.m_load = std::strcmp( verb, load_word ) == 0;
		if( !request.m_load && std::strcmp( verb, save_word ) != 0 )
			return false;

		if( !parse_savestate_slot( arguments[ 2 ], request.m_slot ) )
			return false;

		// do it, if the host allows it.
		coop_savestate_reply_t reply{ coop_savestate_answer_t::off, "" };
		if( m_savestate_listener )
			reply = m_savestate_listener( m_savestate_context, request );

		// and say how that goes.
		char words[ 64 ];
		char message[ max_coop_line ];
		std::snprintf( words, sizeof( words ), "%s %s", id, savestate_answer_name( reply.m_answer ) );
		with_reason( words, reply.m_why, message, sizeof( message ) );
		send_words( savestate_answer_kind, message );

		return true;
	}

	// ---- the guest -----------------------------------------------------------------

	bool Link::request_savestate( const savestate_request_t& request ) {
		if( !m_sources.m_events || !m_sources.m_ask || !connected( coop_role_t::guest ) )
			return false;

		asks_follow_role( );
		if( savestate_problem( ) || request.m_slot < 1 || request.m_slot > max_savestate_slot )
			return false;

		// the request's id: this session and the next number.
		char id[ sizeof( m_savestate_pending ) ];
		char line[ max_coop_line + 1 ];
		format_id( m_sources.m_session, m_ask_request + 1, id, sizeof( id ) );
		std::snprintf( line, sizeof( line ), "%s %s %s %u", savestate_line_kind, id,
		               request.m_load ? load_word : save_word, static_cast< unsigned >( request.m_slot ) );

		if( !send_ask( line ) )
			return false;

		// now wait for its answer.
		copy_text( m_savestate_pending, id );
		return true;
	}

	bool Link::guest_take_savestate_answer( std::int32_t count, const char* const* arguments ) {
		// is it an answer from the host?
		coop_savestate_answer_t answer{ };
		if( count < 2 || count > 3 || !arguments[ 0 ] )
			return false;

		if( !connected( coop_role_t::guest ) || !parse_savestate_answer( arguments[ 1 ], answer ) )
			return false;

		// only the latest request's answer counts, and only once.
		asks_follow_role( );
		if( !m_savestate_pending[ 0 ] || std::strcmp( arguments[ 0 ], m_savestate_pending ) != 0 )
			return false;

		m_savestate_pending[ 0 ] = '\0';

		char why[ max_savestate_reason ];
		read_reason( count == 3 ? arguments[ 2 ] : nullptr, why );
		if( m_savestate_answer_listener )
			m_savestate_answer_listener( m_savestate_guest_context, answer, why );

		return true;
	}

	// the host saved or loaded: this player's half of the attempt follows.
	bool Link::guest_take_savestate( std::int32_t count, const char* const* arguments ) {
		coop_savestate_news_t news{ };
		std::size_t           slot{ };
		if( count < 2 || count > 3 || !connected( coop_role_t::guest ) )
			return false;

		if( !parse_savestate_news( arguments[ 0 ], news ) || !parse_savestate_slot( arguments[ 1 ], slot ) )
			return false;

		if( news == coop_savestate_news_t::saved )
			keep_attempt( slot );
		else if( news == coop_savestate_news_t::loaded )
			bring_back_attempt( slot );

		// the practice tools do the rest.
		char why[ max_savestate_reason ];
		read_reason( count == 3 ? arguments[ 2 ] : nullptr, why );
		if( m_savestate_news_listener )
			m_savestate_news_listener( m_savestate_guest_context, news, slot, why );

		return true;
	}
}
