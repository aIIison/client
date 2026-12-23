#pragma once

#include "callback.h"
#include "elements/colour_picker.h"
#include "config.h"
#include "elements/dropdown.h"
#include "place_editor.h"
#include "row_menu.h"
#include "settings_model.h"
#include "settings_search.h"
#include "ui.h"
#include "ui_bind.h"
#include "value_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the settings screen: binds SettingsModel to the UI as the "settings" data
// model and screen (screens/settings/settings.rml). Whoever owns the Config
// and Ui creates one and opens it (the main menu; ui_sandbox --settings).
// The navigation lists the settings list's pages (Timer & splits, Practice,
// ... settings_layout.h), the shown one with its sections under it, then the
// other pages (Video, Mods, Triggers...), each its own screen. A list page
// shows all its sections one under the other: a section picked in the
// navigation scrolls into view, and the highlight follows the scroll
// (<scroll-spy>, ui/elements/scroll_spy.h). All calls on the game thread.
namespace p2sr::settings {
	// one page in the navigation, as RML binds it ({{ page.label }}).
	struct page_t {
		std::int32_t m_index;  // its place in the navigation, for page( index )
		char         m_id[ 32 ];
		char         m_label[ 32 ];
		char         m_screen[ 48 ];
		std::int32_t m_sections;  // an added page's sub-sections; 0 for unknown
	};

	// where a page's list scrolls (its <scroll-spy>, ui/elements/scroll_spy.h): to a
	// sub-section's heading, with a row (spy-row; -1 for none) in view under
	// it, smoothly unless instant. Each new jump has a new serial.
	struct page_jump_t {
		std::int32_t m_section;
		std::int32_t m_row;
		std::int32_t m_serial;
		bool         m_instant;
	};

	class SettingsScreen {
	public:
		static constexpr const char* screen_id = "settings";
		static constexpr const char* document  = "screens/settings/settings.rml";

		// the Session settings panel's screen (session_panel.h), which shows
		// its rows as a game page does (show_page_rows with session_page_id).
		static constexpr const char* session_screen_id = "session";

		static constexpr std::size_t max_pages{ 12 };

		// Settings > General > Interface scale: Auto or a percent,
		// which ui_scale.h's dp ratio follows. The screen adds it on install.
		static constexpr const char* interface_scale_setting = "interface_scale";

		SettingsScreen( Config& config, Ui& ui );
		~SettingsScreen( );
		SettingsScreen( const SettingsScreen& )            = delete;
		SettingsScreen& operator=( const SettingsScreen& ) = delete;

		// registers the screen, the data model and its events; false when the
		// UI refused any of them.
		bool install( );

		bool open( );
		void close( );

		// closes whatever a row opened over the rows: a dropdown, the colour
		// picker, a row's menu, the value bar and the place editor. A page
		// that shows the rows (show_page_rows) does it as it closes.
		void close_popups( );

		// a page after the settings list's pages in the navigation: its
		// screen (the page's owner adds it to the Ui) opens in place of the
		// list. Pages keep the order they were added in; adding an id again
		// updates it. false for a full table or empty text.
		bool add_page( const char* id, const char* label, const char* screen );

		// a page's document shows the same navigation: this binds the pages
		// ("pages": the list's pages, then the added ones, so page.index is
		// the navigation's), the page's highlighted sub-section
		// ("subsection", listed under the page by its document as the list's
		// sections are) and the events "settings( )", "page( index )" and
		// "subsection( index )" into the page's own data model. A page shows
		// all its sub-sections in one scrolling list, as the list does:
		// its <scroll-spy> binds "jump_section", "jump_row",
		// "jump_serial" and "jump_instant" and sends "spied( section )".
		// false when the UI refused them.
		bool bind_navigation( ui_model_t model );

		// the search's field and matches on that page too: binds "query",
		// "searching", "results", "found", "truncated" and "by_place" and the
		// events "search( text )", "search_key( key )", "result( index )" and
		// "by_place( )" (Changed by place on or off), which the document shows
		// as the list does. after bind_navigation.
		bool bind_search( ui_model_t model );

