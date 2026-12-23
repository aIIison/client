#pragma once

#include "config.h"
#include "elements/dropdown.h"
#include "events.h"
#include "file_picker.h"
#include "import/livesplit_match.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// the LiveSplit import: the Settings row's Import button
// opens a review screen. Its files come from the system's file picker (one
// or more .lss files) or from LiveSplit's own recent splits list (its
// settings.cfg, in a folder the player shows once and the client then
// remembers; only read). Files are read on a thread of their own, each one
// a page of the review that shows how its segments go to its category's
// splits, what its history brings (every attempt with its resets, in
// sessions) and what can't come over; the player can change the category,
// chapter splits and any segment. Import builds every page's attempts on a
// thread of its own, with progress, and hands them to the store
// (Store::import_splits and import_attempts, source "livesplit"). Importing
// a category again replaces the earlier import; the row's Undo, shown while
// there is an import, removes every LiveSplit import. The player's own runs
// are never changed. The frame listener runs only while a pick, a read or an
// import is pending.
namespace p2sr::livesplit_import {
	// the Settings row (a row of buttons in Settings > General > Import,
	// with the SAR setup's): Import, Undo.
	inline constexpr const char* row_setting{ "livesplit_import" };
	inline constexpr const char* row_section{ "Import" };

	// when the last import was made (unix seconds), "" after Undo: state,
	// so the '.' keeps it off the Settings screen.
	inline constexpr const char* imported_setting{ "livesplit_import.imported_at" };

	// LiveSplit's folder, once the player showed its settings.cfg; state too.
	inline constexpr const char* folder_setting{ "livesplit_import.folder" };

	// the most files one review holds.
	inline constexpr std::size_t max_pages{ 12 };

	// what a segment that isn't in the route shows, and picks in its dropdown.
	inline constexpr const char* skip_label{ "Skip" };

	// "s" for a count other than one.
	inline const char* plural( std::uint32_t count ) noexcept {
		return count == 1 ? "" : "s";
	}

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

	// one file's tab, when there are several.
	struct page_row_t {
		std::int32_t m_index;
		char         m_name[ 64 ];
		bool         m_selected;
	};

	// one file of the review: what it holds and how it is imported.
	struct page_t {
		std::string                 m_name;  // shown
		std::string                 m_path;  // where it was read; "" for one handed over (the tests)
		lss_run_t                   m_run;
		const fullgame::category_t* m_category{ };
		bool                        m_chapters{ };
		bool                        m_betsrighter{ };  // the chapter setup its store key takes
		bool                        m_fly{ };
		route_t                     m_route;
		std::vector< std::int32_t > m_match;
		import_plan_t               m_plan;
		history_summary_t           m_history;
		char                        m_key[ max_store_category ]{ };  // the store's category
	};

	class LivesplitImport {
	public:
		static constexpr const char* screen_id  = "livesplit_import";
		static constexpr const char* model_name = "livesplit_import";
		static constexpr const char* document   = "screens/livesplit_import/livesplit_import.rml";

		// the dropdown ids: the category's row, then one per segment.
		static constexpr std::int32_t category_id{ 0 };
		static constexpr std::int32_t segment_id_base{ 1 };

		// os::pick_files for the splits files, os::pick_file for LiveSplit's settings.
		using pick_fn_t = std::shared_ptr< const os::file_pick_t > ( * )( const char* title, const char* filter_label,
		                                                                  const char* extension );

		struct sources_t {
			Ui*       m_ui;      // null: no screen (the tests); review( ) still fills the model
			Events*   m_events;  // the frames a pending pick or read is polled on
			Store*    m_store;
			Config*   m_config;  // the place of the Settings row; fullgame_start and the chapter setups
			pick_fn_t m_pick;    // null: the system's picker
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

		// the row's buttons: action 0 opens the review, 1 undoes the import.
		static void row_action( void* context, std::int32_t action );

		// opens the review: with LiveSplit's recent Portal 2 files when its
		// folder is known, else empty, offering to choose files or find
		// LiveSplit's. false when the screen couldn't open.
		bool open( );

		// opens the file picker for splits files; each becomes a page. false
		// when a pick, a read or an import is going or the feature isn't installed.
		bool choose_file( );

		// asks for LiveSplit's settings.cfg (its folder is remembered) and
		// adds the Portal 2 splits files it opened recently; with the folder
		// known, reads them at once. false as for choose_file.
		bool find_files( );

		// reads the recent splits of the LiveSplit folder at folder now (on
		// the read thread); false as for choose_file.
		bool read_recent( const std::string& folder );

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

		// adds a file read already as a page and shows it (file_name is
		// shown as it is; a page of the same path is replaced); false when
		// the screen couldn't open.
		bool review( lss_run_t run, const char* file_name, const char* path = "" );

		// the page shown; false for one that isn't there.
		bool set_page( std::size_t index );

		// takes the shown file out of the review.
		void remove_page( );

		std::size_t page_count( ) const noexcept {
			return m_pages.size( );
		}

		std::size_t page( ) const noexcept {
			return m_page;
		}

		// the shown page's changes. a category index into
		// fullgame::categories; a split index into the route, or skipped.
		bool set_category( std::size_t index );
		void set_chapters( bool chapters );
		bool set_split( std::size_t segment, std::int32_t split );

		// imports every page with a category: their attempts are built on
		// a thread of their own and the screen closes once the store has
		// them all; false without a page to import or while one is going.
		bool apply( );
		void close( );

