#pragma once

#include "callback.h"
#include "dropdown.h"
#include "game_options_model.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the Video, Audio, Controls and Binds pages in Settings (#142, #424): one document
// (screens/game_options/game_options.rml) added as a screen per page, all
// bound to the "game_options" data model. Values are read when a page opens
// and nothing runs while the pages are closed. All calls on the game thread.
namespace p2sr::game_options {
	class GameOptionsScreen {
	public:
		static constexpr const char* document = "screens/game_options/game_options.rml";

		// per page: its id in Settings' navigation, its screen and its title.
		static constexpr const char* page_ids[ page_count ]{ "video", "audio", "controls", "binds" };
		static constexpr const char* screen_ids[ page_count ]{ "game_options_video", "game_options_audio", "game_options_controls", "game_options_binds" };
		static constexpr const char* titles[ page_count ]{ "Video", "Audio", "Controls", "Binds" };

		GameOptionsScreen( ) = default;
		~GameOptionsScreen( );
		GameOptionsScreen( const GameOptionsScreen& )            = delete;
		GameOptionsScreen& operator=( const GameOptionsScreen& ) = delete;

		// registers the screens and the model, and adds the pages to
		// Settings; false when the UI or Settings refused any of it.
		bool install( const sources_t& sources, Ui& ui, settings::SettingsScreen& settings );
		void remove( );

		// opens a page, reading every value first.
		bool open( page_t page );

		// closes whichever page shows.
		void close( );

		// a Settings row's bind picked from its menu (#609): the Binds page
		// opens at Setting binds with the bind's row waiting for a key.
		// false for a command that isn't a setting bind, or no page.
		bool capture_setting_bind( const char* command );

		// takes a Settings row's bind command off every key, for the row
		// menu's Remove (#655); false when no key had it.
		bool clear_setting_bind( const char* command );

		// a press of a key that switches a game option between two values
		// (#662); false for a name that is none of these pages' numbers.
		bool switch_value( const settings::value_pair_t& pair );

		// shows one sub-section of the page (its index on the page, as the
		// navigation's section( index ) does) and ends a search.
		bool select_section( std::int32_t section );

		// a match of Settings' search (#610): opens a page at a sub-section
		// with an option's row highlighted, until the page shows something
		// else. false for no page.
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

		// the choice rows' dropdown; its owner is the option.
		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

	private:
		// the model changed: the document and the navigation show it.
		void publish( );

		// a page's document was shown: which page it is, and its values.
		void opened( );

		// a page's rows for Settings' search, read as opening it does when
		// no page was open yet; the page's own search is ended.
		void search_entries( page_t page, settings::search_add_fn_t add, void* sink );

		GameOptionsModel          m_model;
		Dropdown                  m_dropdown;
		settings::ValueBind       m_values;
		Ui*                       m_ui{ };
		settings::SettingsScreen* m_settings{ };
		ui_model_t                m_handle{ invalid_model };

		// bound scalars: the page showing and its id, the search and
		// how many of the page's options it lists. the sub-section shown is
		// the navigation's ("subsection", SettingsScreen::bind_navigation).
		std::int32_t m_page{ };
		char         m_page_id[ 16 ]{ "video" };
		char         m_query[ 64 ]{ };
		std::int32_t m_matches{ };
		bool         m_capturing{ };
		std::int32_t m_highlight{ -1 };

		// each page's search source context: this screen and the page.
		struct search_page_t {
			GameOptionsScreen* m_screen;
			page_t             m_page;
		};
		std::array< search_page_t, page_count > m_search_pages{ };

		// capture_setting_bind's bind, until the Binds page shows.
		char m_pending_bind[ 96 ]{ };
	};
}
