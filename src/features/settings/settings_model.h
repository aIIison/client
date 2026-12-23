#pragma once

#include "colour.h"
#include "config.h"
#include "settings_layout.h"
#include "settings_search.h"
#include "session_rows.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the settings screen shows, built from the config's metadata: nothing
// here knows a particular setting. Portable and UI-free, so the tests drive
// it directly; settings_screen binds it to the UI.
namespace p2sr::settings {
	// what a row is. headings are rows too, so the list stays one flat array.
	enum class row_kind_t : std::int32_t {
		owner,    // a section of a client page, or a mod on Mods
		section,  // a mod's section under its name
		setting,
		none,  // a blank row after the page's (listed_count)
	};

	// what a row's menu offers, as bits: "only in…" conditions (a
	// custom action's), a toggle bind, binds that hold it on or off, a
	// number's binds, which toggle between two values or hold one of them,
	// and a Settings row's values by place (row_places.h).
	namespace row_offer {
		inline constexpr std::uint32_t conditions{ 1u << 0 };
		inline constexpr std::uint32_t toggle_bind{ 1u << 1 };
		inline constexpr std::uint32_t hold_binds{ 1u << 2 };
		inline constexpr std::uint32_t value_bind{ 1u << 3 };
		inline constexpr std::uint32_t places{ 1u << 4 };
	}

	// a tool's row: the tools that act only when used get rows that
	// do what their bind does, so the menu works with nothing bound. A
	// toggle row shows the tool's state (m_state) and switching it runs the
	// tool's action (m_act with 0), as the bind does; its setting is only
	// the row's place, never read. Any row can carry buttons too, which run
	// m_act with their index (Save and Load beside a slot row); a toggle
	// setting's row without m_state is buttons only, with no switch (the
	// LiveSplit import's; Enter presses its first button). A button
	// can be text (m_labels) in place of an icon; m_shown hides the row
	// while it has nothing to do, m_second_shown its second button, and
	// m_note gives its note (an import's date); all are read each frame the page shows,
	// so they only read what their owner keeps. Tool rows have no Reset
	// and no bind menu: the tool's own bind is on Controls.
	inline constexpr std::size_t max_row_actions{ 2 };

	struct row_tool_t {
		const char* m_setting{ };
		bool ( *m_state )( void* context ){ };  // a toggle's: the tool is on; null for a row with buttons only
		void ( *m_act )( void* context, std::int32_t action ){ };
		void* m_context{ };

		const char* m_icons[ max_row_actions ]{ };  // a button's icon file in the theme's icons ("save"); null for none
		const char* m_tips[ max_row_actions ]{ };
		const char* m_labels[ max_row_actions ]{ };  // a text button ("Undo") in place of an icon; null for none
		bool ( *m_shown )( void* context ){ };       // null: always listed
		const char* ( *m_note )(void* context){ };   // null or "": the row's own note

		// the second button shows only while this says so (an import's
		// Undo, while there is an import); null: always.
		bool ( *m_second_shown )( void* context ){ };
	};

	// one row as RML binds it (plain fields, fixed buffers).
	// where it is in the list, and what it is.
	struct row_t {
		std::int32_t m_id;      // the setting id; -1 for headings
		std::int32_t m_index;   // its place in the list, for reset_section( index )
		std::int32_t m_anchor;  // a heading the navigation lists: that section's index; -1 for other rows
		std::int32_t m_kind;    // row_kind_t
		std::int32_t m_type;    // setting_type_t, settings only

		// how it stands.
		bool m_on;         // a toggle's value
		bool m_capturing;  // a key row waiting for a key
		bool m_conflict;   // a key row sharing its key with another
		bool m_locked;     // its row state locks it (set_row_state): shown greyed, edits refused
		bool m_menu;       // it has a menu (set_row_menu): right-click or Shift+Enter
		bool m_changed;    // a setting: its value isn't its default; a heading: a row under it isn't
		bool m_focused;    // the keyboard's row (focus), while the keyboard is in use

		// its value as a number.
		float m_number;
		float m_minimum;
		float m_maximum;

