#pragma once

#include "config.h"
#include "elements/dropdown.h"
#include "run/comparison.h"
#include "run/ghost.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>

// the Takeover block of the Practice screen's card (features/takeover): whether the picked chamber starts with a run
// that plays up to a point, and which run, point and lead-in. it binds itself into the screen's data model, and changes
// the same settings as the rows elsewhere. game thread only.
namespace p2sr::practice {
	// the run a takeover plays on a map, as the card shows it.
	struct takeover_run_t {
		timer::comparison_t m_comparison;      // the PB, the WR or the run picked on the board
		bool                m_pb_offered;      // false: the PB can't be played there
		bool                m_pick_offered;    // false: none is picked on the map's board
		ghost::demo_state_t m_demo;            // how far its demo got
		const char*         m_problem;         // why it can't be taken over yet; null when it can
		std::int32_t        m_ticks;           // its time; no_time while unknown
		char                m_runners[ 160 ];  // "a & b (WR)"; empty while unknown
	};

	// what the block asks of the client. all of it or, with m_offered null or false, nothing.
	struct takeover_actions_t {
		bool ( *m_offered )( void* context );

		// the run on a map, beside a recorded partner or not. asking has it read, until another map is asked for or
		// the block looks away.
		void ( *m_run )( void* context, const char* map, bool partner, takeover_run_t& run );
		void ( *m_look_away )( void* context );

		// moves when the run, its demo or its points may have changed.
		std::uint32_t ( *m_revision )( void* context );

		// another run to compare with.
		void ( *m_compare )( void* context, timer::comparison_t comparison );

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

		struct sources_t {
			Ui*                m_ui;
			Config*            m_config;  // may be null: the choices aren't remembered
			takeover_actions_t m_actions;
			void*              m_context;
		};

		// a row as the theme's number and dropdown templates bind it.
		struct row_t {
			std::int32_t m_id;
			char         m_value[ 64 ];
			float        m_number;
			float        m_minimum;
			float        m_maximum;
			float        m_along;  // the slider's knob, 0 to 1
			bool         m_slider;
			bool         m_locked;
		};

		TakeoverCard( )                                = default;
		TakeoverCard( const TakeoverCard& )            = delete;
		TakeoverCard& operator=( const TakeoverCard& ) = delete;

		void install( const sources_t& sources );
		bool bind( ui_model_t model );

		// the card shows this map, started so; null for none.
		void show( const char* map, bool challenge, bool partner );

		// nothing is asked for any more: the screen closed.
		void look_away( );

		// once a frame while open; true when what it shows changed.
		bool tick( );

		// its keys: T the start, R the run, Page Up and Page Down the point, L the lead-in, D a failed download again.
		// false for any other.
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

		const row_t& point( ) const noexcept {
			return m_point;
		}

		const row_t& lead_in( ) const noexcept {
			return m_lead_in;
		}

		void choose( bool take_over );
		void compare( timer::comparison_t comparison );
		void step_point( std::int32_t direction );
		void set_lead_in( double seconds );

	private:
		void bind_events( model_binder_t& bind );
		void refresh( );
		void build_run( );
		void build_rows( );
		void publish( );
		void toast( const char* text );

		// the point's row: its choices, and the one chosen among them (the player's own for one of another run).
		const setting_info_t* point_info( ) const noexcept;
		std::size_t           point_index( ) const noexcept;
		void                  pick_point( std::int32_t row, std::size_t index );
		void                  step_point_row( std::int32_t row, std::int32_t direction );
		bool                  fill_points( std::int32_t row, Dropdown& list );

		// what the document's controls do.
		void pick_start( std::int32_t take_over );
		void pick_run( std::int32_t comparison );
		void next_run( );
		void type_lead_in( std::int32_t row, const char* text );
		void press_lead_in( std::int32_t row, control_steps_t steps );
		void slide_lead_in( std::int32_t row, float place );
		void longer_lead_in( );
		void retry( );

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };

		setting_id_t m_start_setting{ invalid_setting };
		setting_id_t m_point_setting{ invalid_setting };
		setting_id_t m_lead_in_setting{ invalid_setting };

		// the chamber shown.
		const char* m_map{ };
		bool        m_partner{ };
		bool        m_challenge{ };

		// bound values.
		bool           m_offered{ };
		bool           m_chosen{ };
		bool           m_ready{ };  // the run can be taken over
		bool           m_known{ };  // its runners are known
		bool           m_timed{ };
		std::int32_t   m_comparison{ };
		std::int32_t   m_state{ };  // m_run.m_demo
		takeover_run_t m_run{ };
		char           m_time[ 16 ]{ };
		char           m_demo[ 64 ]{ };
		row_t          m_point{ };
		row_t          m_lead_in{ };
		std::size_t    m_row_count{ 1 };
		Dropdown       m_points;
		std::uint32_t  m_revision{ };
	};
}
