#pragma once

#include "events.h"
#include "file_picker.h"
#include "sar_apply.h"
#include "sar_files.h"
#include "sar_plan.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

// the SAR setup import's review: the cfg files found, then every change before it happens, each with a switch;
// nothing changes until Apply. one search over every section, sections and file trees fold, and the keyboard
// works. everything on the game thread; the file picker runs on its own and is polled on frames.
namespace p2sr::sar_import {
	// the review's sections, in the order they show.
	enum class section_t : std::int32_t {
		files,
		binds,
		settings,
		actions,
		triggers,
		places,
		skipped,
	};

	inline constexpr std::size_t section_count{ 7 };

	inline constexpr const char* middle_dot{ " \xC2\xB7 " };

	// "3 key binds"; "1 key bind".
	inline std::string count_text( std::size_t count, const char* one, const char* many ) {
		return std::to_string( count ) + " " + ( count == 1 ? one : many );
	}

	// one line of a section, as RML binds it. The texts are RML, the
	// search's matches marked.
	struct review_line_t {
		std::int32_t m_index{ };
		std::int32_t m_section{ };
		std::int32_t m_depth{ };   // a file's depth in the exec tree
		bool         m_on{ };      // its switch, or the one it follows
		bool         m_switch{ };  // it has a switch

		// that switch is another's: a file under the one that runs it, a key whose custom action is left out
		bool m_follows{ };
		bool m_branch{ };  // a file that runs others: it folds
		bool m_open{ };
		bool m_shown{ };  // it matches the search, or holds a match, and its tree is open
		bool m_focused{ };
		char m_title[ 192 ]{ };
		char m_main[ 384 ]{ };
		char m_sub[ 384 ]{ };
		char m_where[ 128 ]{ };   // "binds.cfg:12"
		char m_source[ 192 ]{ };  // that cfg line, for the tip
		char m_folded[ 32 ]{ };   // "3 files": what a closed file holds
	};

	// a section's heading, as RML binds it.
	struct review_section_t {
		std::int32_t m_index{ };
		bool         m_open{ };
		bool         m_matched{ };  // the search finds something in it
		bool         m_focused{ };
		char         m_count[ 32 ]{ };  // "12", "3 of 12" while searching
	};

	struct import_sources_t {
		Ui*     m_ui{ };
		Events* m_events{ };  // null: the picker isn't polled

		// the game's cfg folder, and the files in it (find_cfg_files).
		std::string ( *m_folder )( void* context ){ };
		std::vector< cfg_file_t > ( *m_find )( void* context ){ };

		// the plan for the chosen files (plan_setup with the client's rows).
		plan_t ( *m_plan )( void* context, const std::vector< cfg_file_t >& files ){ };

		// apply_plan with the client's targets; null: Apply does nothing.
		bool ( *m_apply )( void* context, const plan_t& plan, applied_t& result, std::string& error ){ };

		// the system's file picker can be shown (false in ui_sandbox captures).
		bool  m_can_pick{ true };
		void* m_context{ };
	};

	class SarImportScreen {
	public:
		static constexpr const char* screen_id  = "sar_import";
		static constexpr const char* model_name = "sar_import";
		static constexpr const char* document   = "screens/sar_import/sar_import.rml";

		// the most lines a section shows; the rest are counted in its last line.
		static constexpr std::size_t max_lines{ 256 };
		static constexpr std::size_t max_query{ 64 };

		SarImportScreen( ) = default;
		~SarImportScreen( );
		SarImportScreen( const SarImportScreen& )            = delete;
		SarImportScreen& operator=( const SarImportScreen& ) = delete;

		bool install( const import_sources_t& sources );
		void remove( );

		// finds the files, plans and shows the review.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// a file's checkbox; the plan is made again.
		void toggle_file( std::int32_t index );

		// a file the player picked, as the picker hands it back.
		void add_file( const std::string& path );

		// opens the system's file picker.
		void pick( );

		// applies the chosen lines and closes; false when nothing was applied.
		bool apply( );

		// a line's switch: a file's, or one change left out or back in.
		void toggle_line( section_t section, std::int32_t index );

		// a section folds or opens; so does a file that runs others.
		void fold_section( section_t section );
		void fold_line( section_t section, std::int32_t index );

		// the search over every section; empty shows everything again.
		void search( const char* query );

		const plan_t& plan( ) const noexcept {
			return m_plan;
		}

		// the plan Apply takes: without the lines left out.
		plan_t chosen( ) const {
			return chosen_plan( m_plan, m_left_out );
		}

		const review_section_t& section( section_t section ) const noexcept {
			return m_sections[ static_cast< std::size_t >( section ) ];
		}

		// a section's lines as they are bound; null past its count.
		const review_line_t* line( section_t section, std::size_t index ) const noexcept;