		// its texts.
		char m_label[ 64 ];
		char m_description[ 192 ];
		char m_value[ 512 ];  // the value as text (text, key, numbers; a choice's label); room for a list
		char m_range[ 48 ];   // a number's range ("0 to 1000"), the same on every number row
		char m_note[ 160 ];   // conflict or row state note; a heading's note (set_heading_state)
		char m_button[ 32 ];  // a heading's button (set_heading_button); empty for none
		char m_tag[ 96 ];     // its values by place ("CM: 60 · +2", set_row_menu); empty for none
		char m_image[ 48 ];   // a heading's picture source (set_heading_image); empty for none

		// a game page's client rows (set_page_slots): the part of the page it
		// shows in, and the navigation section it counts as (-1: the game's
		// own section it joined, whose heading the page shows).
		std::int32_t m_seg;
		std::int32_t m_place;

		// a tool's row (set_row_tool): it has no Reset, and these buttons.
		bool         m_tool;
		std::int32_t m_actions;  // how many buttons
		char         m_action_icon0[ 48 ];
		char         m_action_icon1[ 48 ];
		char         m_action_tip0[ 48 ];
		char         m_action_tip1[ 48 ];
		char         m_action_label0[ 32 ];  // a text button's label; "" for an icon
		char         m_action_label1[ 32 ];

		// a colour row (SettingsModel::colour_format): its swatch's colour
		// as "#RRGGBBAA", whatever the value's own format.
		bool m_colour;
		char m_swatch[ 12 ];

		bool is( row_kind_t kind ) const noexcept {
			return m_kind == static_cast< std::int32_t >( kind );
		}
	};

	// where a game page shows one of its client sections: the part of the
	// page (0, or 1 after the page's own sections past the join point) and
	// the section's place in the navigation, -1 for a section that joins one
	// of the game's own, so it has no heading of its own.
	struct page_slot_t {
		std::int32_t m_seg;
		std::int32_t m_place;
	};

	// one entry under the page in the navigation: a section of the client's
	// own settings, or a mod with all of its sections.
	struct section_t {
		std::int32_t m_index;  // its place on the page, for select( index )
		std::int32_t m_row;    // its heading's row
		char         m_label[ 48 ];
	};

	// one of the list's pages (settings_layout.h) that has rows.
	struct list_page_t {
		std::int32_t m_index;  // its place among them, for select_page( index )
		char         m_id[ 32 ];
		char         m_label[ 32 ];
	};

	class SettingsModel {
	public:
		// generous: every client setting plus a few mods' worth.
		static constexpr std::size_t max_rows{ 256 };
		static constexpr std::size_t max_sections{ 32 };
		static constexpr std::size_t max_heading_buttons{ 10 };
		static constexpr std::size_t max_heading_images{ 2 };
		static constexpr std::size_t max_row_tools{ 10 };

		// game_pages: the model of the game's own pages' client rows
		// (layout_page_t::m_game), which shows one of them by id
		// (show_page) and no rows for one without; else the list's, which
		// leaves those out.
		explicit SettingsModel( Config& config, bool game_pages = false );

		// rebuilds the pages, the page's sections and its rows from the
		// config, the selected page and the capture state.
		void rebuild( );

		// the pages with rows, in the navigation's order (settings_layout.h).
		const list_page_t* pages( ) const noexcept {
			return m_pages.data( );
		}

		std::size_t page_count( ) const noexcept {
			return m_page_count;
		}

		// the page shown: all of its sections, one under the other; -1 for
		// none.
		std::int32_t page( ) const noexcept {
			return m_page;
		}

		// shows a page, its first section highlighted and in view at once.
		// false out of range. By its id: false for a page without rows,
		// which a game pages' model shows as no rows. On Mods, owner (a mod's
		// id) shows that mod's rows only, as the Mods page does;
		// null shows every mod's.
		bool select_page( std::size_t page );
		bool show_page( const char* id, const char* owner = nullptr );

		// whether a mod (its id) has rows, so the Mods page offers its settings.
		bool has_rows( const char* owner ) const;

