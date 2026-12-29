#pragma once

#include "run/attempts.h"
#include "menus/chamber_backdrop.h"
#include "chamber_panel.h"
#include "cm_model.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "menus/screen.h"
#include "store.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the challenge mode browser behind the main menu's Challenge Mode: chapters, chambers, a search and the selected
// chamber's panel (chamber_panel.h). it acts on the game through cm_actions_t and is rebuilt only when the store, the
// boards or the chapter change. game thread only; closed, no frame reaches it.
namespace p2sr::cm {
	class CmScreen : public Screen< CmScreen > {
	public:
		static constexpr const char* screen_id = "challenge_mode";

		// the config setting that remembers the chamber the browser showed
		// last, so it opens there again; state, kept off the Settings screen
		// by its '.'. Continue's chamber is the one last played.
		static constexpr const char* browsed_setting = "cm.browsed_chamber";

		struct sources_t {
			Store*                        m_store;     // may be null: an empty table
			Config*                       m_config;    // may be null: Play isn't remembered for Continue
			const attempts::SessionStats* m_attempts;  // may be null: no session line
			cm_actions_t                  m_actions;
		};

		CmScreen( );
		~CmScreen( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		bool install( const sources_t& sources );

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
		// (m_run_mode); Practice opens the Practice screen at it.
		bool play( );
		bool practice( );
		bool watch( );

		// the selected chamber's panel: its tabs, toggles and comparison.
		ChamberPanel& panel( ) noexcept {
			return m_panel;
		}

		// what it asks of the client; the pause menu's panel asks the same.
		const cm_actions_t& actions( ) const noexcept {
			return m_sources.m_actions;
		}

		// p2sr_cm_play and a session's next chamber: select the map and
		// start it, open or not, in the mode the player is in.
		bool play_map( const char* map );

		// the same without selecting it: the main menu's Continue. the session comes back to the browser.
		bool play_chamber( const char* map );

		std::size_t chapter( ) const noexcept {
			return m_chapter;
		}

		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		const chamber_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_row_count;
		}

		// the chapter's times are still on their way: its rows show without
		// them, then all at once.
		bool waiting( ) const noexcept {
			return m_waiting;
		}

		const summary_t& summary( ) const noexcept {
			return m_summary;
		}

		const detail_t& detail( ) const noexcept {
			return m_panel.detail( );
		}

		// the selected chamber is coop and no partner is there to play it.
		bool needs_partner( ) const noexcept {
			return m_needs_partner;
		}

		// how often the table was built: once per store revision, chapter
		// or search.
		std::uint32_t builds( ) const noexcept {
			return m_builds;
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

		// start the selected chamber in the mode the player is in.
		bool start_selected( );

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
		void remember( const char* map );
		void remember_browsed( );
		bool partner_missing( const cm_map_t& map ) const;
		bool open_lobby( const cm_map_t& map );

		board_source_t board( ) const noexcept {
			return { m_sources.m_actions.m_board, m_sources.m_actions.m_context, m_sources.m_actions.m_board_history };
		}

		void on_mode_changed( const mode_changed_event_t& event );

		// what it does with the client (cm_screen_client.cpp).
		cm_actions_t  client_actions( ) const;
		bool          open_practice( const char* map );
		void          hold_boards( bool hold );
		bool          host_in_lobby( const char* map );
		bool          open_lobby_at( const char* map, const char* );
		bool          watch_pb( const char* map );
		int           feature_switch( feature_t which, bool& available ) const;
		std::uint32_t boards_revision( ) const;
		void          read_board_panel( const char* map, boards::board_panel_t& panel );
		bool          compare_with_run( const char* map, std::int32_t row );

		sources_t    m_sources{ };
		setting_id_t m_browsed{ invalid_setting };  // browsed_setting
		bool         m_searching{ };                // the search field has focus
		bool         m_built{ };
		bool         m_waiting{ };  // bound

		// what the table was built from.
		std::uint32_t m_built_revision{ };
		std::uint32_t m_built_board_revision{ };
		std::size_t   m_built_chapter{ };
		char          m_built_search[ 48 ]{ };
		std::uint32_t m_builds{ };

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
		bool                                       m_can_watch{ };
		bool                                       m_needs_partner{ };  // a coop chamber, and no partner
		ChamberBackdrop                            m_backdrop;          // the selected chamber's picture
		ChamberPanel                               m_panel;             // the selected chamber's sidebar
	};
}
