#pragma once

#include "callback.h"
#include "component.h"
#include "game_options_model.h"
#include "key_map_screen.h"
#include "settings/settings_layout.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Keys & mouse in Settings (screens/game_options/game_options.rml): the key map, the Mouse and Movement rows, which
// are Settings' own, and the player's custom actions (custom_actions/custom_actions_page.h). the game's values on
// the other pages come from the same model (settings/game_rows.h). all calls on the game thread.
namespace p2sr::game_options {
	// what the page doesn't hold itself: the settings behind Your keys, and its last section.
	struct owners_t {
		// a Settings row's id by its setting's name; invalid_setting for none.
		setting_id_t ( *m_setting )( void* context, const char* name );

		// the custom actions: their matches for the search, which carry their ids, and one opened by its id.
		void ( *m_action_entries )( void* context, std::int32_t section, settings::search_add_fn_t add, void* sink );
		bool ( *m_show_action )( void* context, std::int32_t id );

		// the page opened, so they read their rows again; and Escape, which first ends what is open in them: true
		// when something was.
		void ( *m_actions_opened )( void* context );
		bool ( *m_actions_escape )( void* context );

		// an action's steps in words, for the key map.
		std::string ( *m_action_steps )( void* context, std::uint32_t id );

		void* m_context;
	};

	class GameOptionsScreen : public SelfAdding< GameOptionsScreen, Component > {
	public:
		static constexpr const char* document  = "screens/game_options/game_options.rml";
		static constexpr const char* page_id   = settings::layout_pages[ settings::controls_page ].m_id;
		static constexpr const char* title     = settings::layout_pages[ settings::controls_page ].m_label;
		static constexpr const char* screen_id = "game_options_controls";

		// the page's sections: the keys, then Settings' own, then the custom actions.
		static constexpr std::int32_t key_section{ 0 };
		static constexpr std::int32_t first_settings_section{ 1 };

		GameOptionsScreen( );
		~GameOptionsScreen( ) override;

		void install( ) override;
		void first_frame( ) override;

		// registers the screen and the model, adds the page to Settings and the values to its rows; false when the UI
		// or Settings refused any of it.
		bool install( const sources_t& sources, Ui& ui, settings::SettingsScreen& settings );
		void remove( ) override;

		// reads the game's values and makes the rows before any page opened, so the documents, loaded ahead, have
		// them. opening a page reads the values again.
		void fill( );

		bool open( );
		void close( );

		// a Settings row's bind picked from its menu, or a custom action's Set key: the page opens, or
		// stays, and scrolls to Your keys, where the bind's entry waits for a key at the top. false for a
		// command that is neither, or no page.
		bool capture_setting_bind( const char* command );

		void set_owners( const owners_t& owners ) noexcept {
			m_owners = owners;
		}

		// a Your keys entry's Go to: opens what set up the key's first job that has a place, as a search
		// match opens it: a key row, a Settings row or a custom action. false when it has none.
		bool go_to( std::size_t option );

		// takes a Settings row's bind command off every key, for the row
		// menu's Remove; false when no key had it.
		bool clear_setting_bind( const char* command );

		// the key map as a picture, or as rows.
		void show_map( bool map );

		bool map_shown( ) const noexcept;

		KeyMapScreen& key_map( ) noexcept {
			return m_key_map;
		}

		// "Only in" on the custom actions' page: the action's keys go with it, and Undo takes it back.
		bool set_action_condition( std::uint32_t action, settings::condition_t condition );

		// a number bind's key going down or up, for a game option; false for a name that is none.
		bool press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed );

		// scrolls to one section, where the keyboard goes on, and ends a search.
		bool select_section( std::int32_t section );

		// a match of Settings' search: the page opens at a section, with its row in view and highlighted until the
		// page shows something else or a key goes on from it; a custom action's opens its editor. false for no page.
		bool reveal( std::int32_t section, std::int32_t item );

		// the custom actions' section, the page's last.
		std::int32_t action_section( ) const noexcept;

		// the highlighted key row; -1 for none.
		std::int32_t highlight( ) const noexcept {
			return m_highlight;
		}

		bool showing( ) const noexcept;

		// p2sr_options, for scripted checks in the game (tests/game/options.cfg): refresh, check,
		// set <variable> <value>, bind <command> <key>, unbind <command> <key>, clear <command> and
		// keys <command>. arguments counts the command itself, as the console's does.
		void command( int count, const char* const* arguments, print_fn_t print, void* context );

		const GameOptionsModel& model( ) const noexcept {
			return m_model;
		}

		// a custom action's step reads and sets an option through the model
		// (custom_actions/step_rows.h), as its row's own controls do.
		GameOptionsModel& model( ) noexcept {
			return m_model;
		}

		// a key on the page. the arrows, Enter and Delete work the focused row as on Settings' list, Page Up and Page
		// Down go through the sections and pages, Ctrl+Z undoes.
		void key( std::int32_t key, bool shift, bool control );