		// a game page's client sections' slots, by section index, before
		// show_page; each row carries its section's (row_t::m_seg).
		void set_page_slots( const page_slot_t* slots, std::size_t count ) noexcept;

		// highlights a section of the page and asks the list to scroll to
		// it (jump_serial), smoothly unless instant. false out of range.
		bool select( std::size_t section, bool instant = false );

		// the section the list's scroll shows (the scroll spy): the
		// highlight follows it, nothing scrolls. false when it changed nothing.
		bool spied( std::size_t section );

		// shows the page and section that list a setting (a mod's for a
		// mod's setting) and asks the list to bring its row into view.
		// false for one the list doesn't show.
		bool reveal( setting_id_t setting );

		// the highlighted section.
		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		// what the list scrolls to (select, select_page, reveal): a section's
		// heading at the top, and a row kept in view under it (-1 for none),
		// at once (instant) or smoothly. each request has a new serial.
		std::int32_t jump_section( ) const noexcept {
			return m_jump_section;
		}
		std::int32_t jump_row( ) const noexcept {
			return m_jump_row;
		}
		std::int32_t jump_serial( ) const noexcept {
			return m_jump_serial;
		}
		bool jump_instant( ) const noexcept {
			return m_jump_instant;
		}

		// every row a page shows, for the search, section by section
		// in the navigation's order: its label, description, section (a mod's
		// name for a mod's) and name, with the setting id as the item.
		void search_entries( std::size_t page, search_add_fn_t add, void* sink ) const;

		// the same for a layout page by its id, shown or not: a game page's
		// client rows, in the order the page lists them.
		void search_entries( const char* id, search_add_fn_t add, void* sink ) const;

		const section_t* sections( ) const noexcept {
			return m_sections.data( );
		}

		// the live count RML reads; stable address.
		const std::size_t* section_count( ) const noexcept {
			return &m_section_count;
		}

		// edits; each saves the config. false for an unknown id, a wrong
		// type or a value the setting doesn't accept. a choice is set by id.
		// a typed number is moved into its range (a whole one rounded); text
		// that isn't a number is refused.
		bool toggle( setting_id_t setting );
		bool set_value( setting_id_t setting, const char* text );

		// one step down (direction < 0) or up for a number, kept in range;
		// the previous or next entry for a choice, wrapping around.
		bool step( setting_id_t setting, double steps );
		bool reset( setting_id_t setting );

		// a choice setting's list, for its dropdown: the entries offered now
		// (0 for any other setting), each one's label and the current one.
		// choose picks an entry as step( ) does.
		std::size_t choice_count( setting_id_t setting ) const noexcept;
		const char* choice_label( setting_id_t setting, std::size_t index ) const noexcept;
		std::size_t current_choice( setting_id_t setting ) const noexcept;
		bool        choose( setting_id_t setting, std::size_t index );

		// a colour row: a text setting whose default is a hex
		// colour ("#RRGGBB" or "#RRGGBBAA", util/colour.h). Its row shows a
		// swatch that opens the colour picker (ui/elements/colour_picker.h) beside
		// its hex field. colour_format is how its value is stored, none for
		// any other setting. colour reads it (the default while the text
		// isn't a colour) and says whether it has alpha: its own digits, or
		// the setting paired with it (set_colour_alpha). set_colour writes it
		// in its own format, upper case, and the paired alpha, as set_value
		// does; false for no colour row, a locked one or no change.
		colour_format_t colour_format( setting_id_t setting ) const noexcept;
		bool            colour( setting_id_t setting, rgba_t& out, bool& alpha ) const noexcept;
		bool            set_colour( setting_id_t setting, const rgba_t& colour );

		// a "#RRGGBB" colour row that has an alpha all the same: with alpha
		// null, in two more digits of its own, written only while it isn't
		// solid (the crosshair's colours); otherwise in the whole-number
		// setting (0 to 255) alpha names. The picker's alpha strip and A
		// field edit it. Settings by name, found when used. false for a full
		// table.
		bool set_colour_alpha( const char* colour, const char* alpha );

