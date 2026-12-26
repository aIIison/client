#include "recorded_partner.h"

#include "console.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// what the partner says while it waits for the player, and what the log gets of its waits.
namespace p2sr::recorded_partner {
	namespace {
		// what the partner says a link waits for; false for a link it
		// doesn't say.
		bool sync_wait( const link_t& link, partner_sync::wait_t& wait ) noexcept {
			if( link.m_side == link_side_t::ready ) {
				wait = partner_sync::wait_t::pass;
				return true;
			}

			switch( link.m_kind ) {
			case link_kind_t::portal:
				wait = partner_sync::wait_t::portal;
				return true;
			case link_kind_t::gate:
				wait = link.m_gates[ 0 ].m_kind == demos::gate_kind_t::fizzler ? partner_sync::wait_t::fizzler
				                                                               : partner_sync::wait_t::bridge;
				return true;

			case link_kind_t::press:
				wait = partner_sync::wait_t::press;
				return true;
			case link_kind_t::object:
				wait = partner_sync::wait_t::object;
				return true;
			case link_kind_t::gel:
				wait = partner_sync::wait_t::gel;
				return true;
			}

			return false;
		}

		// what the partner says its body stands for.
		partner_sync::wait_t stand_wait( body_reason_t reason ) noexcept {
			switch( reason ) {
			case body_reason_t::none:
			case body_reason_t::aside:
			case body_reason_t::back:
			case body_reason_t::portals:
				break;
			case body_reason_t::runner:
				return partner_sync::wait_t::way;
			case body_reason_t::door:
				return partner_sync::wait_t::door;
			case body_reason_t::bridge:
				return partner_sync::wait_t::blocked;
			case body_reason_t::floor:
				return partner_sync::wait_t::floor;
			case body_reason_t::funnel:
				return partner_sync::wait_t::funnel;
			case body_reason_t::ready:
				return partner_sync::wait_t::contact;
			case body_reason_t::keep:
				return partner_sync::wait_t::come_through;
			case body_reason_t::sync:
				return partner_sync::wait_t::jump;
			case body_reason_t::object:
				return partner_sync::wait_t::object;
			}

			return partner_sync::wait_t::portal;
		}
	}

	// -- its waits --

	// a link the partner stands at: once it has stood cue_after the
	// partner says what it waits for, and when it is freed, the log gets how
	// long it stood (ours: our run's time).
	void RecordedPartner::cue_wait( std::int32_t ours ) {
		const std::vector< link_t >&       links   = m_replay.demo( ).m_links;
		const std::vector< link_state_t >& states  = m_replay.link_states( );
		const std::int32_t                 blocked = m_replay.blocked_link( );
		partner_sync::wait_t               wait{ };

		// it goes on from the one before.
		if( m_wait_link >= 0 && m_wait_link != blocked ) {
			const auto ended = static_cast< std::size_t >( m_wait_link );

			if( ended < links.size( ) && states[ ended ].m_free && sync_wait( links[ ended ], wait ) )
				sync( { partner_sync::kind_t::waited, states[ ended ].m_blocked, ours, wait } );

			// one it comes to again after going back in its run is said again.
			m_wait_link  = -1;
			m_cued       = -1;
			m_stand_cued = body_reason_t::none;
		}

		if( blocked < 0 )
			return;

		m_wait_link = blocked;

		// has it stood long enough here, and was nothing said yet?
		const auto index = static_cast< std::size_t >( blocked );

		if( m_stand_cued != body_reason_t::none || blocked == m_cued || states[ index ].m_blocked < cue_after )
			return;

		if( !sync_wait( links[ index ], wait ) )
			return;

		m_cued = blocked;
		chat( wait, false );
	}

	// its body stands (partner_body.h), at a link or not: the partner says why
	// as soon as it counts as a wait, and the log gets how long it stood once
	// it goes on (a link's wait is cue_wait's).
	void RecordedPartner::cue_stand( std::int32_t ours ) {
		const body_reason_t reason = m_replay.stand( );

		// walking isn't waiting, nor is getting back to its run.
		const bool waits = reason != body_reason_t::none && reason != body_reason_t::aside &&
		                   reason != body_reason_t::back;

		if( !waits ) {
			if( m_stand_cued != body_reason_t::none )
				sync( { partner_sync::kind_t::waited, m_replay.stood( ), ours, stand_wait( m_stand_cued ) } );

			m_stand_cued = body_reason_t::none;
			return;
		}

		// how long has it stood, at its link if it is at one?
		const bool         fell    = m_replay.fell( ) != body_reason_t::none;
		const std::int32_t blocked = m_replay.blocked_link( );
		std::int32_t       stood   = 0;

		if( blocked >= 0 )
			stood = m_replay.link_states( )[ static_cast< std::size_t >( blocked ) ].m_blocked;
		else
			stood = m_replay.stood( );

		if( ( reason == m_stand_cued && fell == m_fell_cued ) || stood < partner_sync::min_wait_ticks )
			return;

		m_stand_cued = reason;
		m_fell_cued  = fell;
		chat( stand_wait( reason ), fell );
	}

	// it gets back to its run after a fall, or for the player: what it said of the waits there can come again, and it says so once a try.
	void RecordedPartner::cue_recovery( ) {
		const way_counts_t& counts = m_replay.way_counts( );

		// what its body stood for is over, and logged, in cue_stand.
		if( counts.m_set_off != m_way_counts.m_set_off )
			m_cued = m_wait_link = -1;

		if( counts.m_tries != m_way_counts.m_tries ) {
			m_lines.tries( );
			chat( partner_sync::recovery_line_t::again );
		}

		if( counts.m_for_player != m_way_counts.m_for_player ) {
			m_lines.tries( );
			chat( partner_sync::recovery_line_t::comes );
		}

		m_way_counts = counts;

		if( m_replay.way_back( ).m_phase == way_phase_t::rests )
			chat( partner_sync::recovery_line_t::rests );
	}

	// -- said and logged --

	void RecordedPartner::sync( const partner_sync::event_t& event ) {
		if( m_sources.m_sync )
			m_sources.m_sync( m_sources.m_context, event );
	}

	// the partner says why it waits or fell: each line once a wait.
	void RecordedPartner::chat( partner_sync::wait_t wait, bool fell ) {
		char text[ 160 ];

		if( m_lines.say( m_replay.demo( ).m_runner, wait, fell, text, sizeof( text ) ) )
			send_line( text );
	}

	void RecordedPartner::chat( partner_sync::recovery_line_t line ) {
		char text[ 160 ];

		if( m_lines.say( m_replay.demo( ).m_runner, line, text, sizeof( text ) ) )
			send_line( text );
	}

	// under its runner's name for either robot.
	void RecordedPartner::send_line( const char* text ) {
		console_detail( "[p2sr] recorded_partner: says \"%s\"\n", text );

		if( m_sources.m_chat )
			m_sources.m_chat( m_sources.m_context, slot( ) + 1, text );
	}
}
