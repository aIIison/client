#pragma once

#include "callback.h"
#include "menus/chamber_backdrop.h"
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
#include <utility>

// the settings screen: SettingsModel's list as the "settings" data model and screen
// (screens/settings/settings.rml), and the navigation every Settings page shows. a page shows all its sections one
// under the other, and the highlight follows the scroll (<scroll-spy>). all calls on the game thread.
namespace p2sr::settings {
	// one page in the navigation, as RML binds it ({{ page.label }}).
	struct page_t {
		std::int32_t m_index;  // its place in the navigation, for page( index )
		char         m_id[ 32 ];
		char         m_label[ 32 ];
		char         m_screen[ 48 ];
		char         m_group[ 32 ];  // the caption over it, on the first page of a group; empty for the others
		std::int32_t m_sections;     // an added page's sub-sections; 0 for unknown
		bool         m_list;         // one of the list's, not an added one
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

		// what stands around every page's rows: the picture behind them, the version and the picked row's help.
		static constexpr const char* frame_model_name = "settings_frame";

		// the Session settings panel's screen (session_panel.h), which shows
		// its rows as a page with its own document does (show_page_rows with session_page_id).
		static constexpr const char* session_screen_id = "session";

		static constexpr std::size_t max_pages{ 12 };

		// Settings > General > Menus > Interface scale: Auto or a percent,
		// which ui_scale.h's dp ratio follows. The screen adds it on install.
		static constexpr const char* interface_scale_setting = "interface_scale";
		static constexpr const char* favourites_setting      = "favourite_settings";

		SettingsScreen( Config& config, Ui& ui );
		~SettingsScreen( );
		SettingsScreen( const SettingsScreen& )            = delete;
		SettingsScreen& operator=( const SettingsScreen& ) = delete;

		// registers the screen, the data model and its events; false when the
		// UI refused any of them.
		bool install( );

		bool open( );
		void close( );

		const ChamberBackdrop& backdrop( ) const noexcept {
			return m_backdrop;
		}

		bool over_game( ) const noexcept {
			return m_over_game;
		}

		// the client's version, in every page's header.
		void set_version( const char* version );

		// closes whatever a row opened over the rows: a dropdown, the colour
		// picker, a row's menu, the value bar and the place editor. A page
		// that shows the rows (show_page_rows) does it as it closes.
		void close_popups( );

		// a page after the settings list's pages in the navigation: its screen (the page's owner adds it to the Ui)
		// opens in place of the list. Pages keep the order they were added in; adding an id again updates it. false
		// for a full table or empty text.
		bool add_page( const char* id, const char* label, const char* screen );

		// a page's document shows the same navigation: binds the pages ("pages"), the page's highlighted
		// sub-section ("subsection") and where its <scroll-spy> goes ("jump_section" and so on) into the
		// page's own data model, with their events. false when the UI refused them.
		bool bind_navigation( ui_model_t model );

		// the search's field and matches on that page too, which its document shows as the list does:
		// "query", "results" and so on, with their events. after bind_navigation.
		bool bind_search( ui_model_t model );

		// before the page destroys that model.
		void unbind_navigation( ui_model_t model ) noexcept;

		// opens the list (-1, at the list page it shows) or an added page, closing whichever was showing,
		// scrolled to that sub-section (past its last, set_page_sections, its last).
		bool show( std::int32_t page, std::int32_t subsection = 0 );

		// how many sub-sections an added page lists, so the page before it
		// can turn to its last (turn_from); 0, the default, for unknown.
		// false for an unknown page.
		bool set_page_sections( const char* id, std::int32_t count );

		// Page Up and Page Down past an added page's ends, as on the list: the page before (-1) in the
		// navigation at its last sub-section, or the one after (1) at its first. false when there is none
		// that way.
		bool turn_from( const char* id, std::int32_t direction );

		// open the list at one of its pages (SettingsModel::pages), at the top.
		bool show_list_page( std::size_t page );

		// highlights a page's sub-section and scrolls its list there smoothly, with a row (spy-row) kept in view under
		// it when row isn't -1, as its "subsection( index )" event does; instant for a page that just opened. It ends
		// a search.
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

		// an added page by its id, at its top. false for none.
		bool show_page( const char* id );

