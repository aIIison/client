#pragma once

#include "file_picker.h"
#include "menus/screen.h"
#include "sar_apply.h"
#include "sar_files.h"
#include "sar_plan.h"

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

	// one line of a section, or a row of the list as RML binds it: a line, a section's heading or a note under one.
	// The texts are RML, the search's matches marked.
	struct review_line_t {
		std::int32_t m_row{ };   // its place in the list
		std::int32_t m_turn{ };  // counts up when another line takes the row's place, which fades it in
		bool         m_heading{ };
		bool         m_note{ };
		bool         m_matched{ };  // a heading: the search finds something in its section
		std::int32_t m_index{ };
		std::int32_t m_section{ };
		std::int32_t m_depth{ };   // a file's depth in the exec tree
		bool         m_on{ };      // its switch, or the one it follows
		bool         m_switch{ };  // it has a switch

		// that switch is another's: a file under the one that runs it, a key whose custom action is left out.
		bool m_follows{ };
		bool m_branch{ };  // a file that runs others: it folds
		bool m_open{ };
		bool m_shown{ };  // it matches the search, or holds a match, and its tree is open
		bool m_focused{ };
		char m_title[ 192 ]{ };
		char m_main[ 384 ]{ };
		char m_sub[ 384 ]{ };
		char m_where[ 128 ]{ };  // "binds.cfg:12"
		char m_count[ 32 ]{ };   // "3 files": what a closed file holds; a heading's lines, "12" or "3 / 12"
	};

	// a section's heading.
	struct review_section_t {
		bool m_open{ };
		bool m_matched{ };  // the search finds something in it
		bool m_focused{ };
		char m_count[ 32 ]{ };  // "12", "3 / 12" while searching
	};

	struct import_sources_t {
		// the game's cfg folder, and the files in it (find_cfg_files).
		std::string ( *m_folder )( void* context ){ };
		std::vector< cfg_file_t > ( *m_find )( void* context ){ };

		// the plan for the chosen files (plan_setup with the client's rows), with the aliases no key runs or without.
		plan_t ( *m_plan )( void* context, const std::vector< cfg_file_t >& files, bool all_aliases ){ };

		// apply_plan with the client's targets; null: Apply does nothing.
		bool ( *m_apply )( void* context, const plan_t& plan, applied_t& result, std::string& error ){ };

		// the system's file picker can be shown (false in ui_sandbox captures).
		bool  m_can_pick{ true };
		void* m_context{ };
	};

	class SarImportScreen : public Screen< SarImportScreen > {
	public:
		// the rows bound at once, more than the list shows; the document lays out only these.
		static constexpr std::int32_t row_capacity{ 28 };
		static constexpr std::size_t  max_query{ 64 };

		SarImportScreen( );
		~SarImportScreen( ) override;

		void install( ) override;
		void remove( ) override;

		bool install( const import_sources_t& sources );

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

		// what can't come over, opened with the cursor on it.
		void show_skipped( );

		// the aliases to bring: those a key runs, or all of them. kept for the session.
		void pick_aliases( bool all );

		// the search over every section; empty shows everything again.
		void search( const char* query );

		const plan_t& plan( ) const noexcept {
			return m_plan;
		}

		// the plan Apply takes: without the lines left out.
		plan_t chosen( ) const {
			return chosen_plan( m_plan, m_left_out );
		}

		// the footer: what Apply would change, or why nothing would.
		const char* summary( ) const noexcept {
			return m_summary;
		}

		const review_section_t& section( section_t section ) const noexcept {
			return m_sections[ static_cast< std::size_t >( section ) ];
		}

		// a section's lines as the list shows them; null past its count.
		const review_line_t* line( section_t section, std::size_t index ) const noexcept;

		// the list's row, one in view or near it.
		const review_line_t& row( std::int32_t index ) const noexcept;

		std::int32_t rows( ) const noexcept {
			return m_row_total;
		}

		std::int32_t first_row( ) const noexcept {
			return m_first;
		}

		// the list's window moves, as scrolling asks for it.
		void scroll( std::int32_t first );

		// lines in a section, and those the search finds.
		std::size_t total( section_t section ) const noexcept;
		std::size_t matches( section_t section ) const noexcept;

		// keyboard: arrows move, Space switches or folds, Enter applies,
		// Escape empties the search, then closes.
		void key( std::int32_t key );

		// a key in the search field: its own, but for Up and Down.
		void search_key( std::int32_t key );

	private:
		// a line of a section as it comes from the plan (sar_import_entries.cpp): its plain texts, for the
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

		// a row of the list: a section's heading, one of its shown lines or a note of the plan's under the heading.
		struct place_t {
			std::int32_t m_section{ };
			std::int32_t m_line{ -1 };
			std::int32_t m_note{ -1 };
		};

		void bind_values( model_binder_t& bind ) override;
		void bind_events( model_binder_t& bind );

		void replan( );
		void run_search( );
		void open_to_matches( );

		std::vector< entry_t >& entries( section_t section ) {
			return m_entries[ static_cast< std::size_t >( section ) ];
		}

		// the plan as entries, a section at a time.
		class SourceLines;
		void make_entries( );
		void list_files( );
		void note_idle_files( );
		void list_binds( SourceLines& lines );
		void list_settings( SourceLines& lines );
		void list_actions( SourceLines& lines );
		void list_triggers( );
		void list_places( SourceLines& lines );
		void list_skipped( SourceLines& lines );

		// the entries as the list's rows (sar_import_rows.cpp).
		void publish_all( );
		void publish_section( std::size_t section, const std::string& query );
		void publish_line( std::size_t section, std::size_t index, const std::string& query );
		void publish_files( );
		void publish_summary( );

		void          list_rows( );
		void          write_rows( );
		void          write_about( );
		review_line_t row_at( const place_t& place ) const;
		std::string   row_name( const place_t& place ) const;

		// the list scrolls as far as shows a row.
		void show_row( std::int32_t row );

		static std::string why_nothing( const line_counts_t& counts );
		std::string        nothing_text( ) const;

		bool searching( ) const noexcept {
			return m_query[ 0 ] != '\0';
		}

		bool section_open( std::size_t section ) const noexcept;
		bool file_open( std::size_t index ) const;
		bool folds( section_t section, std::int32_t line ) const noexcept;  // a file with others under it
		bool line_shown( std::size_t section, std::size_t index ) const;

		std::int32_t cursor_row( ) const noexcept;
		void         move( std::int32_t step );
		void         act( std::int32_t key );

		// a row clicked, its arrow clicked, the pointer on it.
		void press_row( std::int32_t row );
		void fold_row( std::int32_t row );
		void point( std::int32_t row );

		const place_t* place( std::int32_t row ) const noexcept;

		// finds the files, plans and shows the review.
		void prepare( bool again ) override;
		void frame( const frame_event_t& event ) override;
		void closing( ) override;

		// its row in Settings (sar_import_screen_client.cpp).
		bool add_settings_row( );
		void row_action( std::int32_t action );  // 0 opens the review, 1 undoes the import

		import_sources_t          m_sources{ };
		std::vector< cfg_file_t > m_files;
		plan_t                    m_plan;

		// shared with the picker's thread, which may still run once this is gone.
		std::shared_ptr< const os::file_pick_t > m_pick;

		std::array< std::vector< entry_t >, section_count > m_entries;
		std::set< std::string >                             m_left_out;  // line_id of each change switched off

		// what the player opened and folded, kept for the session; while
		// searching, a copy made at each new query that matches open.
		std::array< bool, section_count > m_section_open{ true, true, true, true, true, true, false };
		std::array< bool, section_count > m_search_section_open{ };
		std::map< std::string, bool >     m_file_open;  // by name; a file not in it is open at the top level only
		std::vector< bool >               m_search_file_open;
		place_t                           m_cursor{ };        // the keyboard's place
		bool                              m_keyboard{ };      // a key moved: the cursor shows
		std::int32_t                      m_field_key{ -1 };  // the search field's key, which the screen leaves alone

		// the sections' lines, and the rows the open ones make.
		std::array< std::vector< review_line_t >, section_count > m_lists;
		std::array< review_section_t, section_count >             m_sections{ };
		std::vector< place_t >                                    m_places;
		std::array< std::string, row_capacity >                   m_row_names;        // what each bound row shows
		std::int32_t                                              m_about_row{ -1 };  // the row About is about

		// bound to the document: the rows from m_first on, each in its row_window_slot.
		std::vector< review_line_t > m_rows;
		std::size_t                  m_row_count{ };
		std::int32_t                 m_row_total{ };
		std::int32_t                 m_first{ };
		std::int32_t                 m_jump_row{ };  // a changed serial scrolls the list to this row
		std::int32_t                 m_serial{ };
		std::int32_t                 m_capacity{ row_capacity };
		bool                         m_empty{ true };  // nothing would change
		bool                         m_found{ true };  // the search finds something
		bool                         m_can_pick{ };
		bool                         m_picking{ };
		bool                         m_all_aliases{ };
		bool                         m_can_show_skipped{ };
		char                         m_query[ max_query ]{ };
		char                         m_nothing[ 80 ]{ };      // why the list is empty
		char                         m_about[ 640 ]{ };       // the whole text of the row under the pointer or the cursor
		char                         m_about_line[ 256 ]{ };  // the cfg line it comes from
		char                         m_summary[ 200 ]{ };
		char                         m_problem[ 200 ]{ };  // why the last pick or apply failed
	};
}
