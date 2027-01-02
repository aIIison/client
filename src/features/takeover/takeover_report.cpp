#include "takeover.h"

#include "client.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/replay_report.h"
#include "report.h"

#include <array>

// what p2sr_status and p2sr_debug_report say of the takeover.
namespace p2sr::takeover {
	namespace {
		using recorded_partner::Replay;

		// a run that plays goes to the place of the robot it plays.
		void put_replay( std::array< const Replay*, 2 >& robots, const Replay& replay ) {
			const std::int32_t slot = replay.slot( );

			if( replay.started( ) && ( slot == 0 || slot == 1 ) )
				robots[ static_cast< std::size_t >( slot ) ] = &replay;
		}
	}

	std::string Takeover::status( ) const {
		return std::string{ "takeover: " } + ( running( ) ? "on" : "off" ) + ", " +
		       ( m_run->problem( ) ? m_run->problem( ) : "its run is read" );
	}

	void Takeover::report( Report& report ) const {
		report_phase( report );

		// the runs that play now, the partner's or this one's.
		const auto& partner = get< recorded_partner::RecordedPartner >( );

		std::array< const Replay*, 2 > robots{ };
		put_replay( robots, partner.replay( ) );
		put_replay( robots, m_replay );
		put_replay( robots, m_other );

		recorded_partner::report_replays( report, robots[ 0 ], robots[ 1 ] );
	}

	void Takeover::report_phase( Report& report ) const {
		static constexpr const char* phases[]{ "ready", "reading", "restarting", "hurrying", "playing", "yours", "loading" };

		const char* word = state_word( );

		if( on( ) && !m_run->problem( ) )
			word = phases[ static_cast< std::size_t >( m_phase ) ];
		else if( on( ) )
			word = "no_run";

		report.state( "takeover", word );

		if( !running( ) )
			return;

		// the robots it plays, the run's ticks the player takes over at and sees it from, and the run's time.
		const bool blue = m_run->robots( ).m_slot == 0;
		report.value( "blue", blue || m_run->robots( ).m_both );
		report.value( "orange", !blue || m_run->robots( ).m_both );
		report.value( "target", m_target );
		report.value( "lead_in", m_lead_in );
		report.value( "run_ticks", m_run->timeline( ).m_ticks );
		report.value( "retry_kept", m_savestate == savestate_t::kept );
		report.value( "rushed", m_fast );
	}
}