		// a button on the heading of the section with this id, such as Switch to Practice on Tools. null open
		// takes the button away. false for a full table.
		using open_fn_t = bool ( * )( void* context );
		bool set_heading_button( const char* section, const char* label, open_fn_t open, void* context );

		// a tool's row (SettingsModel::set_row_tool) on the list and
		// the pages' own rows. false for a full table.
		bool set_row_tool( const row_tool_t& tool );

		// a tool's state changed without its row (its bind ran): the rows
		// show it. Each frame while a page with tool rows shows.
		void refresh_tools( );

		// the crosshair's preview, a run-time picture (ui_images.h) this many pixels wide, beside the rows of each page that
		// shows one of the crosshair's or the portal indicator's. an empty source takes it away.
		void set_preview( const char* source, std::int32_t width );

		bool preview_shown( ) const noexcept {
			return m_preview_shown;
		}

		// what the rows show changed: they are read again, at once while Settings shows, else when it next opens.
		void show_changes( );

		// where the game's own options come from; null for none.
		void set_game_rows( GameRows* rows );

		// one of them changed other than by its row here: the rows show it.
		void game_rows_changed( );

		// show the list's page with a section of this id or label, at that
		// section; false when none has it.
		bool select_section( const char* label );

		// the search: the bar's field on every page searches every page's rows and lists the matches by page. a page
		// offers its rows with a source (by its add_page id, after add_page); a page without one is found by its name.
		// false for an unknown page.
		bool add_search_source( const char* id, const search_source_t& source );

		// a page with a document and a data model of its own: into the navigation with its sub-sections, and into the
		// search, both of which its document shows too. false when one of the calls above refused it.
		bool add_own_page( ui_model_t model, const char* id, const char* label, const char* screen, std::int32_t sections,
		                   const search_source_t& search );

		// runs a search (the field's text); an empty one shows the page again,
		// unless Changed by place is on.
		void set_query( const char* query );

		// Changed by place: the search lists every row with values by
		// place, narrowed by the field's text; off goes back to the search
		// alone. Ending the search ends it too.
		void set_by_place( bool on );
		bool by_place( ) const noexcept {
			return m_by_place;
		}

		// the page showing changes: a search there is over.
		void end_search( );

		// opens a match (its result index): its page at its sub-section with
		// its row highlighted, ending the search. false for no match there.
		bool open_result( std::size_t index );

		// the page with a row (row_t::m_id), scrolled to it and highlighted, as a match opens: Your keys' Go to on
		// Keys & mouse. false for a row no page shows.
		bool reveal_setting( setting_id_t setting );

		// a key on the screen (ui_key), after a capture or an open list took its own. Escape cancels a capture, clears
		// a search or leaves, Delete resets a row, Shift+Enter opens its menu, Ctrl+Z undoes Restore defaults, and the
		// rest work the rows. a video mode on trial takes Enter (keep) and Escape (back).
		void key( std::int32_t key, bool shift = false, bool control = false );

		// a key in a text field (the search, a text row): the screen's key( )
		// gets it next, and leaves it to the field.
		void search_key( std::int32_t key );

		void field_key( std::int32_t key ) noexcept {
			m_field_key = key;
		}

		// whether a text field had that key, asked by a page with its own document.
		bool take_field_key( std::int32_t key ) noexcept {
			return std::exchange( m_field_key, -1 ) == key;
		}

		// a key while a search is on, in its field or beside it: Up and Down go through the matches, Enter opens the
		// chosen one. false without a search.
		bool match_key( std::int32_t key );

		// the mouse pressed a row at x on the screen (button as ui_capture's): the keyboard goes on from there, and
		// the right button opens its menu.
		void press_row( setting_id_t setting, std::int32_t button, float x = RowMenu::no_x );

		// a match whose row is on another screen (layout_section_t::m_where): opens that screen by the row's section,
		// false when it can't. without one, or then, a toast says where the row is.
		using elsewhere_fn_t = bool ( * )( void* context, const char* section );
		void set_elsewhere( elsewhere_fn_t open, void* context ) noexcept {
			m_open_elsewhere    = open;
			m_elsewhere_context = context;
		}

