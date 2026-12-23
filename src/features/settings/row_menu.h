#pragma once

#include "config.h"
#include "row_places.h"
#include "setting_binds.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// a Settings row's menu ("Key & conditions"): right-click a row, or
// Shift+Enter on it (SettingsScreen::key), for "By place" (the row's values
// in certain places: each one, and Add a place, which open the place
// editor, place_editor.h), or "Only in" (where a custom action acts), and
// "Bind" (a key that toggles the row or holds it on or off; for a number,
// toggles between two values or holds one of them). It looks like the
// theme's dropdown list: the open menu is a key capture (screen_input.h)
// where Up, Down, Home and End move, Enter or Space picks, Escape or Tab
// closes and a press outside closes. A condition picked keeps the menu open,
// ticked or not; Anywhere clears them. A place, or a bind kind, closes it and
// hands over to the editor or the page that takes the key. Bound
// into the settings model next to its rows:
//   menu_owner, menu_items, menu_hover( index ), menu_pick( index ),
//   menu_captured( key, button, wheel )
// The screen hands the row's presses to press( ).
// Nothing runs while it is closed. All calls on the game thread.
namespace p2sr::settings {
	// one entry as RML binds it ({{ item.label }}).
	struct row_menu_item_t {
		std::int32_t m_index;        // its place, for menu_pick( index )
		bool         m_heading;      // a group's title ("By place", "Bind"), not an entry
		bool         m_checked;      // a condition the row has; Anywhere without any
		bool         m_highlighted;  // where the keys are
		char         m_label[ 64 ];
	};

	class RowMenu {
	public:
		static constexpr std::size_t  max_items{ 28 };
		static constexpr std::int32_t no_owner{ -1 };

		// what the rows behind the menu do; setting is the row's id.
		struct source_t {
			// what the row's menu offers (row_offer bits in settings_model.h).
			std::uint32_t ( *m_offers )( void* context, setting_id_t setting );
			condition_t ( *m_condition )( void* context, setting_id_t setting );
			bool ( *m_set_condition )( void* context, setting_id_t setting, condition_t condition );

			// a row's exception at index as its menu lists it ("Challenge mode: 60"); false past the last.
			// null: none.
			bool ( *m_place )( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size );

			// one was picked (its index), or Add a place (-1): the place editor opens.
			void ( *m_edit_place )( void* context, setting_id_t setting, std::int32_t index );

			// a bind kind was picked: whatever takes its key opens.
			void ( *m_bind )( void* context, setting_id_t setting, bind_kind_t kind );

			// the row's bind of kind, when it has one: keys gets their names ("F5, F6"); false when it has
			// none. null: every bind is unbound.
			bool ( *m_bound )( void* context, setting_id_t setting, bind_kind_t kind, char* keys, std::size_t size );

			// removes the row's bind of kind; false when it had none. null: removal isn't offered.
			bool ( *m_unbind )( void* context, setting_id_t setting, bind_kind_t kind );

			void* m_context;
		};

		RowMenu( )                           = default;
		RowMenu( const RowMenu& )            = delete;
		RowMenu& operator=( const RowMenu& ) = delete;

		// binds the menu into the screen's data model, next to its rows. false when the UI refused any of
		// it. the model must outlive this binding.
		bool bind( Ui& ui, ui_model_t model );

		// what the rows do; before or after bind( ). without one no row has a menu.
		void set_source( const source_t& source ) noexcept {
			m_source = source;
		}

		// opens a row's menu (closing another one); false for a row without one.
		bool open( setting_id_t setting );
		void close( );

		// a mouse button went down on a row: the right one (1) opens its menu.
		void press( setting_id_t setting, std::int32_t button );

		// the mouse over an entry highlights it; a click picks it.
		void hover( std::size_t index );
		void pick( std::size_t index );

		// the open menu's key capture: a key (ui_key), a mouse button pressed outside it, or wheel notches.
		void captured( std::int32_t key, std::int32_t button, std::int32_t wheel );

		bool showing( ) const noexcept {
			return m_owner != no_owner;
		}

		std::int32_t owner( ) const noexcept {
			return m_owner;
		}

		const row_menu_item_t* items( ) const noexcept {
			return m_items.data( );
		}

		std::size_t count( ) const noexcept {
			return m_count;
		}

		std::size_t highlighted( ) const noexcept {
			return m_highlighted;
		}

	private:
		// what an entry does.
		enum class action_t : std::uint8_t {
			heading,
			anywhere,
			condition,
			place,
			add_place,
			bind,
			unbind,
			unbind_all,
		};

		struct entry_t {
			action_t     m_action;
			condition_t  m_bit;
			bind_kind_t  m_kind;
			std::int32_t m_place;  // a place's index
		};

		// the row's entries, as its offers and condition say now.
		void        fill( );
		void        add_places( );
		void        add_conditions( );
		void        add_binds( std::uint32_t offers );
		void        add( action_t action, const char* label, condition_t bit = only_in::anywhere,
		                 bind_kind_t kind = bind_kind_t::toggle, std::int32_t place = -1 );
		condition_t condition( ) const;
		bool        checked( const entry_t& entry, condition_t condition ) const noexcept;

		// what a picked entry does.
		void set_condition( condition_t condition, std::size_t index );
		void edit_place( std::int32_t place );
		void bind_key( bind_kind_t kind );
		void unbind( const bind_kind_t* kind );

		// the next entry that isn't a heading, from index in direction; index itself when there is none.
		std::size_t step( std::size_t index, std::int32_t direction ) const noexcept;

		void publish( );

		source_t   m_source{ };
		Ui*        m_ui{ };
		ui_model_t m_model{ invalid_model };

		// the entries, and as the menu shows them.
		std::array< entry_t, max_items >         m_entries{ };
		std::array< row_menu_item_t, max_items > m_items{ };
		std::size_t                              m_count{ };
		std::size_t                              m_highlighted{ };

		// the row whose menu is open.
		std::int32_t m_owner{ no_owner };
	};
}
