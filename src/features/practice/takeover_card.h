#pragma once

#include "config.h"
#include "number_row.h"
#include "run/ghost.h"
#include "takeover_timeline.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>

// the Takeover block of the Practice screen's card (features/takeover): whether the picked chamber starts with a run
// that plays up to a point, and which point and lead-in. it binds itself into the screen's data model, and changes
// the same point and lead-in as the rows elsewhere. game thread only.
namespace p2sr::practice {
	// the run a takeover plays on a map, its WR, as the card shows it.
	struct takeover_run_t {
		ghost::demo_state_t m_demo;            // how far its demo got
		const char*         m_problem;         // why it can't be taken over yet; null when it can
		std::int32_t        m_ticks;           // its time; no_time while unknown
		char                m_runners[ 160 ];  // "a & b (WR)"; empty while unknown

		// the run from start to end, and the moment the player takes over at; only without a problem.
		const takeover::run_timeline_t* m_timeline;
		std::int32_t                    m_point;
	};

	// what the block asks of the client. all of it or, with m_offered null or false, nothing.
	struct takeover_actions_t {
		bool ( *m_offered )( void* context );

		// the run on a map, for the player's robot there, beside a recorded partner or not. asking has it read, until
		// another is asked for or the block looks away.
		void ( *m_run )( void* context, const char* map, robot_t player, bool partner, takeover_run_t& run );
		void ( *m_look_away )( void* context );

		// the player takes over at this moment of it, in ticks; 0 for the one they press the key at.
		void ( *m_pick )( void* context, std::int32_t ticks );

		// moves when the run, its demo or its points may have changed.
		std::uint32_t ( *m_revision )( void* context );

		// the map that was just started is taken over; false when it can't be.
		bool ( *m_start )( void* context );

		// downloads the demo again after a failed download.
		void ( *m_retry )( void* context );
	};

	// how the block says a run's demo is doing.
	const char* takeover_demo_text( const takeover_run_t& run ) noexcept;

	class TakeoverCard {
	public:
		// the start choice: with a takeover while on.
		static constexpr const char* start_setting{ "practice.take_over" };

		// the lead-in's row in the document's events, which the screen passes on.
		static constexpr std::int32_t lead_in_row{ 0 };

		struct sources_t {
			Ui*                m_ui;
			Config*            m_config;  // may be null: the choices aren't remembered
			takeover_actions_t m_actions;
			void*              m_context;
		};

		TakeoverCard( )                                = default;
		TakeoverCard( const TakeoverCard& )            = delete;
		TakeoverCard& operator=( const TakeoverCard& ) = delete;

		void install( const sources_t& sources );
		bool bind( ui_model_t model );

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

		const takeover_run_t& run( ) const noexcept {
			return m_run;
		}

		const TakeoverTimeline& timeline( ) const noexcept {
			return m_timeline;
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

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };

		setting_id_t m_start_setting{ invalid_setting };

		// the chamber shown.
		const char* m_map{ };
		const char* m_refusal{ };
		robot_t     m_player{ robot_t::none };
		bool        m_partner{ };

		// bound values.
		bool             m_offered{ };
		bool             m_chosen{ };
		bool             m_ready{ };  // the run can be taken over
		bool             m_known{ };  // its runners are known
		bool             m_timed{ };
		std::int32_t     m_state{ };  // m_run.m_demo
		takeover_run_t   m_run{ };
		char             m_time[ 16 ]{ };
		char             m_demo[ 64 ]{ };
		TakeoverTimeline m_timeline;
		NumberRow        m_lead_in;
		std::uint32_t    m_revision{ };
	};
}