		// whether a map runs: the paused game shows behind Settings then, not a picture. null: never.
		using in_map_fn_t = bool ( * )( void* context );
		void set_in_map( in_map_fn_t in_map, void* context ) noexcept {
			m_in_map         = in_map;
			m_in_map_context = context;
		}

		const SettingsSearch& search( ) const noexcept {
			return m_search;
		}

		// the highlighted row (a setting id), opened from the search; -1 for none. it stays until the page shows
		// something else, a key comes, or the mouse presses another row.
		std::int32_t highlight( ) const noexcept {
			return m_highlight;
		}

		// the keys go on from it: the row is picked already.
		void take_highlight( );

		// the picked row (a setting id): the one the keys work on, white, with what it does at the screen's side. -1
		// for none.
		std::int32_t picked( ) const noexcept {
			return m_picked;
		}

		// the row the mouse pressed, until it picks another: the wheel steps its slider (ui/elements/number_slider.h).
		// -1 for none.
		std::int32_t taken( ) const noexcept {
			return m_taken;
		}

		const char* about_text( ) const noexcept {
			return m_about_text;
		}

		// what the key named beside it does on that row; "" for nothing.
		const char* about_does( ) const noexcept {
			return m_about_does;
		}

		// rows whose state the config doesn't hold (FeatureSettings): see
		// SettingsModel::set_row_state. The pages with their own document too.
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
		// changes. The pages with their own document too.
		void set_row_menu( SettingsModel::row_menu_fn_t row_menu, void* context,
		                   const RowMenu::source_t& source ) noexcept {
			m_model.set_row_menu( row_menu, context );
			m_page_model.set_row_menu( row_menu, context );
			m_menu.set_source( source );
		}

		// the rows on a page with its own document (layout_page_t::m_own), with the list's own events. show_page_rows
		// takes the add_page id, and owner (a mod's id) for that mod's rows only. false when it has none.
		bool show_page_rows( const char* id, const char* owner = nullptr );

		// a row goes on the Favourites page, or off it.
		void turn_favourite( setting_id_t row );

		// whether a mod has rows.
		bool any_rows( const char* owner ) const {
			return m_page_model.any_rows( owner );
		}

		// those rows for the page's own search source: their sections counted from first_section, their items above
		// every id of the page's own rows, as its document's spy-row says too.
		static constexpr std::int32_t page_row_base{ 0x100000 };

		static constexpr bool page_row( std::int32_t item ) noexcept {
			return item >= page_row_base;
		}

		void         page_entries( const char* id, std::int32_t first_section, search_add_fn_t add, void* sink ) const;
		std::int32_t page_section_count( const char* id ) const;

		// opens the page at one of them, a match's section and item, highlighted.
		bool show_page_row( ui_model_t model, const char* id, std::int32_t section, std::int32_t item );

		// the same for a match that may also be an entry of the page's own.
		bool show_page_entry( ui_model_t model, const char* id, std::int32_t section, std::int32_t item );

		// Restore defaults over them, and taking it back; the serial counts the restores.
		bool restore_page_rows( );
		bool undo_page_rows( );
		void forget_page_undo( ) noexcept {
			m_page_model.forget_undo( );
		}
		std::uint32_t page_undo_serial( ) const noexcept {
			return m_page_model.undo_serial( );
		}

		void focus_page_row( setting_id_t setting, bool shown );
		void highlight_page_row( setting_id_t setting );

		// a key on the focused page row, as on the list: Left and Right change it, Enter or Space switches it, opens
		// its list or binds a key, Delete resets it, Shift+Enter opens its menu. false without a focused row.
		bool page_row_key( std::int32_t key, bool shift );

		// every key on such a page, as on the list: the rows', Page Up and Page Down through its sections and on to the
		// pages around, Ctrl+Z, and Escape for what is open over the rows. false when Escape found nothing to close.
		bool own_page_key( ui_model_t model, const char* id, std::int32_t key, bool shift, bool control );

		// the focus over the page's rows, shown with the keyboard's ring: the previous (< 0) or next row, the first or
		// last (edge), or a section's first. false at an end or without rows.
		bool move_page_focus( std::int32_t direction );
		bool page_focus_edge( std::int32_t direction );
		void focus_page_section( std::int32_t section );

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