		// an import is being built; its progress in whole percent.
		bool applying( ) const noexcept {
			return m_apply != nullptr;
		}

		// waits for the import being built and finishes it (the tests);
		// pending reads are left alone.
		void finish_apply( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// the shown page as it stands, for the tests and ui_sandbox.
		const fullgame::category_t* category( ) const noexcept {
			return m_pages.empty( ) ? nullptr : m_pages[ m_page ]->m_category;
		}

		bool chapters( ) const noexcept {
			return !m_pages.empty( ) && m_pages[ m_page ]->m_chapters;
		}

		const route_t& route( ) const noexcept {
			return m_pages.empty( ) ? m_empty.m_route : m_pages[ m_page ]->m_route;
		}

		const std::vector< std::int32_t >& match( ) const noexcept {
			return m_pages.empty( ) ? m_empty.m_match : m_pages[ m_page ]->m_match;
		}

		const import_plan_t& plan( ) const noexcept {
			return m_pages.empty( ) ? m_empty.m_plan : m_pages[ m_page ]->m_plan;
		}

		const char* warning( ) const noexcept {
			return m_warning;
		}

		const char* history_text( ) const noexcept {
			return m_history;
		}

		const char* skipped_text( ) const noexcept {
			return m_skipped;
		}

		// keyboard: Enter imports, Escape closes.
		void key( std::int32_t key );

	private:
		// one file read on the read thread.
		struct read_file_t {
			std::string m_path;
			lss_run_t   m_run;
			std::string m_problem;
			bool        m_read{ };
		};

		// files being read on a thread of their own: the paths given, or
		// the Portal 2 files of a LiveSplit folder's recent splits.
		struct read_job_t {
			std::vector< std::string > m_paths;
			std::string                m_folder;   // LiveSplit's folder: read its settings.cfg first
			std::string                m_problem;  // why the folder's list couldn't be read
			std::vector< read_file_t > m_files;
			std::atomic_bool           m_done{ };
		};

		// an import being built on a thread of its own.
		struct apply_job_t {
			std::vector< std::shared_ptr< page_t > > m_pages;  // the ones imported
			Store*                                   m_store{ };
			std::uint32_t                            m_attempts{ };  // brought, for the toast
			std::uint32_t                            m_sessions{ };
			std::atomic< std::uint32_t >             m_built{ };  // attempts built so far
			std::uint32_t                            m_total{ };
			std::atomic_bool                         m_done{ };
		};

		enum class pick_kind_t : std::uint8_t {
			splits,
			settings,
		};

		// install( )'s steps, and the dropdowns' callbacks.
		void        add_settings( Config& config );
		bool        bind_model( );
		static bool fill_dropdown( void* context, std::int32_t owner, Dropdown& dropdown );
		static void pick_dropdown( void* context, std::int32_t owner, std::size_t index );
		static void step_dropdown( void* context, std::int32_t owner, std::int32_t direction );

		static void on_frame( void* context, const frame_event_t& event );
		static void build( apply_job_t& job );
		void        listen( );
		void        poll( );
		void        start_read( std::shared_ptr< read_job_t > job );
		void        take_read( read_job_t& job );
		bool        busy( ) const noexcept;
		bool        show( );
		void        rebuild( page_t& page );
		void        publish( );
		void        publish_pages( );
		void        publish_page( const page_t& page );
		std::size_t publish_segments( const page_t& page );  // how many are skipped
		void        describe_file( const lss_run_t& run );
		void        describe_warning( const page_t& page );
		void        describe_summary( const page_t& page, std::size_t skipped_count );
		void        describe_history( const page_t& page );
		void        store_key( page_t& page ) const;
		void        set_imported( std::int64_t at );
		void        set_folder( const std::string& folder );

		// the single player start the start setting picks; null for a
		// category without that choice.
		const fullgame::start_choice_t* start_choice( const page_t& page ) const;
		std::int32_t                    start_ticks( const page_t& page ) const;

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
		pick_kind_t                              m_pick_kind{ };
		std::shared_ptr< read_job_t >            m_read;
		std::shared_ptr< apply_job_t >           m_apply;
		std::thread                              m_apply_thread;
		setting_id_t                             m_folder_setting{ invalid_setting };
		std::string                              m_folder;  // LiveSplit's, "" until the player showed it

		// the review: a page per file.
		std::vector< std::shared_ptr< page_t > > m_pages;
		std::size_t                              m_page{ };
		page_t                                   m_empty;  // what the getters give without a page

		// bound.
		char                                      m_file[ 96 ]{ };
		char                                      m_source[ 192 ]{ };
		char                                      m_summary[ 160 ]{ };
		char                                      m_history[ 192 ]{ };
		char                                      m_skipped[ 256 ]{ };
		char                                      m_warning[ 256 ]{ };
		char                                      m_progress_text[ 96 ]{ };
		char                                      m_import_label[ 32 ]{ };
		char                                      m_empty_note[ 160 ]{ };
		std::int32_t                              m_progress{ };
		bool                                      m_can_import{ };
		bool                                      m_chapters_shown{ };
		bool                                      m_empty_shown{ true };
		bool                                      m_busy_shown{ };
		bool                                      m_applying_shown{ };
		std::array< category_row_t, 1 >           m_category_rows{ };
		std::size_t                               m_category_count{ 1 };
		std::array< segment_row_t, max_segments > m_rows{ };
		std::size_t                               m_row_count{ };
		std::array< page_row_t, max_pages >       m_page_rows{ };
		std::size_t                               m_page_row_count{ };
	};
}