		// before the page destroys that model.
		void unbind_navigation( ui_model_t model ) noexcept;

		// open the list (-1, at the list page it shows) or an added page,
		// closing whichever was showing. a page opens scrolled to that
		// sub-section (its first by default; past its last, set_page_sections,
		// its last).
		bool show( std::int32_t page, std::int32_t subsection = 0 );

		// how many sub-sections an added page lists, so the page before it
		// can turn to its last (turn_from); 0, the default, for unknown.
		// false for an unknown page.
		bool set_page_sections( const char* id, std::int32_t count );

		// Page Up and Page Down past an added page's ends, as on the list:
		// the page before (-1) in the navigation at its last sub-section, or
		// the one after (1) at its first, whether the list's or an added
		// one. false when there is none that way.
		bool turn_from( const char* id, std::int32_t direction );

		// open the list at one of its pages (SettingsModel::pages), at the top.
		bool show_list_page( std::size_t page );

		// highlights a page's sub-section and scrolls its list there
		// smoothly, with a row (spy-row) kept in view under it when row
		// isn't -1, as its "subsection( index )" event does; instant for a
		// page that just opened. It ends a search.
		void set_subsection( ui_model_t model, std::int32_t subsection, std::int32_t row = -1, bool instant = false );

		// the sub-section the page's list scrolled to ("spied( section )"):
		// only the highlight follows. Not while searching.
		void spy_subsection( ui_model_t model, std::int32_t subsection );

		// the page's rows change: they fade in again (.page-turn, "turned").
		void turn_page( ui_model_t model );

		// the highlighted sub-section of a page's model; -1 for a model
		// without the navigation.
		std::int32_t subsection( ui_model_t model ) noexcept;

		// where that page's list last scrolled; all zero for a model without
		// the navigation.
		page_jump_t page_jump( ui_model_t model ) noexcept;

		// a button on the heading of the section with this label: "Edit
		// layout" on HUD opens the HUD layout editor, "Import my
		// times" on Leaderboards imports the player's data from the boards
		// again. null open takes the button away. false for a full
		// table.
		using open_fn_t = bool ( * )( void* context );
		bool set_heading_button( const char* section, const char* label, open_fn_t open, void* context );

		// a tool's row (SettingsModel::set_row_tool) on the list and
		// the game pages' rows. false for a full table.
		bool set_row_tool( const row_tool_t& tool );
		// a tool's state changed without its row (its bind ran): the rows
		// show it. Each frame while a page with tool rows shows.
		void refresh_tools( );

		// a picture under the heading of the section with this label
		// (SettingsModel::set_heading_image): the Crosshair section's live
		// preview. an empty source takes it away.
		bool set_heading_image( const char* section, const char* source );

		// show the list's page with a section of this label, at that
		// section; false when none has it.
		bool select_section( const char* label );

		// the search: the bar's field on every page searches every
		// page's rows and lists the matches by page. a page offers its rows
		// with a source (by its add_page id, after add_page); a page without
		// one is found by its name. false for an unknown page.
		bool add_search_source( const char* id, const search_source_t& source );

		// runs a search (the field's text); an empty one shows the page again,
		// unless Changed by place is on.
		void set_query( const char* query );

		// Changed by place: the search lists every row with values by
		// place, narrowed by the field's text; off goes back to the search
		// alone. Ending the search ends it too.
		void set_by_place( bool on );

		// the page showing changes: a search there is over.
		void end_search( );

		// opens a match (its result index): its page at its sub-section with
		// its row highlighted, ending the search. false for no match there.
		bool open_result( std::size_t index );

		// the list at a row (a setting id), scrolled to it and highlighted,
		// as a match opens: Your keys' Go to on Controls. false for a
		// row the list doesn't show.
		bool reveal_setting( setting_id_t setting );

