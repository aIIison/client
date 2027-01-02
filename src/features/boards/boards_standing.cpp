#include "boards.h"

// the player's points and places on the boards, which the main menu's player card shows.
namespace p2sr::boards {
	// asked for once per profile_ttl, and answered from the cache within it and when offline.
	const leaderboard::standing_t* Boards::standing( ) {
		ask_standing( );

		return on( ) && m_standing_known ? &m_standing : nullptr;
	}

	void Boards::ask_standing( ) {
		if( !can_ask( ) || !m_profile[ 0 ] || m_standing_request != invalid_board_request )
			return;

		if( m_standing_asked_at != 0 && now( ) - m_standing_asked_at < Leaderboard::profile_ttl )
			return;

		// the peak first: the role is right as soon as the points show.
		if( m_peak_request == invalid_board_request ) {
			m_peak_request = get< Leaderboard >( ).request_peak( m_profile );
			m_pending += m_peak_request != invalid_board_request ? 1 : 0;
		}

		m_standing_request = get< Leaderboard >( ).request_standing( m_profile );
		if( m_standing_request == invalid_board_request )
			return;

		++m_pending;
		m_standing_asked_at = now( );
	}

	bool Boards::standing_pending( ) const {
		return on( ) && !m_standing_known && m_standing_request != invalid_board_request;
	}

	// a failure keeps what is known; so does an answer for a player who is no longer "you".
	void Boards::take_standing( const board_result_t& result ) {
		m_standing_request = invalid_board_request;

		if( m_pending > 0 )
			--m_pending;

		if( result.m_key == m_profile && holds_data( result.m_status ) ) {
			const leaderboard::peak_points_t peak = m_standing.m_peak;

			m_standing        = result.m_standing;
			m_standing.m_peak = peak;
			m_standing_known  = true;
		}

		++m_revision;
	}

	void Boards::take_peak( const board_result_t& result ) {
		m_peak_request = invalid_board_request;

		if( m_pending > 0 )
			--m_pending;

		if( result.m_key == m_profile && holds_data( result.m_status ) )
			m_standing.m_peak = result.m_standing.m_peak;

		++m_revision;
	}
}
