#pragma once

#include "menus/chamber_backdrop.h"
#include "chamber_panel.h"
#include "cm_model.h"
#include "config.h"
#include "events.h"
#include "menus/screen.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the challenge mode browser behind the main menu's Challenge Mode: chapters, chambers, a search and the selected
// chamber's panel (chamber_panel.h). it is rebuilt only when the store, the boards or the chapter change. game thread
// only; closed, no frame reaches it.
namespace p2sr::cm {
	class CmScreen : public Screen< CmScreen > {
	public:
		static constexpr const char* screen_id = "challenge_mode";

		// the config setting that remembers the chamber the browser showed
		// last, so it opens there again; state, kept off the Settings screen
		// by its '.'. Continue's chamber is the one last played.
		static constexpr const char* browsed_setting = "cm.browsed_chamber";

		CmScreen( );
		~CmScreen( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		// opens at the chamber it showed last, else the one Continue offers. an open one follows what changed.
		bool open( );

		// keyboard: Up and Down pick the chamber, Left and Right the chapter, Enter plays, P opens Practice, W watches
		// the PB demo, Escape goes back. the panel's keys (ChamberPanel::key) come first. While the search has focus
		// only Up, Down, Enter and Escape act. key is RmlUi's key identifier; shift whether Shift is held.
		void key( std::int32_t key, bool shift = false );

		void select_chapter( std::size_t chapter );
		void select_chamber( std::int32_t index );
		void search( const char* text );

		// the selected chamber's actions. Play switches to Run mode first
		// and opens the coop lobby on a coop chamber without a partner; Practice
		// opens the Practice screen at it.
		bool play( );
		bool practice( );
		bool watch( );

		// p2sr_cm_play and a session's next chamber: select the map and
		// start it, open or not, in the mode the player is in.
		bool play_map( const char* map );

		// the same without selecting it: the main menu's Continue. the session comes back to the browser.
		bool play_chamber( const char* map );

		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

	private:
		void bind_values( model_binder_t& bind ) override;
		void bind_events( model_binder_t& bind );
		void prepare( bool again ) override;
		void select_start( );
		void frame( const frame_event_t& event ) override;
		void closing( ) override;

		// what the document's events call.
		void chapter_event( std::int32_t chapter );
		void focus_search( bool focused );  // while it has the focus, letters are its own

		// the table and summary when the store, chapter or search changed;
		// the panel and toggles always.
		void refresh( );
		void build_table( );
		void wait_for_boards( );
		void ask_ahead( );
		void hold( bool hold );
		void build_detail( );
		void notice( const char* text );
		void move_selection( std::int32_t step );
		void search_key( std::int32_t key );

		// another chapter or search than the table was built for.
		bool list_changed( ) const noexcept;
		void remember_browsed( );

		void on_mode_changed( const mode_changed_event_t& event );

		// what its buttons start (cm_screen_play.cpp).
		bool start_selected( );
		bool open_practice( const char* map );
		bool host_in_lobby( const char* map );
		bool open_lobby_at( const char* map, const char* );
		bool watch_pb( const char* map );
		bool partner_missing( const cm_map_t& map ) const;
		void remember( const char* map );

		setting_id_t m_browsed{ invalid_setting };  // browsed_setting
		bool         m_searching{ };                // the search field has focus
		bool         m_built{ };
		bool         m_waiting{ };  // bound: the chapter's times are still on their way, and show all at once

		// what the table was built from.
		std::uint32_t m_built_revision{ };
		std::uint32_t m_built_board_revision{ };
		std::size_t   m_built_chapter{ };
		char          m_built_search[ 48 ]{ };

		// bound values.
		std::array< chamber_row_t, max_rows >      m_rows{ };
		std::size_t                                m_row_count{ };
		std::array< chapter_tab_t, chapter_count > m_tabs{ };
		std::size_t                                m_single_player_count{ };
		std::size_t                                m_coop_count{ };
		summary_t                                  m_summary{ };
		std::size_t                                m_chapter{ };
		std::int32_t                               m_chapter_value{ };  // m_chapter for RML
		std::int32_t                               m_selected{ -1 };    // into cm_maps
		char                                       m_search[ 48 ]{ };
		char                                       m_subtitle[ 96 ]{ };
		bool                                       m_needs_partner{ };  // a coop chamber, and no partner
		ChamberBackdrop                            m_backdrop;          // the selected chamber's picture
		ChamberPanel                               m_panel;             // the selected chamber's sidebar
	};
}