		// a key on the screen (ui_key): Escape cancels a key capture, else
		// clears a search, else leaves. a capture or an open list takes
		// their keys before they get here. The rows work by keyboard as the
		// main menu does: Up and Down (Home, End) move between rows,
		// Left and Right change a value (shift: ten steps), Enter or Space
		// switches a toggle, opens a choice or a colour's picker or binds a
		// key, Delete resets,
		// Shift+Enter opens the row's menu (Key & conditions, as a
		// right-click does), and Page Up and Page Down go through the sections, then
		// the pages.
		void key( std::int32_t key, bool shift = false );

		// a key in a text field (the search, a text row): the screen's key( )
		// gets it next, and leaves it to the field. Enter in the search
		// opens the first match.
		void search_key( std::int32_t key );
		void field_key( std::int32_t key ) noexcept {
			m_field_key = key;
		}

		// the mouse pressed a row (button as ui_capture's): the keyboard goes
		// on from there, and the right button opens its menu.
		void press_row( setting_id_t setting, std::int32_t button );

		const SettingsSearch& search( ) const noexcept {
			return m_search;
		}

		// the list's highlighted row (a setting id), opened from the search;
		// -1 for none. it stays until the list shows something else.
		std::int32_t highlight( ) const noexcept {
			return m_highlight;
		}

		// rows whose state the config doesn't hold (FeatureSettings): see
		// SettingsModel::set_row_state. The game pages' rows too.
		void set_row_state( SettingsModel::row_state_fn_t row_state, void* context ) noexcept {
			m_model.set_row_state( row_state, context );
			m_page_model.set_row_state( row_state, context );
		}
		void set_heading_state( SettingsModel::heading_state_fn_t heading_state, void* context ) noexcept {
			m_model.set_heading_state( heading_state, context );
			m_page_model.set_heading_state( heading_state, context );
		}

		// the rows' menus: each row's offers and tag
		// (SettingsModel::set_row_menu, FeatureSettings), and what the menu
		// changes. The game pages' rows too.
		void set_row_menu( SettingsModel::row_menu_fn_t row_menu, void* context,
		                   const RowMenu::source_t& source ) noexcept {
			m_model.set_row_menu( row_menu, context );
			m_page_model.set_row_menu( row_menu, context );
			m_menu.set_source( source );
		}

		// the client's rows on the game's own pages: the sections the
		// layout puts on Video, Audio or Controls (layout_page_t::m_game),
		// which that page's document shows after the game's options, and a
		// mod's on Mods, in the list's own row markup
		// (screens/settings/settings_row.rml), bound into this "settings"
		// model as "page_rows". Every event of those
		// rows is the list's own: their menu, binds, dropdown and value
		// bar are the same. The page owns the keyboard's focus and the
		// highlight and hands them over (focus_page_row, highlight_page_row,
		// page_row_key); a press on a row goes to its page_press.
		//
		// show_page_rows shows a page's rows, by its add_page id, as it
		// opens; false when it has none. slots: where each client section
		// shows (page_slot_t): after one of the page's own sections with the
		// same name, under that section's heading, or after them all.
		// page_entries lists them for the page's own search and focus order
		// (SettingsModel::search_entries). On Mods, owner (a mod's id) shows
		// that mod's rows only; has_rows says whether a mod has any.
		bool show_page_rows( const char* id, const page_slot_t* slots, std::size_t count, const char* owner = nullptr );
		bool has_rows( const char* owner ) const {
			return m_page_model.has_rows( owner );
		}
		void page_entries( const char* id, search_add_fn_t add, void* sink ) const;
		void focus_page_row( setting_id_t setting, bool shown );
		void highlight_page_row( setting_id_t setting );

		// a key on the focused page row, as on the list: Left and Right
		// change it, Enter or Space switches it, opens its list or binds a
		// key, Delete resets it, Shift+Enter opens its menu. false without
		// a focused row.
		bool page_row_key( std::int32_t key, bool shift );

