#pragma once

#include "attempts/attempts.h"
#include "boards/board_panel.h"
#include "chamber_backdrop.h"
#include "cm_model.h"
#include "config.h"
#include "dropdown.h"
#include "events.h"
#include "feature_table.h"
#include "store.h"
#include "ui.h"
#include "screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the challenge mode browser (docs/mockups/challengemode.png): the main
// menu's Challenge Mode entry opens it over the menu. Chapter pills (single
// player, then coop), the chamber table, a search, the chapter's sum of PBs
// and the selected chamber's panel with its history bars, its PB history
// (the boards' and the local PBs), three toggles and
// Play, Practice and Watch PB demo. What it does to the game goes through
// cm_actions_t, which the client provides. It is built when it opens and
// rebuilt only when the store or the chapter changes; while it is closed no
// frame reaches it. Everything on the game thread.
namespace p2sr::cm {
	// what the browser asks of the client. any may be null.
	struct cm_actions_t {
		// start the chamber in challenge mode, as the menu's Continue does.
		bool ( *m_play )( void* context, const char* map );
		// switch to practice mode, then start it the same way.
		bool ( *m_practice )( void* context, const char* map );
		// a coop session with a partner runs (coop_partner_ready); null never.
		// without one, Play and Practice on a coop chamber open the coop
		// lobby instead (m_coop_lobby), never single player (#168).
		bool ( *m_partner )( void* context );
		// play the chamber's PB demo; null hides the button.
		bool ( *m_watch )( void* context, const char* map );
		// WR and rank from the boards; null shows "—".
		bool ( *m_board )( void* context, const char* map, board_entry_t& entry );
		// a feature row's value and whether it installed; null shows the
		// toggles off.
		int ( *m_feature )( void* context, feature_t which, bool& available );
		// set a row (Client::set_feature); false when it can't be.
		bool ( *m_set_feature )( void* context, feature_t which, int value );
		// the chamber's board panel (boards::Boards::panel); null hides the
		// Board tab.
		void ( *m_board_panel )( void* context, const char* map, boards::board_panel_t& panel );
		// Watch and Watch video on a row of that panel, and stopping a
		// download; false when it can't.
		bool ( *m_watch_run )( void* context, const char* map, std::int32_t row );
		bool ( *m_watch_video )( void* context, const char* map, std::int32_t row );
		void ( *m_cancel_download )( void* context );
		// Compare against this run on a row of that panel (#304): the
		// timer's splits compare against that run from now on; false when
		// it can't. null hides the button.
		bool ( *m_compare_run )( void* context, const char* map, std::int32_t row );
		// bumped when the boards' answers changed, so the table and panel
		// are built again; null never rebuilds for the boards.
		std::uint32_t ( *m_board_revision )( void* context );
		// the player's board PBs of a chamber, newest first, for the PB
		// history (boards::Boards::history); null lists the local ones only.
		std::size_t ( *m_board_history )( void* context, const char* map, pb_record_t* records, std::size_t capacity );
		// a coop chamber without a partner: open the coop lobby (#143) on it
		// to invite one, after switching to practice mode for practice.
		// false or null: the browser only says a partner is needed.
		bool ( *m_coop_lobby )( void* context, const char* map, bool practice );
		void* m_context;
	};

	// the panel's choice row (a dropdown): what the timer's splits compare
	// against, the timer's timer_compare setting.
	struct choice_row_t {
		std::int32_t m_id;           // the setting
		char         m_value[ 64 ];  // its current entry's label
	};

	// the panel's toggles, in the order the document shows them.
	enum class toggle_t : std::int32_t {
		pb_ghost,
		auto_restart,
		record_demo,
		count
	};

	class CmScreen {
	public:
		static constexpr const char* screen_id = "challenge_mode";
		static constexpr const char* document  = "screens/challenge_mode/challenge_mode.rml";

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

		// the tag in the corner: the run badge's text and whether it says legal.
		void set_badge( const char* text, bool legal );

		// keyboard: Up/Down the chamber, Left/Right the chapter, Enter plays,
		// G toggles the PB ghost, B switches between the chamber's runs and
		// its board, Escape stops a download or goes back to the menu. While
		// the search has focus only Up/Down, Enter and Escape act. key is
		// RmlUi's key identifier.
		void key( std::int32_t key );

		void select_chapter( std::size_t chapter );
		void select_chamber( std::int32_t index );
		void search( const char* text );

		// the selected chamber's actions.
		bool play( );
		bool practice( );
		bool watch( );
		void toggle( toggle_t which );

