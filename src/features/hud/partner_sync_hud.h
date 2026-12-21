#pragma once

#include "events.h"
#include "hud.h"
#include "partner_sync.h"
#include "ui.h"

// the recorded partner's sync on the HUD (#1429, docs/recorded-partner-plan.md,
// "What the runner sees"): a card at the top of the screen, in its own
// document (ui/screens/hud/partner_sync.rml) and data model
// ("partner_sync"), with a row for each thing RecordedPartner says:
// - the runner at a meeting point: its name and the delta to the
//   recording's runner there, as the timer's delta, for show_seconds;
// - "Partner in 1.20" while the runner waits there first, counting down;
// - "Partner waiting for your portal" while a link's wait goes on, or why
//   its body stands ("You are in the partner's way");
// - "Waited 0.40 for your portal" once it ended (0.10 or more),
//   "Partner didn't wait for your portal" for a committed link that wasn't
//   there, and "Partner caught up", each for show_seconds.
// Practice only (the partner plays there). The registry holds it hidden
// (it fades) while no row shows; rows fade in and out. The frame listener
// only counts while a timed row shows; nothing allocates, and only the
// countdown changes per tick, while it counts.
namespace p2sr::hud {
	class PartnerSyncHud {
	public:
		static constexpr const char* element_id{ "partner_sync" };
		static constexpr const char* model_name{ "partner_sync" };
		static constexpr const char* document{ "screens/hud/partner_sync.rml" };
		// how long a meeting point's delta, a wait that ended, a missed link and a catch up show.
		static constexpr double show_seconds{ 3.0 };

		PartnerSyncHud( ) = default;
		~PartnerSyncHud( );
		PartnerSyncHud( const PartnerSyncHud& )            = delete;
		PartnerSyncHud& operator=( const PartnerSyncHud& ) = delete;

		bool install( Ui& ui, Events& events, HudRegistry& registry );
		void remove( );

		// what RecordedPartner said, shown and kept in the log.
		void show( const partner_sync::event_t& event );

		// the level's meeting points and waits, for the run-finished panel.
		const partner_sync::log_t& log( ) const noexcept {
			return m_log;
		}

		// the timed rows' clock moves on by seconds.
		void tick( double seconds );

	private:
		void held( );

		Ui*                 m_ui{ };
		Events*             m_events{ };
		HudRegistry*        m_registry{ };
		ui_model_t          m_model{ invalid_model };
		partner_sync::log_t m_log{ };
		double              m_clock{ };
		// the texts stay while their row fades out.
		char m_meeting[ 24 ]{ };
		char m_delta[ 16 ]{ };
		char m_countdown[ 16 ]{ };
		char m_waiting[ 40 ]{ };
		char m_waited_for[ 40 ]{ };
		char m_missed_for[ 40 ]{ };
		char m_waited[ 16 ]{ };
		bool m_ahead{ };
		bool m_behind{ };
		bool m_orange{ };  // the partner plays orange: the runner is blue
		bool m_has_meeting{ };
		bool m_has_countdown{ };
		bool m_has_waiting{ };
		bool m_stands{ };  // the waiting text is the whole cue
		bool m_has_waited{ };
		bool m_has_missed{ };
		bool m_has_caught_up{ };
		// when each timed row goes, on m_clock.
		double m_meeting_until{ };
		double m_waited_until{ };
		double m_missed_until{ };
		double m_caught_up_until{ };
	};
}