		using page_row_fn_t = void ( * )( void* context, setting_id_t setting );
		void set_page_press( page_row_fn_t press, void* context ) noexcept {
			m_page_press         = press;
			m_page_press_context = context;
		}

		// the pointer moves over a row (its document's row_hover) or presses one: that row is picked, and the Session
		// settings panel hears of it here, to say what the row does. Left and Right change it only once it is pressed.
		void set_page_hover( page_row_fn_t hover, void* context ) noexcept {
			m_page_hover         = hover;
			m_page_hover_context = context;
		}

		void hover_row( setting_id_t setting );

		// the page's rows wait unseen for the second settle_page_rows after it (once a frame),
		// then fade in (.swap): the Session settings panel's rows when where the player is changes. a row
		// the UI makes fades only once it existed hidden.
		void hold_page_rows( );
		void settle_page_rows( );

		// those rows as they show.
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
		// and the pages' own rows. false for a full table.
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

		// the bar edit_values opens, on the list or a page's own rows.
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
		// or a page's own rows; its owner is the setting.
		PlaceEditor& places( ) noexcept {
			return m_places;
		}

		const PlaceEditor& places( ) const noexcept {
			return m_places;
		}

	private:
		// settings_page_rows.cpp: the rows of the other models' pages. settings_screen_navigation.cpp: the list of
		// sections and moving between them. settings_screen_search.cpp: the search and its results.
		// settings_screen_undo.cpp: Restore defaults, Undo and the trial of a display setting.

		// a page's place in the navigation, and what it opens.
		struct nav_target_t {
			bool        m_list;   // a page of the list, else an added one
			std::size_t m_index;  // its place among those
		};

		// one model showing the navigation. a slot keeps its place while bound, since the UI holds pointers
		// into it; a free one's model is invalid_model.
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

		// the context of a list page's search source.
		struct list_source_t {
			SettingsScreen* m_screen;
			std::size_t     m_page;

			void add_entries( search_add_fn_t add, void* sink ) const {
				m_screen->m_model.search_entries( m_page, add, sink );
			}

			// the same for a hidden page, m_page its place in the layout.
			void add_elsewhere( search_add_fn_t add, void* sink ) const {
				m_screen->m_model.elsewhere_entries( m_page, add, sink );
			}
		};

		// what each heading's button runs, by the section's label.
		struct heading_action_t {
			char      m_section[ 48 ];
			open_fn_t m_open;
			void*     m_context;
		};

		// install's parts.
		Dropdown::source_t     dropdown_source( );
		ColourPicker::source_t colour_source( );
		bool                   bind_model( );
		bool                   bind_frame( );
		void                   bind_popups( model_binder_t& bind );
		void                   bind_row_events( model_binder_t& bind );
		void                   bind_capture_events( model_binder_t& bind );
		void                   bind_screen_events( model_binder_t& bind );
		void                   bind_bars( model_binder_t& bind );

		// the document's events.
		void on_section( std::size_t section );
		void on_spied( std::size_t section );
		void on_toggle( setting_id_t setting );
		void on_tool_action( setting_id_t setting, std::int32_t action );
		void on_set( setting_id_t setting, const char* text );
		void on_step( setting_id_t setting, control_steps_t steps );
		void on_reset( setting_id_t setting );
		void on_capture( setting_id_t setting );
		void on_clear( setting_id_t setting );
		void on_captured( const char* const* arguments, std::size_t count );
		void on_cancel( );
		void on_reset_section( std::size_t heading );
		void on_heading_button( const char* section );

		void on_slide( setting_id_t setting, float place );
		void on_restore( );
		void on_undo( );
		void on_undo_over( );
		void on_keep( );
		void on_revert( );

		// the dropdown's and the colour picker's; owner is the row's setting.
		bool fill_choices( std::int32_t owner, Dropdown& list );
		void on_choose( std::int32_t owner, std::size_t index );
		bool read_colour( std::int32_t owner, rgba_t& colour, colour_format_t& format, bool& alpha );
		void apply_colour( std::int32_t owner, const rgba_t& colour );

		// a setting changed: the list again, at once while Settings shows, else when it is next read.
		void on_config_changed( setting_id_t setting );
		void apply_interface_scale( ) const;
		void refresh( );  // reads the game's values and the settings again when one changed

