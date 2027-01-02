#pragma once

#include "config.h"
#include "number_row.h"
#include "run/ghost.h"
#include "takeover_timeline.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstdint>

// the Takeover block of the Practice screen's card (features/takeover): whether the picked chamber starts with a run
// that plays up to a point, and which point and lead-in. it binds itself into the screen's data model, and changes
// the same point and lead-in as the rows elsewhere. game thread only.
namespace p2sr {
	class Client;
}

namespace p2sr::practice {
	// how the block says a run's demo is doing. problem is why it can't be taken over; null when it can.
	const char* takeover_demo_text( ghost::demo_state_t demo, const char* problem ) noexcept;

	class TakeoverCard {
	public:
		// the start choice: with a takeover while on.
		static constexpr const char* start_setting{ "practice.take_over" };

		// the lead-in's row in the document's events, which the screen passes on.
		static constexpr std::int32_t lead_in_row{ 0 };

		TakeoverCard( )                                = default;
		TakeoverCard( const TakeoverCard& )            = delete;
		TakeoverCard& operator=( const TakeoverCard& ) = delete;

		void install( Client& client );
		bool bind( Ui& ui, ui_model_t model );

		// the card shows this map, started so; null for none. refusal is why it can't start with a takeover; null when
		// it can.
		void show( const char* map, const char* refusal, robot_t player, bool partner );

		// shows it again after a change: the timeline shows the lead-in too.
		void refresh( );

		// nothing is asked for any more: the screen closed.
		void look_away( );

		// once a frame while open; true when what it shows changed.
		bool tick( );

		// its keys: T the start, Page Up, Page Down, comma and period the point, L the lead-in, D a failed download
		// again. false for any other.
		bool key( std::int32_t key );

		// Start takes over.
		bool chosen( ) const noexcept {
			return m_chosen;
		}

		// starts it, once the map was; false, with the reason shown, when it can't.
		bool start( );

		// why the run can't be taken over yet; null when it can.
		const char* problem( ) const noexcept {
			return m_problem;
		}

		NumberRow& lead_in( ) noexcept {
			return m_lead_in;
		}

		void choose( bool take_over );

		// the point's number: typed, or by its - and +.
		void type_point( const char* text );
		void press_point( control_steps_t steps );

	private:
		void bind_events( model_binder_t& bind );
		bool offered( ) const;
		void build_run( );
		void build_rows( );
		void publish( );
		void toast( const char* text );

		void pick_point( std::int32_t ticks );

		// what the document's controls do.
		void slide_point( float place );
		void jump_point( std::int32_t direction );
		void pick_start( std::int32_t take_over );
		void longer_lead_in( );
		void retry( );

		Client*    m_client{ };
		Ui*        m_ui{ };
		ui_model_t m_model{ invalid_model };

		setting_id_t m_start_setting{ invalid_setting };

		// the chamber shown.
		const char* m_map{ };
		const char* m_refusal{ };
		robot_t     m_player{ robot_t::none };
		bool        m_partner{ };

		// its run.
		const char*   m_problem{ };
		std::uint32_t m_revision{ };

		// bound values.
		bool             m_offered{ };
		bool             m_chosen{ };
		bool             m_ready{ };           // the run can be taken over
		bool             m_known{ };           // its runners are known
		char             m_runners[ 160 ]{ };  // "a & b (WR)"
		bool             m_timed{ };
		char             m_time[ 16 ]{ };
		std::int32_t     m_state{ };  // how far its demo got: a ghost::demo_state_t
		char             m_demo[ 64 ]{ };
		TakeoverTimeline m_timeline;
		NumberRow        m_lead_in;
	};
}
