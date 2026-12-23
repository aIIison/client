#pragma once

#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// a dropdown for choice rows: the row's value as a button that opens a list of its entries under it.
// The markup is the p2sr-dropdown template (theme/dropdown.rml), used in a data-for over rows named row that have an
// id and a value; this controller shares their data model. An open list takes the keys and the mouse (captured), and
// on a closed row's button Enter and Space open it, Left and Right step to the previous or next entry.
// Nothing runs while it is closed, and an open list changes only on input, without allocating. Game thread.
namespace p2sr {
	// one shown entry as RML binds it ({{ item.label }}).
	struct dropdown_item_t {
		std::int32_t m_index;        // its place in the whole list, for dropdown_pick( )
		bool         m_current;      // the value the row holds now
		bool         m_highlighted;  // where the keys are
		char         m_label[ 64 ];
	};

	class Dropdown {
	public:
		// entries in one list, and how many show at once; the rest scroll.
		// the Demos screen's map filter lists every map with a demo.
		static constexpr std::size_t max_items{ 128 };
		static constexpr std::size_t shown_items{ 8 };

		// no list open; row ids are never negative.
		static constexpr std::int32_t no_owner{ -1 };

		// what the page behind the rows does. owner is the row's id.
		struct source_t {
			// puts the row's entries in with add( ); false when the row has
			// no list right now (disabled, not a choice).
			bool ( *m_fill )( void* context, std::int32_t owner, Dropdown& dropdown );

			// applies an entry, the way the page applies any change.
			void ( *m_pick )( void* context, std::int32_t owner, std::size_t index );

			// moves a closed row to its previous (-1) or next (1) entry.
			void ( *m_step )( void* context, std::int32_t owner, std::int32_t direction );

			void* m_context;
		};

		Dropdown( )                            = default;
		Dropdown( const Dropdown& )            = delete;
		Dropdown& operator=( const Dropdown& ) = delete;

		// binds the list's values and events (all named dropdown_...) into the
		// data model of its rows, which must outlive this. false when the UI
		// refused any of it.
		bool bind( Ui& ui, ui_model_t model, const source_t& source );

		// without a UI (the tests): the same list, nothing shown.
		void set_source( const source_t& source ) noexcept {
			m_source = source;
		}

		// for m_fill: the next entry; current marks the row's value. false
		// once the list is full.
		bool add( const char* label, bool current = false ) noexcept;

		// opens the row's list (closing another one). false when the row has
		// none.
		bool open( std::int32_t owner );
		void close( );

		// a key on a closed row's button: Left and Right step it.
		void key( std::int32_t owner, std::int32_t key );

		// what the open list captures: a key (ui_key), a mouse button pressed
		// outside the list (closes it) or wheel notches. The arrows, page keys,
		// Home and End move, Enter or Space picks, Escape or Tab closes, and a
		// letter or digit jumps to the next entry that starts with it.
		void captured( std::int32_t key, std::int32_t button, std::int32_t wheel );

		// the mouse over an entry highlights it; a click picks it.
		void hover( std::size_t index );
		void pick( std::size_t index );

		bool showing( ) const noexcept {
			return m_owner != no_owner;
		}

		std::int32_t owner( ) const noexcept {
			return m_owner;
		}

		std::size_t count( ) const noexcept {
			return m_count;
		}

		std::size_t highlighted( ) const noexcept {
			return m_highlighted;
		}

		// the first entry shown; the list shows shown_items from there.
		std::size_t first( ) const noexcept {
			return m_first;
		}

		const char* label( std::size_t index ) const noexcept {
			return index < m_count ? m_labels[ index ].data( ) : "";
		}

		const dropdown_item_t* items( ) const noexcept {
			return m_items.data( );
		}

		const std::size_t* item_count( ) const noexcept {
			return &m_item_count;
		}

	private:
		// highlights an entry and scrolls it into view.
		void move_to( std::size_t index );
		void scroll_to( std::size_t first );

		// the next entry after the highlighted one, wrapping, whose label
		// starts with letter; the highlighted one when none does.
		std::size_t next_starting( char letter ) const noexcept;

		// fills what the list shows and tells the UI.
		void publish( );
		void show_entries( );
		void show_scrollbar( );

		// the template's events (bind).
		void key_event( const char* const* arguments, std::size_t count );
		void captured_event( const char* const* arguments, std::size_t count );
		void hover_event( std::int32_t index );
		void pick_event( std::int32_t index );

		// the page behind the rows, and the UI this is bound to.
		source_t   m_source{ };
		Ui*        m_ui{ };
		ui_model_t m_model{ invalid_model };

		// every entry of the open row.
		std::array< std::array< char, 64 >, max_items > m_labels{ };
		std::size_t                                     m_count{ };
		std::size_t                                     m_current{ };
		std::size_t                                     m_highlighted{ };
		std::size_t                                     m_first{ };

		// bound: the entries that show now.
		std::array< dropdown_item_t, shown_items > m_items{ };
		std::size_t                                m_item_count{ };

		// bound: the open row, and the scrollbar (percent of the list).
		std::int32_t m_owner{ no_owner };
		bool         m_scrolls{ };
		float        m_thumb_top{ };
		float        m_thumb_size{ };
	};
}