		// the page's button Restore defaults: the keys and Settings' own rows, as one edit for Undo.
		void on_restore( );

		// the mouse pressed a key row: the keyboard's focus moves there without its ring.
		void press_row( std::int32_t option );

		// the page's data model, as Settings' navigation knows it.
		ui_model_t handle( ) const noexcept {
			return m_handle;
		}

		// the focused key row; -1 for none.
		std::int32_t focus( ) const noexcept {
			return m_focus;
		}

		// the client's old key settings become game binds, once a session, as its first level starts.
		void move_old_keys( );

	private:
		// -- in the client (game_options_client.cpp) --

		sources_t   client_sources( ) const;
		bool        video_mode( video_mode_t& mode ) const;
		void        option_changed( const char* variable, float value );
		bool        setting_text( const char* setting, const char*& label, const char*& description ) const;
		const char* setting_section( const char* setting ) const;

		bool m_old_keys_moved{ };

		// -- the page --

		// options_command.cpp: p2sr_options, for tests.
		// page_setting_binds.cpp: the keys of the client's own settings.

		// install's parts.
		bool bind_model( );
		void bind_page_events( model_binder_t& bind );
		void bind_key_events( model_binder_t& bind );
		bool install_map( );
		bool add_to_settings( );

		// the page's events: each edits the model, then the page shows it.
		void on_capture( std::size_t option );
		void on_clear( std::size_t option );
		void on_reset( std::size_t option );
		void on_undo( );
		bool undoes_rows_only( ) const noexcept;
		void on_undo_over( );
		void on_remove( std::size_t option, std::int32_t code );
		void on_remove_other( std::size_t option, std::size_t index );
		void on_captured( const char* const* arguments, std::size_t count );
		void on_cancel( );

		// the key map: what it asks of the page.
		void        map_changed( );
		void        refresh_actions( );
		void        list_from_map( );
		void        edit_action( std::uint32_t action );
		std::string steps_of( std::uint32_t action );

		// the model changed: the document shows it. publish_opened shows only what opening the page changes.
		void publish( );
		void publish_opened( );
		void prepare( );

		// the keyboard: page_keys.cpp. what takes the keys before the rows, what Escape ends, and the focus, which is
		// on a key row or on one of Settings'.
		bool busy( ) const noexcept;
		void row_key( std::int32_t key, bool shift );
		void escape( );
		void move_focus( std::int32_t direction );
		void focus_edge( bool last );
		void focus_section( std::int32_t section );
		bool settings_focused( ) const noexcept;
		void take_highlight( );
		void clear_focused( );

		// the next (1) or previous (-1) section, past the page's ends to the next page.
		void turn( std::int32_t direction );

		// a press on one of Settings' rows: the keyboard's focus is there now.
		void press_settings_row( setting_id_t setting );

		// a key row (null for none), and the page opened there, as a search match is.
		const option_row_t* row_of( std::int32_t option ) const noexcept;
		bool                go_to_setting( const std::string& name );

		// the page's document was shown: its values, and the display's sizes once they are known.
		void opened( );
		void left( );
		void read_display_sizes( );

		// capture_setting_bind's bind: its row in Your keys, scrolled to and waiting for a key.
		void take_pending_bind( );

		// the page's rows for Settings' search.
		void search_entries( settings::search_add_fn_t add, void* sink );

		// p2sr_options' answer to one command.
		std::string run_command( const std::string& verb, int count, const char* name, const char* value );

		GameOptionsModel          m_model;
		KeyMapScreen              m_key_map{ m_model };
		owners_t                  m_owners{ };
		Ui*                       m_ui{ };
		settings::SettingsScreen* m_settings{ };
		ui_model_t                m_handle{ invalid_model };

		// bound: the section highlighted, and where the list scrolls, are the navigation's.
		bool         m_capturing{ };
		bool         m_map_view{ true };  // the key map is the picture, not the rows
		std::int32_t m_highlight{ -1 };

		// the keyboard's focus (an option id, -1 for none), and whether its ring shows: after a key moved
		// it, not after a click.
		std::int32_t m_focus{ -1 };
		bool         m_focus_shown{ };

		// the undo bar; the flip starts its countdown over (a new animation name restarts it), once per new edit.
		std::uint32_t m_undo_serial{ };
		bool          m_undo_shown{ };
		bool          m_undo_flip{ };
		bool          m_rows_only{ };  // the last Restore defaults changed no key
		bool          m_undo_over{ };  // its time ran out: Ctrl+Z still takes key edits back
		char          m_undo_text[ 96 ]{ };

		// capture_setting_bind's bind, until the page shows.
		char m_pending_bind[ 96 ]{ };

		// the rows as the document last read them.
		std::vector< option_row_t > m_shown_rows;
	};
}