		// the bind editor: capture waits for the next key on one key setting;
		// Escape cancels, anything else the engine can bind is taken.
		bool begin_capture( setting_id_t setting );
		bool capture_key( std::int32_t engine_code );

		void cancel_capture( );
		bool capturing( ) const noexcept {
			return m_capturing != invalid_setting;
		}

		// unbind a key setting.
		bool clear_key( setting_id_t setting );

		// whether a setting's value differs from its default.
		bool changed_from_default( setting_id_t setting ) const;

		// every setting under the heading at this row (a section's, or a
		// mod's with all its sections) back to its default; locked rows stay.
		// false for a row that is no heading, or when nothing changed.
		bool reset_section( std::size_t heading );

		// the Session settings panel's rows read and write through this:
		// a row that is not saved keeps its value there (SessionRows). null: every
		// row is the config's own.
		void set_session( SessionRows* session ) noexcept {
			m_session = session;
		}

		// where the player is, for the Session settings panel's sections and
		// rows: each shows only where it applies. Every one shows
		// until it is set. The caller rebuilds.
		void set_where( const session_where_t& where ) noexcept {
			m_where = where;
		}
		const session_where_t& where( ) const noexcept {
			return m_where;
		}

		// what a number or switch row stands at: this session's value, else the saved one.
		double stored( setting_id_t setting ) const noexcept;

		// the keyboard: one setting row has the focus, kept by its
		// setting across rebuilds. move_focus goes to the previous (< 0) or
		// next setting row, staying at the ends; with none focused (or the
		// focused one gone) it takes the first. focus_edge takes the first
		// (< 0) or last. showing_focus is whether the keyboard is in use, so
		// the row shows its ring; the mouse ends it (set_focus with false).
		// focus_section takes a section's first row.
		bool move_focus( std::int32_t direction );
		bool focus_edge( std::int32_t direction );
		bool focus_section( std::size_t section );

		void         set_focus( setting_id_t setting, bool shown );
		setting_id_t focused( ) const noexcept {
			return m_focus;
		}
		bool showing_focus( ) const noexcept {
			return m_focus_shown;
		}

		const row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		// the page's rows.
		const std::size_t* row_count( ) const noexcept {
			return &m_count;
		}

		// the live count RML reads; stable address: the page's rows, then
		// blank ones (row_kind_t::none) up to the most a page had, so a page
		// turn changes the rows in place instead of making and removing
		// them.
		const std::size_t* listed_count( ) const noexcept {
			return &m_listed;
		}

		// a row's state the config doesn't hold, e.g. a feature row
		// that couldn't start: the note under it (replacing the range note)
		// when it writes one, and true to lock it. null for none.
		using row_state_fn_t = bool ( * )( void* context, setting_id_t setting, char* note, std::size_t size );
		void set_row_state( row_state_fn_t row_state, void* context ) noexcept {
			m_row_state         = row_state;
			m_row_state_context = context;
		}

		// whether the row state locks a setting.
		bool locked( setting_id_t setting ) const;

		// a tool's row (row_tool_t), by its setting's name; again for the
		// same setting replaces it, and one with no state and no buttons
		// makes it a plain row again. false for a full table.
		bool set_row_tool( const row_tool_t& tool );
		// runs a tool row's action: a toggle's (0) or a button's; false for
		// a row without one or a locked row.
		bool act( setting_id_t setting, std::int32_t action );
		// a tool toggle shows another state than its tool has now (its bind
		// ran): the caller rebuilds and publishes. Reads each tool's state,
		// so only while the rows show.
		bool tools_changed( ) const;
		// a toggle row's state: a tool's, else the value it stands at.
		bool on( setting_id_t setting ) const;
		// a row of buttons only (row_tool_t): Enter runs its first, the arrows nothing.
		bool buttons_only( setting_id_t setting ) const;

		// a heading's note, shown once under it for the whole section
		// (the Crosshair section is locked while a map is loaded):
		// written to note, left empty for none. null for no notes.
		using heading_state_fn_t = void ( * )( void* context, const char* section, char* note, std::size_t size );
		void set_heading_state( heading_state_fn_t heading_state, void* context ) noexcept {
			m_heading_state         = heading_state;
			m_heading_state_context = context;
		}