		// the Session settings panel (session_panel.h) moves the focus over its
		// rows (the page rows), which it shows with the keyboard's ring: the
		// previous (< 0) or next row, or the first or last (edge). false at an
		// end or without rows.
		bool move_page_focus( std::int32_t direction );
		bool page_focus_edge( std::int32_t direction );

		// the panel's rows keep their values in this (session_rows.h): the list's
		// model too, which binds and custom actions edit rows through. null: every
		// row is saved.
		void set_session( SessionRows* session ) noexcept {
			m_model.set_session( session );
			m_page_model.set_session( session );
		}

		// where the player is, for the Session settings panel's sections and
		// rows; show_page_rows lays them out again.
		void set_session_where( const session_where_t& where ) noexcept {
			m_page_model.set_where( where );
		}

		using page_press_fn_t = void ( * )( void* context, setting_id_t setting );
		void set_page_press( page_press_fn_t press, void* context ) noexcept {
			m_page_press         = press;
			m_page_press_context = context;
		}

		// the game pages' rows as they show.
		// the page rows from kept on wait unseen for the second
		// settle_page_rows after it (once a frame: the first may come before
		// the UI has drawn them hidden), then fade in (.swap; page_settling
		// and page_kept): the Session settings panel's rows after Run when
		// where the player is changes. A row the UI makes fades only
		// once it existed hidden.
		void hold_page_rows( std::int32_t kept );
		void settle_page_rows( );

		const SettingsModel& page_model( ) const noexcept {
			return m_page_model;
		}

		// a toggle bind's press: the row's switch, as a click on it
		// (refused while the row is locked). false for an unknown or locked
		// on/off setting, or one that isn't one.
		bool toggle( const char* setting );

		std::size_t page_count( ) const noexcept {
			return m_page_count;
		}

		const page_t* pages( ) const noexcept {
			return m_pages.data( );
		}

		const SettingsModel& model( ) const noexcept {
			return m_model;
		}

		// a custom action's step sets a row through the model
		// (custom_actions/step_rows.h), as its own controls do; the list
		// shows the change through the config's listener.
		SettingsModel& model( ) noexcept {
			return m_model;
		}

		// the choice rows' dropdown; its owner is the setting.
		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

		// the colour rows' picker; its owner is the setting.
		ColourPicker& colours( ) noexcept {
			return m_colours;
		}

		// a "#RRGGBB" colour row that has an alpha, in its own digits or a
		// setting beside it (SettingsModel::set_colour_alpha), on the list
		// and the game pages' rows. false for a full table.
		bool set_colour_alpha( const char* colour, const char* alpha ) {
			return m_model.set_colour_alpha( colour, alpha ) && m_page_model.set_colour_alpha( colour, alpha );
		}

		// a number row's two values for a key: the bar that asks for
		// them, starting at the bind kind picked in the row's menu,
		// and what hands the bind on to the page that takes the key.
		void edit_values( setting_id_t setting, bind_kind_t kind = bind_kind_t::values );
		void set_value_capture( ValueBind::capture_fn_t capture, void* context ) noexcept {
			m_values.set_capture( capture, context );
		}

		// the bar edit_values opens, on the list or a game page's rows.
		const ValueBind& values( ) const noexcept {
			return m_values;
		}
		ValueBind& values( ) noexcept {
			return m_values;
		}

		// that bind's key going down or up: the value press_value gives,
		// as typing it does. false for a setting that is no number, or is
		// locked.
		bool press_value( bind_kind_t kind, const value_pair_t& pair, bool pressed );

		// the rows' menu; its owner is the setting.
		RowMenu& menu( ) noexcept {
			return m_menu;
		}

		// a row's value by place, opened from its menu, on the list
		// or a game page's rows; its owner is the setting.
		PlaceEditor& places( ) noexcept {
			return m_places;
		}
		const PlaceEditor& places( ) const noexcept {
			return m_places;
		}