		// lines in a section, and those the search finds.
		std::size_t total( section_t section ) const noexcept;
		std::size_t matches( section_t section ) const noexcept;

		// keyboard: arrows move, Space switches or folds, Enter applies,
		// Escape empties the search, then closes.
		void key( std::int32_t key );

		// a key in the search field: its own, but for Up and Down.
		void search_key( std::int32_t key );

	private:
		// a line of a section before it is bound: its plain texts, for the
		// search, and how it hangs together with the others.
		struct entry_t {
			std::string  m_title;
			std::string  m_main;
			std::string  m_sub;
			std::string  m_where;
			std::string  m_source;
			std::string  m_id;            // line_id; empty: no switch of its own
			std::int32_t m_parent{ -1 };  // a file: the one that runs it
			std::int32_t m_action{ -1 };  // a key: the custom action it starts
			std::int32_t m_depth{ };
			std::size_t  m_below{ };        // a file: the files under it
			bool         m_match{ true };   // the search finds it
			bool         m_inside{ true };  // it, or a file under it, matches
		};

		// the rows live on the heap, sized once at install, so the screen
		// adds little to the client and the bound rows never move.
		struct list_t {
			std::vector< review_line_t > m_lines;
			std::size_t                  m_count{ };
		};

		bool bind_model( );
		void bind_lines( model_binder_t& bind, const char* name, list_t& lines, std::size_t size );
		void bind_events( model_binder_t& bind );

		void replan( );
		void run_search( );

		std::vector< entry_t >& entries( section_t section ) {
			return m_entries[ static_cast< std::size_t >( section ) ];
		}

		// the plan as entries, a section at a time.
		class SourceLines;
		void make_entries( );
		void list_files( );
		void list_binds( SourceLines& lines );
		void list_settings( SourceLines& lines );
		void list_actions( SourceLines& lines );
		void list_triggers( );
		void list_places( SourceLines& lines );
		void list_skipped( SourceLines& lines );

		// the entries as bound rows.
		void publish( );
		void publish_section( std::size_t section, const std::string& query );
		void publish_line( std::size_t section, std::size_t index, const std::string& query );
		void publish_files( );
		void publish_summary( );

		bool searching( ) const noexcept {
			return m_query[ 0 ] != '\0';
		}

		bool section_open( std::size_t section ) const noexcept;
		bool file_open( std::size_t index ) const;
		bool folds( section_t section, std::int32_t line ) const noexcept;  // a file with others under it
		bool line_shown( std::size_t section, std::size_t index ) const;

		// the keyboard's place: a section's heading (line -1) or a shown line.
		struct place_t {
			std::int32_t m_section{ };
			std::int32_t m_line{ -1 };
		};

		std::vector< place_t > places( ) const;
		void                   move( std::int32_t step );
		void                   act( std::int32_t key );

		// the document's events that come with arguments.
		static bool event_section( const char* const* arguments, std::size_t count, section_t& section );
		static void toggle_line_event( void* context, const char* const* arguments, std::size_t count );
		static void fold_event( void* context, const char* const* arguments, std::size_t count );
		static void fold_line_event( void* context, const char* const* arguments, std::size_t count );
		static void search_event( void* context, const char* const* arguments, std::size_t count );

		static void on_frame( void* context, const frame_event_t& event );

		import_sources_t                         m_sources{ };
		ui_model_t                               m_model{ invalid_model };
		bool                                     m_installed{ };
		bool                                     m_open{ };
		std::vector< cfg_file_t >                m_files;
		plan_t                                   m_plan;
		std::shared_ptr< const os::file_pick_t > m_pick;

		std::array< std::vector< entry_t >, section_count > m_entries;
		std::set< std::string >                             m_left_out;  // line_id of each change switched off

		// what the player opened and folded, kept for the session; while
		// searching, a copy made at each new query that matches open.
		std::array< bool, section_count > m_section_open{ true, true, true, true, true, true, false };
		std::array< bool, section_count > m_search_section_open{ };
		std::map< std::string, bool >     m_file_open;  // by name; a file not in it is open at the top level only
		std::vector< bool >               m_search_file_open;
		place_t                           m_cursor{ };
		bool                              m_keyboard{ };      // a key moved: the cursor shows
		std::int32_t                      m_field_key{ -1 };  // the search field's key, which the screen leaves alone

		// bound to the document.
		std::array< list_t, section_count >           m_lists;
		std::array< review_section_t, section_count > m_sections{ };
		std::size_t                                   m_section_rows{ section_count };
		list_t                                        m_notes;
		bool                                          m_empty{ true };  // nothing would change
		bool                                          m_found{ true };  // the search finds something
		bool                                          m_can_pick{ };
		bool                                          m_picking{ };
		char                                          m_query[ max_query ]{ };
		char                                          m_summary[ 200 ]{ };
		char                                          m_problem[ 200 ]{ };  // why the last pick or apply failed
	};
}
