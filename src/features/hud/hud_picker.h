#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the HUD editor's element picker (#585): every element the HUD has, the
// client's and mods', grouped by who adds it, with a search and a toggle
// each. It lists hundreds as a window of shown_rows rows that scrolls, so
// the document only ever holds those rows. Plain data and no UI, so the
// tests cover it; the editor binds its rows and fills it from the registry.
// Nothing runs per frame: it changes only on input.
namespace p2sr::hud {
	// the group of the client's own elements; a mod's are under its name.
	inline constexpr const char* client_source{ "P2SR Client" };

	// one element as the picker lists it.
	struct picker_entry_t {
		std::string m_source;   // the group: client_source or the mod's name
		std::string m_label;    // the element's label
		std::size_t m_element;  // its index in the registry
		bool        m_on;       // shown in the layout edited
	};

	// one shown row as the document binds it ({{ row.label }}): a group's
	// heading or an element.
	struct picker_row_t {
		std::int32_t m_element;  // the element's index in the registry; -1 for a heading
		bool         m_heading;
		bool         m_on;
		char         m_label[ 48 ];
		char         m_count[ 24 ];  // a heading's elements on of all: "3 / 40"
	};

	class ElementPicker {
	public:
		// rows in view at once; the rest scroll.
		static constexpr std::size_t shown_rows{ 10 };

		// the elements to list, any order: grouped by source, the client's
		// first and then the mods' by name, each group by label. the search
		// stays, the list scrolls back to the top.
		void set_entries( std::vector< picker_entry_t > entries );

		// an element shown or hidden in the layout edited; false for an
		// element it doesn't list or that was already so. the rows in view
		// show it at once.
		bool set_on( std::size_t element, bool on );

		// lists only the elements whose label or group has the text in it,
		// ignoring case, under their groups' headings; "" lists every one.
		// back to the top of the list.
		void set_query( const char* query );

		const char* query( ) const noexcept {
			return m_query.c_str( );
		}

		// moves the window by rows (the wheel: negative up), or to a first
		// row, kept inside the list.
		void scroll( std::int32_t rows );
		void scroll_to( std::size_t first );

		// every row the search leaves (headings included), and the first in view.
		std::size_t line_count( ) const noexcept {
			return m_lines.size( );
		}

		std::size_t first( ) const noexcept {
			return m_first;
		}

		// the search matched nothing (and there is something to search).
		bool empty( ) const noexcept {
			return m_lines.empty( );
		}

		// elements listed, and those on, whatever the search.
		std::size_t count( ) const noexcept {
			return m_entries.size( );
		}

		std::size_t on_count( ) const noexcept {
			return m_on_count;
		}

		// the rows in view, from first( ).
		const picker_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		const std::size_t* row_count( ) const noexcept {
			return &m_row_count;
		}

		// the scrollbar: whether the list is longer than the window, and the
		// thumb's top and height in percent of the list.
		bool scrolls( ) const noexcept {
			return m_lines.size( ) > shown_rows;
		}

		float thumb_top( ) const noexcept {
			return m_thumb_top;
		}

		float thumb_size( ) const noexcept {
			return m_thumb_size;
		}

	private:
		// one group: its entries are m_entries[ m_first, m_first + m_count ).
		struct group_t {
			std::size_t m_first;
			std::size_t m_count;
			std::size_t m_on;
		};

		// a row the search leaves: a group's heading or an entry.
		struct line_t {
			std::size_t m_index;  // into m_groups for a heading, else into m_entries
			bool        m_heading;
		};

		void filter( );
		void fill( );

		std::vector< picker_entry_t > m_entries;
		std::vector< group_t >        m_groups;
		std::vector< std::size_t >    m_group_of;  // by entry
		std::vector< std::size_t >    m_position;  // by element: its entry, or m_entries.size( ) for none
		std::vector< line_t >         m_lines;
		std::string                   m_query;
		std::size_t                   m_first{ };
		std::size_t                   m_on_count{ };

		std::array< picker_row_t, shown_rows > m_rows{ };
		std::size_t                            m_row_count{ };
		float                                  m_thumb_top{ };
		float                                  m_thumb_size{ 100.0f };
	};
}