		// a setting no list shows whose values by place a game page's row
		// edits (the FPS cap's), by name: its id, and its values by
		// place as a row's tag sums them up ("Practice: 60"); invalid_setting
		// when there is none or it doesn't change by place.
		setting_id_t place_tag( const char* name, char* tag, std::size_t size ) const;

	private:
		// install's parts.
		Dropdown::source_t     dropdown_source( );
		ColourPicker::source_t colour_source( );
		bool                   bind_model( );
		void                   bind_row_events( model_binder_t& bind );
		void                   bind_capture_events( model_binder_t& bind );
		void                   bind_screen_events( model_binder_t& bind );

		static void on_section( void* context, const char* const* arguments, std::size_t count );
		static void on_spied( void* context, const char* const* arguments, std::size_t count );
		void        on_toggle( setting_id_t setting );
		void        on_tool_action( setting_id_t setting, std::int32_t action );
		void        on_set( setting_id_t setting, const char* text );
		void        on_step( setting_id_t setting, double steps );
		void        on_reset( setting_id_t setting );
		void        on_capture( setting_id_t setting );
		void        on_clear( setting_id_t setting );
		static void on_captured( void* context, const char* const* arguments, std::size_t count );
		void        on_cancel( );
		void        on_reset_section( std::size_t heading );
		static void on_heading_button( void* context, const char* const* arguments, std::size_t count );

		// the dropdown's and the colour picker's; owner is the row's setting.
		bool fill_choices( std::int32_t owner, Dropdown& list );
		void on_choose( std::int32_t owner, std::size_t index );
		void on_direction( std::int32_t owner, std::int32_t direction );
		bool read_colour( std::int32_t owner, rgba_t& colour, colour_format_t& format, bool& alpha );
		void apply_colour( std::int32_t owner, const rgba_t& colour );

		// the navigation's entry at a place: a list page or an added one.
		void open_nav_page( std::int32_t place );

		// pushes everything the document shows after the model changed.
		void publish( );

		// the search changed: only the model whose field was typed in
		// shows it. Every other page's document stays as it is, so a
		// key lays out one list, not one per document.
		void publish_search( );

		// every model the navigation is bound into needs these again.
		void publish_navigation( );

		static void on_config_changed( void* context, setting_id_t setting );

		// the Interface scale row's value into the UI's scale.
		void apply_interface_scale( ) const;

		// the list again if a setting changed while Settings was closed.
		void refresh( );

		// the game page's rows again, while that page shows.
		void publish_page_rows( );

		// the list's model, or the game page's rows' while a game page shows.
		SettingsModel& shown_model( ) noexcept;

		// a page's own screen shows the page rows (show_page_rows).
		bool page_shown( ) const;

		Config&       m_config;
		Ui&           m_ui;
		SettingsModel m_model;
		SettingsModel m_page_model;        // a game page's client rows (show_page_rows)
		bool          m_page_settling{ };  // bound: hold_page_rows until settle_page_rows
		std::int32_t  m_page_hold{ };      // settle_page_rows calls left until it ends
		std::int32_t  m_page_kept{ };      // bound: the page rows before it, which never wait
		Dropdown      m_dropdown;
		ColourPicker  m_colours;
		RowMenu       m_menu;
		ValueBind     m_values;
		PlaceEditor   m_places;
		ui_model_t    m_handle{ invalid_model };
		bool          m_listening{ };
		bool          m_stale{ };  // a setting changed while Settings was closed
		setting_id_t  m_interface_scale{ invalid_setting };

		// bound scalars.
		std::int32_t m_section{ };
		std::int32_t m_list_page{ };
		std::int32_t m_jump_section{ };
		std::int32_t m_jump_row{ -1 };
		std::int32_t m_jump_serial{ };
		bool         m_jump_instant{ };
		bool         m_capturing{ };
		char         m_query[ SettingsSearch::max_query ]{ };
		bool         m_truncated{ };
		bool         m_found{ };  // the search has results (its list keeps rows when it hasn't)
		bool         m_by_place{ };
		std::int32_t m_highlight{ -1 };
		std::int32_t m_field_key{ -1 };  // the key a text field had, on its way to key( )