		// the panel's tabs: the chamber's own runs, its PB history, or its
		// board. showing one hides the other; false for both is the runs.
		void show_board( bool board );
		void show_history( bool history );
		bool watch_run( std::int32_t row );
		bool watch_video( std::int32_t row );
		bool compare_run( std::int32_t row );

		bool board_shown( ) const noexcept {
			return m_board_tab;
		}

		bool history_shown( ) const noexcept {
			return m_history_tab;
		}

		const boards::board_panel_t& board_panel( ) const noexcept {
			return m_panel;
		}

		// p2sr_cm_play: select the map and play it, open or not.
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

		const summary_t& summary( ) const noexcept {
			return m_summary;
		}

		const detail_t& detail( ) const noexcept {
			return m_detail;
		}

		// the selected chamber is coop and no partner is there to play it.
		bool needs_partner( ) const noexcept {
			return m_needs_partner;
		}

		bool toggle_value( toggle_t which ) const noexcept {
			return m_toggles[ static_cast< std::size_t >( which ) ];
		}

		// "Compare against": the timer's comparison setting as the panel's
		// dropdown shows it; "" without the setting (no config, no timer).
		const char* comparison_text( ) const noexcept {
			return m_compare_count ? m_compare.m_value : "";
		}

		// picks the comparison's entry (in the setting's order), as the
		// dropdown does; false without the setting or for a bad index.
		bool choose_comparison( std::size_t index );

		// the panel's dropdown; its owner is the setting.
		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

		// how often the table was built: once per store revision, chapter
		// or search.
		std::uint32_t builds( ) const noexcept {
			return m_builds;
		}

	private:
		// the table and summary when the store, chapter or search changed;
		// the panel and toggles always.
		void          refresh( );
		void          build_table( );
		void          build_detail( );
		void          build_panel( );
		std::uint32_t board_revision( ) const;
		void          read_toggles( );
		void          read_comparison( );
		void          publish( );

		// the comparison setting's info and id; null without it.
		const setting_info_t* comparison_setting( setting_id_t& setting ) const;
		void                  notice( const char* text );
		void                  move_selection( std::int32_t step );
		void                  remember( const char* map );
		bool                  partner_missing( const cm_map_t& map ) const;
		bool                  open_lobby( const cm_map_t& map, bool practice );

		board_source_t board( ) const noexcept {
			return { m_sources.m_actions.m_board, m_sources.m_actions.m_context, m_sources.m_actions.m_board_history };
		}

		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );

		// set_enabled( ): read by the frame handler.
		std::atomic_bool m_enabled{ true };

		sources_t     m_sources{ };
		ui_model_t    m_model{ invalid_model };
		bool          m_open{ };
		bool          m_installed{ };
		bool          m_practice_mode{ };
		bool          m_searching{ };  // the search field has focus
		bool          m_built{ };
		std::uint32_t m_built_revision{ };
		std::uint32_t m_built_board_revision{ };
		std::size_t   m_built_chapter{ };
		char          m_built_search[ 48 ]{ };
		std::uint32_t m_builds{ };

		// bound values.
		std::array< chamber_row_t, max_rows >                             m_rows{ };
		std::size_t                                                       m_row_count{ };
		std::array< chapter_tab_t, chapter_count >                        m_tabs{ };
		std::size_t                                                       m_single_player_count{ };
		std::size_t                                                       m_coop_count{ };
		summary_t                                                         m_summary{ };
		detail_t                                                          m_detail{ };
		std::size_t                                                       m_chapter{ };
		std::int32_t                                                      m_chapter_value{ };  // m_chapter for RML
		std::int32_t                                                      m_selected{ -1 };    // into cm_maps
		char                                                              m_search[ 48 ]{ };
		char                                                              m_subtitle[ 96 ]{ };
		std::array< bool, static_cast< std::size_t >( toggle_t::count ) > m_toggles{ };
		std::array< bool, static_cast< std::size_t >( toggle_t::count ) > m_toggles_available{ };
		bool                                                              m_can_watch{ };
		bool                                                              m_has_board{ };      // the Board tab shows
		bool                                                              m_can_compare{ };    // its rows have Compare
		bool                                                              m_needs_partner{ };  // a coop chamber, and no partner
		bool                                                              m_board_tab{ };
		bool                                                              m_history_tab{ };
		boards::board_panel_t                                             m_panel{ };
		choice_row_t                                                      m_compare{ };
		std::size_t                                                       m_compare_count{ };  // 1 while the setting exists
		Dropdown                                                          m_dropdown;
		screen_badge_t                                                    m_badge;
		ChamberBackdrop                                                   m_backdrop;  // the selected chamber's picture
	};
}
