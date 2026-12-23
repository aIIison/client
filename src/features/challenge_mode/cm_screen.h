#pragma once

#include "run/attempts.h"
#include "menus/chamber_backdrop.h"
#include "chamber_panel.h"
#include "cm_model.h"
#include "config.h"
#include "events.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"
#include "menus/screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the challenge mode browser, which the main menu's Challenge Mode opens:
// chapter pills, the chamber table, a search, the chapter's sum of PBs, and the
// selected chamber's panel (chamber_panel.h) with Play, Practice and Watch PB
// demo under it. What it does to the game goes through cm_actions_t. It is
// rebuilt only when the store, the boards or the chapter change; while it is
// closed no frame reaches it. Everything on the game thread.
namespace p2sr::cm {
	class CmScreen {
	public:
		static constexpr const char* screen_id = "challenge_mode";
		static constexpr const char* document  = "screens/challenge_mode/challenge_mode.rml";

		// the config setting that remembers the chamber the browser showed
		// last, so it opens there again; state, kept off the Settings screen
		// by its '.'. Continue's chamber is the one last played.
		static constexpr const char* browsed_setting = "cm.browsed_chamber";

		struct sources_t {
			Ui*                           m_ui;
			Store*                        m_store;     // may be null: an empty table
			Config*                       m_config;    // may be null: Play isn't remembered for Continue
			Events*                       m_events;    // may be null: no mode changes, and it never closes by itself
			const attempts::SessionStats* m_attempts;  // may be null: no session line
			cm_actions_t                  m_actions;
		};

		CmScreen( ) = default;
		~CmScreen( );
		CmScreen( const CmScreen& )            = delete;
		CmScreen& operator=( const CmScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// opens at the chamber Continue offers, when there is one.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the run badge in the corner: its text and level.
		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Up and Down pick the chamber, Left and Right the chapter,
		// Enter plays, P practises, W watches the PB demo, Escape goes back. the
		// panel's keys (ChamberPanel::key) come first. While the search has focus
		// only Up, Down, Enter and Escape act. key is RmlUi's key identifier;
		// shift whether Shift is held.
		void key( std::int32_t key, bool shift = false );

		void select_chapter( std::size_t chapter );
		void select_chamber( std::int32_t index );
		void search( const char* text );

		// the selected chamber's actions. Play switches to Run mode first
		// (m_run_mode); Practice to practice mode.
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
		bool bind_model( );
		void bind_events( model_binder_t& bind );

		// what the events with arguments of their own do.
		void chapter_event( std::int32_t chapter );
		void search_event( const char* const* arguments, std::size_t count );
		void searching_event( const char* const* arguments, std::size_t count );
		void key_event( const char* const* arguments, std::size_t count );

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
		void publish( );
		void notice( const char* text );
		void move_selection( std::int32_t step );
		void search_key( std::int32_t key );

		// another chapter or search than the table was built for.
		bool list_changed( ) const noexcept;
		void remember( const char* map );
		void remember_browsed( );
		bool partner_missing( const cm_map_t& map ) const;
		bool open_lobby( const cm_map_t& map, bool practice );

		board_source_t board( ) const noexcept {
			return { m_sources.m_actions.m_board, m_sources.m_actions.m_context, m_sources.m_actions.m_board_history };
		}

		void on_mode_changed( const mode_changed_event_t& event );
		void on_frame( const frame_event_t& event );

		// set_enabled( ): read by the frame handler.
		std::atomic_bool m_enabled{ true };

		sources_t    m_sources{ };
		ui_model_t   m_model{ invalid_model };
		bool         m_open{ };
		setting_id_t m_browsed{ invalid_setting };  // browsed_setting
		bool         m_installed{ };
		bool         m_searching{ };  // the search field has focus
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
		screen_badge_t                             m_badge;
		ChamberBackdrop                            m_backdrop;  // the selected chamber's picture
		ChamberPanel                               m_panel;     // the selected chamber's sidebar
	};
}