		// the screen that shows the page rows (a game page, or the Session
		// settings panel; empty for none),
		// and its press.
		char            m_page_screen[ 48 ]{ };
		page_press_fn_t m_page_press{ };
		void*           m_page_press_context{ };

		// the keyboard's section or page change (Page Up, Page Down).
		void turn_section( std::int32_t direction );
		// the list's page changes: its rows fade in again.
		bool turn_list_page( std::size_t page );
		// a list page, at its last section (Page Up from the page after it).
		bool show_list_end( std::size_t page );
		// the navigation's page at a place, reached going forward (1: at its
		// first section) or back (-1: at its last). false past the ends.
		bool turn_to( std::int32_t place, std::int32_t from );
		// the navigation's place of a list page; -1 for none.
		std::int32_t nav_place( std::int32_t list_page ) const noexcept;
		// a key on the focused row; row_action is one that acts on it, on
		// the list's or a game page's rows: true when it changed something
		// the screen shows.
		void row_key( std::int32_t key, bool shift );
		bool row_action( SettingsModel& model, std::int32_t key, bool shift );

		// the search, and each page's source by its place in m_pages.
		SettingsSearch                           m_search;
		std::array< search_source_t, max_pages > m_search_sources{ };

		// the context of a list page's search source.
		struct list_source_t {
			SettingsScreen* m_screen;
			std::size_t     m_page;

			void add_entries( search_add_fn_t add, void* sink ) const {
				m_screen->m_model.search_entries( m_page, add, sink );
			}
		};
		std::array< list_source_t, layout_page_count > m_list_sources{ };

		// what each heading's button runs, by the section's label.
		struct heading_action_t {
			char      m_section[ 48 ];
			open_fn_t m_open;
			void*     m_context;
		};
		std::array< heading_action_t, SettingsModel::max_heading_buttons > m_heading_actions{ };

		// one model showing the navigation, with the sub-section it shows. a
		// slot keeps its place while bound, since the UI holds pointers to its
		// sub-section and to the slot itself (its event's context); a free
		// one's model is invalid_model.
		struct navigation_t {
			SettingsScreen* m_screen;
			ui_model_t      m_model;
			std::int32_t    m_subsection;
			bool            m_turned;  // flips with each change, replaying .page-turn's fade
			bool            m_search;  // it shows the search too
			page_jump_t     m_jump;    // where its list scrolls
			// its search: the rows its list keeps, and whether it shows them.
			std::size_t m_results;
			bool        m_searching;

			void open_subsection( std::int32_t subsection );
			void spied( std::int32_t subsection );
			void search( const char* text, bool entered );
			void toggle_by_place( );
		};

		// a page's list scrolls to its sub-section (and row).
		void jump( navigation_t& slot, std::int32_t subsection, std::int32_t row, bool instant );

		// the slot a model's navigation is bound in; null for none.
		navigation_t* slot_of( ui_model_t model ) noexcept;

		// the added pages, the navigation's pages (the list's and those, in
		// nav_order) with what each opens, and every model showing them: the
		// list's, then each page's.
		struct nav_target_t {
			bool        m_list;   // a page of the list, else an added one
			std::size_t m_index;  // its place among those
		};
		std::array< page_t, max_pages >                           m_pages{ };
		std::size_t                                               m_page_count{ };
		std::array< page_t, layout_page_count + max_pages >       m_nav{ };
		std::array< nav_target_t, layout_page_count + max_pages > m_nav_targets{ };
		std::size_t                                               m_nav_count{ };
		std::array< navigation_t, max_pages + 1 >                 m_navigation{ };
		// the model whose search field was typed in last; the list's own
		// when none was.
		ui_model_t m_searcher{ invalid_model };
	};
}
