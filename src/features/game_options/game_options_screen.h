#pragma once

#include "callback.h"
#include "elements/dropdown.h"
#include "game_options_model.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// the Video, Audio and Controls pages in Settings: one document
// (screens/game_options/game_options.rml) added as a screen per page, all
// bound to the "game_options" data model. Values are read when a page opens
// and nothing runs while the pages are closed. A page lists the client's own
// rows of its sections after the game's options: Settings shows them
// as on its list (SettingsScreen::show_page_rows), this page keeps their
// places in its sub-sections, its keyboard's order and its search. All calls
// on the game thread.
namespace p2sr::game_options {
	// where Your keys' Go to finds what these pages don't show.
	struct owners_t {
		// a Settings row's id by its setting's name; invalid_setting for none.
		setting_id_t ( *m_setting )( void* context, const char* name );

		// the Custom actions page, editing that action; false for none.
		bool ( *m_action )( void* context, std::uint32_t id );

		void* m_context;
	};

	class GameOptionsScreen {
	public:
		static constexpr const char* document = "screens/game_options/game_options.rml";

		// per page: its id in Settings' navigation, its screen and its title.
		static constexpr const char* page_ids[ page_count ]{ "video", "audio", "controls" };
		static constexpr const char* screen_ids[ page_count ]{ "game_options_video", "game_options_audio",
		                                                       "game_options_controls" };
		static constexpr const char* titles[ page_count ]{ "Video", "Audio", "Controls" };

		GameOptionsScreen( ) = default;
		~GameOptionsScreen( );
		GameOptionsScreen( const GameOptionsScreen& )            = delete;
		GameOptionsScreen& operator=( const GameOptionsScreen& ) = delete;

		// registers the screens and the model, and adds the pages to
		// Settings; false when the UI or Settings refused any of it.
		bool install( const sources_t& sources, Ui& ui, settings::SettingsScreen& settings );
		void remove( );

		// reads the game's values and makes the rows before any page opened,
		// so the pages' documents, loaded ahead, have them. Opening a
		// page reads the values again.
		void fill( );

		// opens a page, reading every value first.
		bool open( page_t page );

		// closes whichever page shows.
		void close( );

		// a Settings row's bind picked from its menu, or a custom
		// action's Set key: Controls opens, or stays, and scrolls
		// smoothly to Your keys, where the bind's entry waits for a
		// key at the top. false for a command that is neither, or no page.
		bool capture_setting_bind( const char* command );

		void set_owners( const owners_t& owners ) noexcept {
			m_owners = owners;
		}

		// a Your keys entry's Go to: the row or custom action that
		// set up the key's first job that has one, as a search match opens
		// it: a game bind's row on Controls, a setting bind's row on
		// Settings' list or the page that shows it, a custom action on its
		// page. false when it has none.
		bool go_to( std::size_t option );

		// takes a Settings row's bind command off every key, for the row
		// menu's Remove; false when no key had it.
		bool clear_setting_bind( const char* command );

		// a number bind's key going down or up, for a game option;
		// false for a name that is none of these pages' numbers.
		bool press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed );

		// scrolls the page's list to one sub-section (its index on the
		// page, as the navigation's section( index ) does), where the
		// keyboard goes on, and ends a search.
		bool select_section( std::int32_t section );

		// a match of Settings' search: opens a page scrolled to a
		// sub-section with an option's row in view and highlighted, until the
		// page shows something else. false for no page.
		bool reveal( page_t page, std::int32_t section, std::int32_t option );

		// the highlighted option; -1 for none.
		std::int32_t highlight( ) const noexcept {
			return m_highlight;
		}

		// whether one of the pages shows.
		bool showing( ) const noexcept;

		// p2sr_options, for scripted checks in the game (tests/game/options.cfg):
		//   refresh                       read every value, as opening a page does
		//   check                         print how many shown values differ from the game's
		//   set <variable> <value>        change an option as typing on the page does (volumes in %)
		//   bind <command> <key>          add a key to an action as pressing it on the page does
		//   unbind <command> <key>        take one key off an action, as its remove does
		//   clear <command>               unbind an action
		//   keys <command>                print the keys of an action
		// arguments counts the command itself, as the console's does.
		void command( int count, const char* const* arguments, print_fn_t print, void* context );

		const GameOptionsModel& model( ) const noexcept {
			return m_model;
		}

		// a custom action's step reads and sets an option through the model
		// (custom_actions/step_rows.h), as the page's own controls do.
		GameOptionsModel& model( ) noexcept {
			return m_model;
		}

		// the choice rows' dropdown; its owner is the option.
		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

		// a key on a page, as the page hands it over: Up and Down move
		// the focus between the page's rows (Home and End to its ends), Left
		// and Right change the focused row's value, Enter or Space toggles
		// it, opens its list or waits for a key, Delete resets it (clears a
		// key row), Shift+Enter opens a number's Key & conditions (a client
		// row's menu, as on Settings' list), Page Up
		// and Page Down scroll to the previous or next sub-section and on to
		// the pages around, Ctrl+Z undoes. Shift steps a number by ten. While a new
		// video mode is on trial Enter keeps it and Escape goes back; Escape
		// otherwise leaves the page. Nothing moves while typing in a field.
		void key( std::int32_t key, bool shift, bool control );

		// the mouse pressed a row (button as ui_capture's: 0 left, 1 right):
		// the keyboard's focus moves there without its ring, and the right
		// button opens a number's Key & conditions (the value-bind bar).
		// Other rows have none, and a right press on them does nothing more.
		void press_row( std::int32_t option, std::int32_t button );