		// a row's menu: what it offers (row_offer bits, 0 for no
		// menu) and the tag it shows. null for no menus.
		using row_menu_fn_t = std::uint32_t ( * )( void* context, setting_id_t setting, char* tag, std::size_t size );
		void set_row_menu( row_menu_fn_t row_menu, void* context ) noexcept {
			m_row_menu         = row_menu;
			m_row_menu_context = context;
		}

		// what a row's menu offers; 0 without one. tag: its values by place
		// ("CM: 60 · +2"), empty for none.
		std::uint32_t offers( setting_id_t setting ) const;
		std::uint32_t offers( setting_id_t setting, char* tag, std::size_t size ) const;

		// a button on the heading of the section with this name, which
		// carries it as m_button; setting a section again replaces its
		// label, an empty one takes the button away. false for a full table.
		bool set_heading_button( const char* section, const char* label );

		// a picture under the heading of the section with this label, a
		// runtime image's source (ui_images.h), which the heading carries as
		// m_image: the Crosshair section's live preview. setting a
		// section again replaces it, an empty source takes it away. false
		// for a full table.
		bool set_heading_image( const char* section, const char* source );

		// a switch or number row's value as the row shows it: On or Off, or
		// the number without trailing zeros. stepped is the value a step
		// from it gives (row_steps.h), and typed a number typed for it, both
		// kept in the row's range as the row keeps its own; typed is false
		// for text that is no number.
		static std::string value_text( const setting_info_t& info, double value );
		static double      stepped( const setting_info_t& info, double value, double steps ) noexcept;
		static bool        typed( const setting_info_t& info, const char* text, double& value );

		// a value the client remembers (setting_store_t::state) has no row.
		// a dotted name ("mods.<id>") belongs to a Settings page, which shows
		// it itself (SettingsScreen::add_page), or to a tool such as the HUD
		// layout editor (hud.<layout>.<id>); the list leaves it out, and a
		// HUD element's settings from before the layouts, and the
		// client's key settings: its keys are game binds on the Controls page.
		static bool listed( const setting_info_t& info ) noexcept;

	private:
		// a section entry's owner, and its section ("" for a whole mod).
		struct section_key_t {
			std::string m_owner;
			std::string m_section;
			bool        m_session{ };  // a section of the Session settings panel (session_rows.h)
		};

		// the pages, and the sections of a layout page, in order.
		void                         build_pages( );
		std::vector< section_key_t > sections_on( std::size_t layout ) const;
		std::vector< section_key_t > panel_sections( ) const;
		std::vector< section_key_t > mod_sections( ) const;
		std::vector< section_key_t > client_sections( std::size_t layout ) const;
		std::vector< std::string >   sections_of( const std::string& owner ) const;  // a mod's
		const char*                  owner_label( const std::string& owner ) const;
		bool                         in_section( const setting_info_t& info, const section_key_t& key ) const;
		void                         entries_on( std::size_t layout, search_add_fn_t add, void* sink ) const;

		// a section's rows.
		void add_section( const section_key_t& key );
		void add_settings( const section_key_t& key );
		void add_panel_settings( const section_key_t& key );
		void add_group( const row_group_t& group, const section_key_t& key );
		void place_slot_rows( );
		void blank_rows( );  // the listed rows after the page's

		// a row of the Session settings panel: its setting, and whether it shows where the player is, under
		// a switch that is on (null: no switch above it).
		setting_id_t session_setting( const session_row_t& row ) const;
		bool         session_row_shown( const session_row_t& row ) const;
		bool         follows_shown( const session_row_t* row ) const;

		// one row: settings_model_rows.cpp.
		void add_heading( row_kind_t kind, const char* label, const char* name, std::int32_t anchor );
		void add_setting( setting_id_t setting, const setting_info_t& info );
		void fill_value( row_t& row, setting_id_t setting, const setting_info_t& info ) const;
		void fill_number( row_t& row, setting_id_t setting, const setting_info_t& info ) const;
		void note_same_key( row_t& row, setting_id_t setting, std::int32_t code ) const;
		void fill_tool( row_t& row, const row_tool_t& tool ) const;
		bool tool_changed( const row_t& row ) const;
		void mark_headings_changed( );

