#pragma once

#include "settings/settings_screen.h"
#include "ui.h"
#include "viewsnaps.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the Viewsnaps page in Settings (docs/viewsnaps-plan.md, V7): the routes
// that hold on the map loaded first, then every other one. srconfigs'
// routes are read-only, with Copy to edit; the player's own open under their
// row with their name and steps, each step a row (from, to, kind, divider,
// hint) with its fields, Up, Down and Remove. Record snap from this view
// (Practice mode) adds a step to the open route: the first press keeps the
// view as the start, the second adds the step to the view now. The
// "viewsnaps" data model and screen (screens/settings/viewsnaps.rml). All
// calls on the game thread, when the page opens or the player acts there;
// never per frame.
namespace p2sr::viewsnaps {
	// one route as RML binds it.
	struct route_row_t {
		std::int32_t m_index;    // for the row's events
		bool         m_builtin;  // srconfigs': read-only
		bool         m_here;     // holds on the map loaded
		bool         m_open;     // its steps show under it
		char         m_name[ 64 ];
		char         m_where[ 96 ];    // "Challenge mode · Column Blocker · Hard"
		char         m_summary[ 96 ];  // "6 snaps · Arms here"
	};

	// one step of the open route.
	struct step_row_t {
		std::int32_t m_index;
		std::int32_t m_kind;    // snap_kind_t
		bool         m_angles;  // full, pitch only or yaw only: the angle fields show
		bool         m_first;
		bool         m_last;
		char         m_label[ 24 ];  // "Snap 1"
		char         m_kind_label[ 24 ];
		char         m_move[ 96 ];    // "From 89°, 45° to -12.5°, 90°"
		char         m_detail[ 96 ];  // "Divider 500 · at most 1° of pitch per count"
		char         m_hint[ 96 ];    // as the HUD shows it
		char         m_from_pitch[ 16 ];
		char         m_from_yaw[ 16 ];
		char         m_to_pitch[ 16 ];
		char         m_to_yaw[ 16 ];
		char         m_divider[ 12 ];  // empty: the Count divider row's
		char         m_hint_text[ 96 ];
	};

	struct page_sources_t {
		Ui*                       m_ui;
		settings::SettingsScreen* m_settings;  // the page joins its navigation and search; may be null
		Viewsnaps*                m_viewsnaps;
	};

	class ViewsnapsPage {
	public:
		static constexpr const char* page_id    = "viewsnaps";
		static constexpr const char* screen_id  = "viewsnaps";
		static constexpr const char* model_name = "viewsnaps";
		static constexpr const char* document   = "screens/settings/viewsnaps.rml";
		static constexpr const char* title      = "Viewsnaps";
		// the sub-sections: this map (0), every other route (1), how they work (2).
		static constexpr std::int32_t section_count{ 3 };
		static constexpr std::size_t  max_rows{ 160 };

		// a step's fields, as field( step, which, text ) names them.
		enum class field_t : std::int32_t {
			from_pitch,
			from_yaw,
			to_pitch,
			to_yaw,
			divider,
			hint
		};

		ViewsnapsPage( ) = default;
		~ViewsnapsPage( );
		ViewsnapsPage( const ViewsnapsPage& )            = delete;
		ViewsnapsPage& operator=( const ViewsnapsPage& ) = delete;

		// registers the screen and its model and adds the page to Settings;
		// false when the UI or Settings refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// the routes and where the player is, read again.
		void refresh( );

		// the list's buttons, by row.
		bool open_route( std::size_t row );  // again: closes it
		bool copy( std::size_t row );
		bool ask_delete( std::size_t row );  // a second press deletes
		void cancel_delete( );
		bool add( );  // a new route for the map loaded

		// the open route's editor (the player's own).
		bool rename( const char* name );
		bool field( std::size_t step, field_t which, const char* text );
		bool cycle_kind( std::size_t step );
		bool move_step( std::size_t step, int places );
		bool remove_step( std::size_t step );
		bool record( );

		bool open( );
		void close( );

		// a key on the page (ui_key): Escape closes a confirm, then the open
		// route, then the page; Page Up and Page Down go to the other
		// sub-section, then the pages around.
		void key( std::int32_t key );

		const route_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}
		std::size_t row_count( ) const noexcept {
			return m_count;
		}
		const step_row_t* steps( ) const noexcept {
			return m_steps.data( );
		}
		std::size_t step_count( ) const noexcept {
			return m_step_count;
		}
		const char* note( ) const noexcept {
			return m_note;
		}

	private:
		// where a row's route is: the player's (index into player_routes)
		// or srconfigs'.
		struct where_t {
			bool        m_builtin;
			std::size_t m_index;
		};

		void                publish( );
		void                set_open( bool builtin, std::int32_t index );  // the open route, which Record adds to
		void                publish_steps( const snap_route_t& route, bool editable );
		const snap_route_t* open_route_of( ) const noexcept;
		bool                edit( const snap_route_t& route );  // the open player route replaced
		std::int32_t        page_index( ) const noexcept;
		void                turn( std::int32_t direction );

		page_sources_t m_sources{ };
		ui_model_t     m_model{ invalid_model };
		bool           m_open_builtin{ };
		std::int32_t   m_open_index{ -1 };  // the open route; -1 for none

		// fixed tables, made at install and never resized, so the UI's
		// pointers to them stay valid.
		std::vector< route_row_t > m_rows;
		std::vector< where_t >     m_where;
		std::size_t                m_count{ };
		std::vector< step_row_t >  m_steps;
		std::size_t                m_step_count{ };

		// bound scalars.
		std::int32_t m_confirm{ -1 };  // the row asking to delete
		std::int32_t m_here_count{ };
		std::int32_t m_other_count{ };
		bool         m_editable{ };  // the open route is the player's
		bool         m_may_record{ };
		bool         m_recording{ };  // a start is kept
		bool         m_in_map{ };
		char         m_name[ 48 ]{ };
		char         m_status[ 64 ]{ };
		char         m_map[ 160 ]{ };     // what This map says with no route there
		char         m_record[ 160 ]{ };  // what Record snap from this view does next
		char         m_note[ 160 ]{ };    // why an edit was refused
	};
}