		// an option the client keeps in a setting (the FPS cap): its
		// tag opens its values by place under it, or closes them.
		void open_places( std::int32_t option );

		// the value-bind bar Key & conditions opens.
		const settings::ValueBind& values( ) const noexcept {
			return m_values;
		}

		// the pages' data model, as Settings' navigation knows it.
		ui_model_t handle( ) const noexcept {
			return m_handle;
		}

		// the focused row's option id; -1 for none.
		std::int32_t focus( ) const noexcept {
			return m_focus;
		}

	private:
		// install's parts.
		Dropdown::source_t dropdown_source( );
		bool               bind_model( );
		void               bind_value_events( model_binder_t& bind );
		void               bind_page_events( model_binder_t& bind );
		void               bind_key_events( model_binder_t& bind );
		bool               add_to_settings( );

		// the pages' events: each edits the model, then the page shows it.
		void        on_toggle( std::size_t option );
		void        on_step( std::size_t option, double steps );
		void        on_set( std::size_t option, const char* text );
		void        on_capture( std::size_t option );
		void        on_clear( std::size_t option );
		void        on_reset( std::size_t option );
		void        on_restore( );
		void        on_undo( );
		void        on_undo_over( );
		void        on_keep( );
		void        on_revert( );
		void        on_press_row( std::size_t option, std::int32_t button );
		void        set_editing( bool editing );
		void        on_remove( std::size_t option, std::int32_t code );
		void        on_remove_other( std::size_t option, std::size_t index );
		static void on_captured( void* context, const char* const* arguments, std::size_t count );
		void        on_cancel( );

		// the dropdown's; owner is the option.
		bool fill_choices( std::int32_t owner, Dropdown& list );
		void on_choose( std::int32_t owner, std::size_t index );
		void on_direction( std::int32_t owner, std::int32_t direction );

		// key's parts.
		void escape( );
		void move_focus( std::int32_t direction );

		// the model changed: the document and the navigation show it.
		void publish( );
		// a page opened: only what that changes (publish_opened).
		void publish_opened( );
		// the scalars both work out from the model, and the navigation's.
		void prepare( );
		// the place editor changed: the option rows' tags and which has it.
		void publish_places( );
		void read_display_sizes( );

		// the focused row: Left or Right (direction), and Enter.
		void change( std::int32_t direction, bool shift );
		void activate( bool shift );

		// a key on the focused row when it is a client row: Settings acts
		// on it. false for any other row.
		bool client_key( std::int32_t key, bool shift );

		// a press on a client row: the keyboard's focus goes there, without
		// its ring, as on the page's own rows.
		void press_client( setting_id_t setting );

		// the shown page's client rows, as it opens.
		void show_client_rows( );

		// the next (1) or previous (-1) sub-section, past the page's ends
		// to the next page.
		void turn( std::int32_t direction );

		// an option's row on these pages, opened as a search match is.
		bool reveal_option( std::size_t option );

		// how many sub-sections a page has.
		std::int32_t sections_of( std::int32_t page ) const noexcept;

		// a page's document was shown: which page it is, and its values.
		void opened( );

		// capture_setting_bind's bind: its row on Controls, scrolled to and
		// waiting for a key.
		void take_pending_bind( );

		// a page's rows for Settings' search, read as opening it does when
		// no page was open yet.
		void search_entries( page_t page, settings::search_add_fn_t add, void* sink );

		GameOptionsModel          m_model;
		owners_t                  m_owners{ };
		Dropdown                  m_dropdown;
		settings::ValueBind       m_values;
		Ui*                       m_ui{ };
		settings::SettingsScreen* m_settings{ };
		ui_model_t                m_handle{ invalid_model };

		// the page showing; each page's document shows its own (its body's
		// p2sr-screen), so it isn't bound.
		std::int32_t m_page{ };

		// bound scalars. the sub-section highlighted, and where the list
		// scrolls, are the navigation's ("subsection",
		// SettingsScreen::bind_navigation).
		bool         m_capturing{ };
		std::int32_t m_highlight{ -1 };

		// the keyboard's focus (an option id, -1 for none), and whether its
		// ring shows: after a key moved it, not after a click.
		std::int32_t m_focus{ -1 };
		bool         m_focus_shown{ };
		bool         m_editing{ };  // a text field has the focus: its keys are its own

		// the undo bar and the new video mode's trial; each flip starts its
		// countdown over (a new animation name restarts it), once per new
		// edit or mode (the model's serials).
		std::uint32_t m_undo_serial{ };
		std::uint32_t m_trial_serial{ };
		bool          m_undo_shown{ };
		bool          m_undo_flip{ };
		char          m_undo_text[ 96 ]{ };
		bool          m_trial_shown{ };
		bool          m_trial_flip{ };

		// each page's search source context: this screen and the page.
		struct search_page_t {
			GameOptionsScreen* m_screen;
			page_t             m_page;

			void add_entries( settings::search_add_fn_t add, void* sink ) const {
				m_screen->search_entries( m_page, add, sink );
			}
			bool reveal( std::int32_t section, std::int32_t option ) const {
				return m_screen->reveal( m_page, section, option );
			}
		};
		std::array< search_page_t, page_count > m_search_pages{ };

		// capture_setting_bind's bind, until Controls shows.
		char m_pending_bind[ 96 ]{ };

		// the rows and sub-sections as the documents last read them.
		std::vector< option_row_t >     m_shown_rows;
		std::vector< option_section_t > m_shown_sections;
	};
}