		// what an edit does: a switch or number row's new value, saved unless it is a session row's, and the
		// rows again. settings_model_edits.cpp.
		bool               put( setting_id_t setting, double value );
		bool               changed( bool result );
		static std::size_t offered_count( const setting_info_t& info ) noexcept;

		// where the list scrolls to, and the keyboard's row.
		void         jump( std::int32_t section, std::int32_t row, bool instant );
		void         mark_focus( );
		std::int32_t row_of_setting( setting_id_t setting ) const noexcept;  // -1 for none

		Config&         m_config;
		SessionRows*    m_session{ };
		session_where_t m_where{ true, true, true, true };
		bool            m_game_pages{ };

		// the rows, and how many the list keeps.
		std::array< row_t, max_rows > m_rows{ };
		std::size_t                   m_count{ };
		std::size_t                   m_listed{ };

		// the pages, the one shown, by its place and kept by id so it survives new settings, and its one
		// mod.
		std::array< list_page_t, layout_page_count > m_pages{ };
		std::array< std::size_t, layout_page_count > m_layouts{ };  // each shown page's place in layout_pages
		std::size_t                                  m_page_count{ };
		std::int32_t                                 m_page{ };
		std::string                                  m_page_id;
		std::string                                  m_owner;  // empty for every mod

		// the page's sections, and the highlighted one, kept by name so it survives new settings.
		std::array< section_t, max_sections >     m_sections{ };
		std::array< section_key_t, max_sections > m_keys{ };
		std::array< page_slot_t, max_sections >   m_slots{ };
		std::size_t                               m_slot_count{ };
		std::size_t                               m_section_count{ };
		std::int32_t                              m_selected{ };
		section_key_t                             m_selection{ };

		// what the list scrolls to.
		std::int32_t m_jump_section{ };
		std::int32_t m_jump_row{ -1 };
		std::int32_t m_jump_serial{ };
		bool         m_jump_instant{ };

		// the key row that waits for a key, and the keyboard's row.
		setting_id_t m_capturing{ invalid_setting };
		setting_id_t m_focus{ invalid_setting };
		bool         m_focus_shown{ };

		// what the config doesn't hold: a row's state, a heading's note and a row's menu.
		row_state_fn_t     m_row_state{ };
		void*              m_row_state_context{ };
		heading_state_fn_t m_heading_state{ };
		void*              m_heading_state_context{ };
		row_menu_fn_t      m_row_menu{ };
		void*              m_row_menu_context{ };

		// the tools' rows, and each one's m_shown at the last rebuild.
		std::array< row_tool_t, max_row_tools > m_tools{ };
		std::size_t                             m_tool_count{ };
		std::array< bool, max_row_tools >       m_tool_shown{ };

		// colours that have an alpha (set_colour_alpha).
		struct colour_alpha_t {
			char m_colour[ 48 ];
			char m_alpha[ 48 ];  // "": the colour's own digits
		};

		static constexpr std::size_t                    max_colour_alphas{ 4 };
		std::array< colour_alpha_t, max_colour_alphas > m_colour_alphas{ };
		std::size_t                                     m_colour_alpha_count{ };

		const colour_alpha_t* colour_alpha( setting_id_t setting ) const noexcept;        // null for none
		setting_id_t          paired_alpha( const colour_alpha_t* pair ) const noexcept;  // invalid_setting for none

		// the tool row of a setting; null for none.
		const row_tool_t* tool( setting_id_t setting ) const noexcept;

		// a section's label and its heading's button.
		struct heading_button_t {
			char m_section[ 48 ];
			char m_label[ 32 ];
		};
		std::array< heading_button_t, max_heading_buttons > m_buttons{ };

		// a section's label and its heading's picture.
		struct heading_image_t {
			char m_section[ 48 ];
			char m_source[ 48 ];
		};
		std::array< heading_image_t, max_heading_images > m_images{ };
	};
}
