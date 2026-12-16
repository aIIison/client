#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// the search at the top of Settings (#610): one query over the rows of every
// page (the client's list, Video, Audio, Controls and the rest), with
// the matches grouped by page, then by the sub-section they sit in. Pages
// hand their rows over through a search_source_t when a search runs, so
// nothing is run while nobody types. A key fills the same rows again in
// place, and only a row that changed fades in anew (#910). "Changed by place"
// (#1269) lists only the rows with values by place, with what they are,
// query or not. Portable and UI-free:
// SettingsScreen binds the results, the tests drive it directly. All calls
// on the game thread.
namespace p2sr::settings {
	// one row a page offers the search. the texts are the page's own and only
	// read during the add call.
	struct search_entry_t {
		const char*  m_label;
		const char*  m_description;    // its help text; may be null
		const char*  m_section;        // the sub-section it sits in, as the navigation names it; may be null
		const char*  m_keywords;       // more text that finds it (a variable's name); may be null
		std::int32_t m_section_index;  // that sub-section's place on its page
		std::int32_t m_item;           // the row on its page: a setting id, an option id
		const char*  m_places{ };      // its values by place, as its tag says them ("CM: 60 · +2"); null or empty for none
	};

	using search_add_fn_t = void ( * )( void* sink, const search_entry_t& entry );

	// a page's rows, for the search: m_entries calls add once per row, in the
	// page's order; m_show opens the page at that sub-section with the row
	// highlighted. null m_entries offers the page itself as its one row; null
	// m_show opens the page at its start.
	struct search_source_t {
		void ( *m_entries )( void* context, search_add_fn_t add, void* sink );
		bool ( *m_show )( void* context, std::int32_t section, std::int32_t item );
		void* m_context;
	};

	// one page in a search, in the navigation's order. m_page is the page's
	// index (SettingsScreen::show), -1 for the client's list.
	struct search_page_t {
		const char*     m_label;
		std::int32_t    m_page;
		search_source_t m_source;
	};

	// what a result row is: a page's heading, a sub-section's, a match, or
	// a row the list keeps for a later search that shows nothing now.
	enum class result_kind_t : std::int32_t {
		page,
		section,
		match,
		none,
	};

	// one result row as RML binds it (plain fields, fixed buffers).
	struct search_result_t {
		std::int32_t m_index;          // its place in the list, for result( index )
		std::int32_t m_kind;           // result_kind_t
		std::int32_t m_page;           // search_page_t::m_page
		std::int32_t m_section_index;  // search_entry_t's
		std::int32_t m_item;           // search_entry_t's
		char         m_label[ 64 ];
		char         m_description[ 192 ];
		bool         m_turned;  // flips when the row shows something else, so it fades in again
	};

	class SettingsSearch {
	public:
		// more than a screen shows; past it the player types more. Every
		// row is laid out again on each key, so this bounds what a key
		// costs (#910).
		static constexpr std::size_t max_results{ 32 };
		static constexpr std::size_t max_query{ 64 };

		// runs the query over the pages' rows: a row matches when every word
		// of it (split at spaces) is in its label, description, sub-section,
		// keywords or page label, without case. an empty query clears the
		// results. by_place keeps only the rows with values by place, shown
		// with them in place of their description, and lists them all for an
		// empty query. the pages' texts are copied; the array may go after.
		void run( const char* query, const search_page_t* pages, std::size_t page_count, bool by_place = false );

		// ends the search; the rows it kept show nothing.
		void clear( ) noexcept;

		const char* query( ) const noexcept {
			return m_query;
		}

		bool searching( ) const noexcept {
			return m_query[ 0 ] != '\0' || m_by_place;
		}

		// the search lists only the rows with values by place.
		bool by_place( ) const noexcept {
			return m_by_place;
		}

		const search_result_t* results( ) const noexcept {
			return m_results.data( );
		}

		// how many rows the results hold now; stable address.
		const std::size_t* result_count( ) const noexcept {
			return &m_count;
		}

		// the rows a list of the results keeps: the most a search has
		// filled, those past result_count of kind none. A list bound to
		// these only ever grows, so a key changes rows in place instead of
		// building and dropping elements.
		std::size_t rows( ) const noexcept {
			return m_rows;
		}

		// whether the last run or clear changed a row: a key that keeps the
		// same matches leaves the list as it is.
		bool changed( ) const noexcept {
			return m_changed;
		}

		// how many rows matched; past max_results some aren't listed.
		std::size_t matches( ) const noexcept {
			return m_matches;
		}

		bool truncated( ) const noexcept {
			return m_truncated;
		}

		// the first match, or the match at a result's index; null for none
		// (a heading, or out of range).
		const search_result_t* first_match( ) const noexcept;
		const search_result_t* match( std::size_t index ) const noexcept;

		// whether every word of query is in one of the texts (null ones are
		// skipped), without case; an empty query matches anything.
		static bool matches( const char* query, const char* const* texts, std::size_t text_count ) noexcept;

	private:
		// adds one row to the results, under its page's and section's headings.
		static void add( void* sink, const search_entry_t& entry );
		bool        push( result_kind_t kind, const char* label, const char* description, const search_entry_t* entry );
		// puts a row in place; it fades in again only if it changed.
		void put( std::size_t index, const search_result_t& row ) noexcept;
		// the count, matches, query and changed back to none; the rows stay.
		void reset( ) noexcept;
		// the kept rows from there on show nothing.
		void blank( std::size_t from ) noexcept;

		std::array< search_result_t, max_results > m_results{ };
		std::size_t                                m_count{ };
		std::size_t                                m_rows{ };
		bool                                       m_changed{ };
		std::size_t                                m_matches{ };
		bool                                       m_truncated{ };
		bool                                       m_by_place{ };
		char                                       m_query[ max_query ]{ };

		// while run( ) walks a page: which one, and the headings added so far.
		const search_page_t* m_page{ };
		bool                 m_page_heading{ };
		char                 m_section[ 64 ]{ };
	};
}
