#pragma once

#include "config.h"
#include "dropdown.h"
#include "events.h"
#include "file_picker.h"
#include "livesplit_import/livesplit_match.h"
#include "store.h"
#include "ui.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// the LiveSplit import (#1244): the Settings row's Import button opens the
// system's file picker for a .lss file, which is read on a thread of its
// own; a review screen then shows how its segments go to the category's
// splits and lets the player change the category, chapter splits and any
// segment before Import writes it to the store (Store::import_splits, source
// "livesplit"). Importing a file for the same category again replaces the
// earlier import; the row's Undo, shown while there is an import, removes
// every LiveSplit import. The player's own runs are never changed. Everything on the game thread; the
// frame listener runs only while a pick or a read is pending.
namespace p2sr::livesplit_import {
	// the Settings row (a row of buttons in Settings > General > Import,
	// with the SAR setup's, #1246): Import, Undo.
	inline constexpr const char* row_setting{ "livesplit_import" };
	inline constexpr const char* row_section{ "Import" };
	// when the last import was made (unix seconds), "" after Undo: state,
	// so the '.' keeps it off the Settings screen.
	inline constexpr const char* imported_setting{ "livesplit_import.imported_at" };

	// the most segments a file may have: twice a full game's maps.
	inline constexpr std::size_t max_segments{ 128 };

	// one segment of the file on the review screen. id is the dropdown's
	// row id: the segment's index plus segment_id_base.
	struct segment_row_t {
		std::int32_t m_id;
		std::int32_t m_index;
		char         m_section[ 64 ];  // the section it opens, shown above it; empty for none
		char         m_name[ 64 ];     // without LiveSplit's subsplit marks
		char         m_pb[ 16 ];
		char         m_gold[ 16 ];
		char         m_value[ max_store_split_name ];  // the split it goes to, or "Skip"
		bool         m_skipped;
	};

	// the category's dropdown row.
	struct category_row_t {
		std::int32_t m_id;
		char         m_value[ 64 ];
	};

	class LivesplitImport {
	public:
		static constexpr const char* screen_id  = "livesplit_import";
		static constexpr const char* model_name = "livesplit_import";
		static constexpr const char* document   = "screens/livesplit_import/livesplit_import.rml";

		// the dropdown ids: the category's row, then one per segment.
		static constexpr std::int32_t category_id{ 0 };
		static constexpr std::int32_t segment_id_base{ 1 };

		using pick_fn_t = std::shared_ptr< const os::file_pick_t > ( * )( const char* title, const char* filter_label, const char* extension );

		struct sources_t {
			Ui*       m_ui;      // null: no screen (the tests); review( ) still fills the model
			Events*   m_events;  // the frames a pending pick or read is polled on
			Store*    m_store;
			Config*   m_config;  // the place of the Settings row; fullgame_start and the chapter setups
			pick_fn_t m_pick;    // null: os::pick_file
		};

		LivesplitImport( ) = default;
		~LivesplitImport( );
		LivesplitImport( const LivesplitImport& )            = delete;
		LivesplitImport& operator=( const LivesplitImport& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the row's buttons: action 0 picks a file, 1 undoes the import.
		static void row_action( void* context, std::int32_t action );

		// opens the file picker; false when one is already open or the
		// feature isn't installed.
		bool choose_file( );

		// removes every LiveSplit import from the store.
		void undo( );

		// there is an import to undo, and the row's note: "Imported " and
		// its date in local time; "" without one.
		bool imported( ) const noexcept {
			return m_imported_at > 0;
		}

		const char* imported_note( ) const noexcept {
			return m_imported_note;
		}

		// shows the review for a file read already (file_name is shown as
		// it is); false when the screen couldn't open.
		bool review( lss_run_t run, const char* file_name );

		// the review's changes. a category index into fullgame::categories;
		// a split index into the route, or skipped.
		bool set_category( std::size_t index );
		void set_chapters( bool chapters );
		bool set_split( std::size_t segment, std::int32_t split );

		// writes the import to the store and closes; false without a category.
		bool apply( );
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// the review as it stands, for the tests and ui_sandbox.
		const fullgame::category_t* category( ) const noexcept {
			return m_category;
		}

		bool chapters( ) const noexcept {
			return m_chapters;
		}

		const route_t& route( ) const noexcept {
			return m_route;
		}

		const std::vector< std::int32_t >& match( ) const noexcept {
			return m_match;
		}

		const import_plan_t& plan( ) const noexcept {
			return m_plan;
		}

		const char* warning( ) const noexcept {
			return m_warning;
		}

		// keyboard: Enter imports, Escape closes.
		void key( std::int32_t key );

	private:
		// a file being read on its own thread.
		struct read_job_t {
			std::string      m_path;
			lss_run_t        m_run;
			std::string      m_problem;
			bool             m_read{ };
			std::atomic_bool m_done{ };
		};

		static void on_frame( void* context, const frame_event_t& event );
		void        poll( );
		void        start_read( const std::string& path );
		void        rebuild( );
		void        publish( );
		void        store_key( char* out, std::size_t size ) const;
		void        set_imported( std::int64_t at );
		// the single player start the start setting picks; null for a
		// category without that choice.
		const fullgame::start_choice_t* start_choice( ) const;
		std::int32_t                    start_ticks( ) const;

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_installed{ };
		bool       m_open{ };
		bool       m_listening{ };

		setting_id_t m_imported_setting{ invalid_setting };
		std::int64_t m_imported_at{ };
		char         m_imported_note[ 48 ]{ };
		Dropdown     m_dropdown;

		std::shared_ptr< const os::file_pick_t > m_pick;
		std::shared_ptr< read_job_t >            m_read;

		// the review.
		lss_run_t                   m_run;
		const fullgame::category_t* m_category{ };
		bool                        m_chapters{ };
		route_t                     m_route;
		std::vector< std::int32_t > m_match;
		import_plan_t               m_plan;

		// bound.
		char                                      m_file[ 96 ]{ };
		char                                      m_source[ 160 ]{ };
		char                                      m_summary[ 160 ]{ };
		char                                      m_warning[ 256 ]{ };
		bool                                      m_can_import{ };
		bool                                      m_chapters_shown{ };
		std::array< category_row_t, 1 >           m_category_rows{ };
		std::size_t                               m_category_count{ 1 };
		std::array< segment_row_t, max_segments > m_rows{ };
		std::size_t                               m_row_count{ };
	};
}