		// pushes everything the document shows after the model changed, and only a page's own rows.
		void publish( );
		void publish_when_installed( );
		void publish_page_rows( );
		void publish_picked( SettingsModel& model );
		void publish_hints( const row_t* row );
		void publish_frame( );
		void publish_preview( );
		void publish_bars( );
		void dirty( const char* name );

		// the search changed: only the model whose field was typed in shows it. Every other page's document
		// stays as it is, so a key lays out one list, not one per document.
		void          publish_search( );
		void          show_matches( navigation_t& slot, bool searching );
		ui_model_t    searcher( ) const noexcept;
		search_page_t searched_page( std::size_t place );
		search_page_t searched_elsewhere( std::size_t layout );

		// the list's model, or a page's own rows' while that page shows.
		SettingsModel& shown_model( ) noexcept;
		bool           page_shown( ) const;

		// opens the list's document; whether one of Settings' pages shows, and the picture behind them as they open.
		bool open_list( );
		bool open_somewhere( ) const;
		void show_picture( );

		// what takes a key before the rows: a video mode on trial, and what is open over them. close_innermost is
		// Escape's: false when nothing is.
		bool trial_key( std::int32_t key );
		bool rows_covered( ) const noexcept;
		bool close_innermost( );

		// a key on the focused row; row_action is one that acts on it, on the list's or a page's own rows:
		// true when it changed something the screen shows.
		void row_key( std::int32_t key, bool shift );
		bool row_action( SettingsModel& model, std::int32_t key, bool shift );
		void step_row( SettingsModel& model, setting_id_t setting, std::int32_t direction, bool shift );

		// Left or Right on a row that the pointer only passed over: it stays as it is.
		bool passed_over( const SettingsModel& model, std::int32_t key ) const noexcept;
		void take_row( setting_id_t setting );
		bool enter_row( SettingsModel& model, setting_id_t setting );

		// the keyboard's section or page change (Page Up, Page Down); turn_past is one past the page's ends:
		// false when the list stays, or another screen opened.
		void turn_section( std::int32_t direction );
		void turn_page_section( ui_model_t model, const char* id, std::int32_t direction );
		bool turn_past( std::int32_t direction );

		// the list's page changes: its rows fade in again. show_list_end opens one at its last section.
		bool turn_list_page( std::size_t page );
		bool show_list_end( std::size_t page );
		bool select_on_page( const char* label, bool instant );

		// a row a page with its own document shows, opened there. false when none has it.
		bool reveal_on_own_page( setting_id_t setting );
		bool open_elsewhere( const setting_info_t& info );

		// the navigation: its pages again in every model it is bound into, and its page at a place, reached
		// going forward (1: at its first section) or back (-1: at its last). false past the ends.
		void         publish_navigation( );
		void         show_list( );
		void         open_nav_page( std::int32_t place );
		bool         turn_to( std::int32_t place, std::int32_t direction );
		std::int32_t nav_place( bool list, std::int32_t page ) const noexcept;  // a list or added page's; -1 for none

		// unfolds a page in every model's navigation at once, so the document that opens and the one that closes under
		// it move together.
		void    unfold_in_navigation( std::int32_t place, std::size_t sections );
		page_t* added_page( const char* id ) noexcept;  // null for none

		// a page's list scrolls to its sub-section (and row).
		void jump( navigation_t& slot, std::int32_t subsection, std::int32_t row, bool instant );

		// the slot a model's navigation is bound in, and a free one; null for none.
		navigation_t* slot_of( ui_model_t model ) noexcept;
		navigation_t* free_slot( ) noexcept;

		Config&       m_config;
		Ui&           m_ui;
		ui_model_t    m_handle{ invalid_model };
		ui_model_t    m_frame{ invalid_model };  // around the rows: the picture, the version and the picked row's words
		bool          m_listening{ };
		bool          m_stale{ };  // a setting or a game's value changed while Settings was closed
		setting_id_t  m_interface_scale{ invalid_setting };
		SettingsModel m_model;

		// the rows of a page with its own document, the screen that shows them (empty for none), and who hears of a
		// press on one and of the pointer over one.
		SettingsModel m_page_model;
		char          m_page_screen[ 48 ]{ };
		page_row_fn_t m_page_press{ };
		void*         m_page_press_context{ };
		page_row_fn_t m_page_hover{ };
		void*         m_page_hover_context{ };

		// the picture behind the pages, kept from page to page.
		ChamberBackdrop m_backdrop;
		bool            m_over_game{ };  // bound: the paused game shows instead

		// what a row opens.
		Dropdown     m_dropdown;
		ColourPicker m_colours;
		RowMenu      m_menu;
		ValueBind    m_values;
		PlaceEditor  m_places;

		// bound: the page's rows wait until settle_page_rows, m_page_hold calls away.
		bool         m_page_settling{ };
		std::int32_t m_page_hold{ };

		// bound: where the list is.
		std::int32_t m_section{ };
		std::int32_t m_list_page{ };
		bool         m_empty{ };  // it has no rows
		std::int32_t m_jump_section{ };
		std::int32_t m_jump_row{ -1 };
		std::int32_t m_jump_serial{ };
		bool         m_jump_instant{ };
		bool         m_capturing{ };
		std::int32_t m_highlight{ -1 };
		std::int32_t m_field_key{ -1 };            // the key a text field had, on its way to key( )
		setting_id_t m_passed{ invalid_setting };  // the row the pointer picked by moving over it

		// bound: the picked row and what it does, and the client's version.
		std::int32_t m_picked{ -1 };
		std::int32_t m_taken{ -1 };
		char         m_about_label[ sizeof( row_t::m_label ) ]{ };
		char         m_about_text[ sizeof( row_t::m_description ) ]{ };
		char         m_about_key[ 8 ]{ };                                  // the key that changes it; empty for none
		char         m_about_does[ sizeof( row_t::m_action_label0 ) ]{ };  // what that key does
		bool         m_about_resets{ };
		bool         m_about_menu{ };
		char         m_version[ 48 ]{ };

		// bound: the preview's picture, and whether the page shown has a row it is for.
		char         m_preview[ 64 ]{ };
		std::int32_t m_preview_width{ };
		bool         m_preview_shown{ };

		// bound: the undo bar and a new video mode's trial. each flip starts its countdown over (a new animation name
		// restarts it), once per new edit or mode (the serials).
		std::uint32_t m_undo_serial{ };
		std::uint32_t m_trial_serial{ };
		bool          m_undo_shown{ };
		bool          m_undo_flip{ };
		bool          m_trial_shown{ };
		bool          m_trial_flip{ };

		// bound: the search.
		char         m_query[ SettingsSearch::max_query ]{ };
		std::int32_t m_chosen{ -1 };
		bool         m_truncated{ };
		bool         m_found{ };  // it has results (its list keeps rows when it hasn't)
		bool         m_by_place{ };

		// the search, each added page's source by its place in m_pages, and the model whose field was typed
		// in last (the list's own when none was).
		SettingsSearch                                 m_search;
		std::array< search_source_t, max_pages >       m_search_sources{ };
		std::array< list_source_t, layout_page_count > m_list_sources{ };
		std::array< list_source_t, layout_page_count > m_elsewhere_sources{ };
		elsewhere_fn_t                                 m_open_elsewhere{ };
		void*                                          m_elsewhere_context{ };
		in_map_fn_t                                    m_in_map{ };
		void*                                          m_in_map_context{ };
		ui_model_t                                     m_searcher{ invalid_model };

		std::array< heading_action_t, SettingsModel::max_heading_buttons > m_heading_actions{ };

		// the added pages, then the navigation's (the list's and those, in the layout's order) with what each opens,
		// and every model showing them: the list's, then each page's.
		std::array< page_t, max_pages >                           m_pages{ };
		std::size_t                                               m_page_count{ };
		std::array< page_t, layout_page_count + max_pages >       m_nav{ };
		std::array< nav_target_t, layout_page_count + max_pages > m_nav_targets{ };
		std::size_t                                               m_nav_count{ };
		std::int32_t                                              m_nav_open{ };    // the place of the page unfolded
		std::size_t                                               m_nav_blanks{ };  // and how many sub-sections it has
		std::array< navigation_t, max_pages + 1 >                 m_navigation{ };
	};
}
