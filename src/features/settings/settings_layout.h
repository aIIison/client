#pragma once

#include "config.h"

#include <cstddef>

// where Settings shows each row: its pages by what a player does, the sections on each, and their rows in order.
// a row not named here still shows: at the end of the section it names, else in a section of its own on General.
namespace p2sr::settings {
	struct layout_page_t {
		const char* m_id;         // stable, for the navigation and the sandbox
		const char* m_label;      // as the navigation shows it
		const char* m_group;      // the group the page starts in the navigation; null for one inside it
		bool        m_own{ };     // it has its own document, which shows its rows itself
		bool        m_hidden{ };  // in no navigation: its rows are on another screen, and the search says where
	};

	// the pages, in the navigation's order.
	inline constexpr layout_page_t layout_pages[]{
	    { "video", "Video", "Game" },
	    { "audio", "Audio", nullptr },
	    { "controls", "Keys & mouse", nullptr, true },
	    { "hud", "HUD & crosshair", nullptr },
	    { "challenge_mode", "Challenge mode", "Runs & practice" },
	    { "fullgame", "Full game", nullptr },
	    { "coop", "Coop", nullptr },
	    { "viewsnaps", "Viewsnaps", nullptr, true },
	    { "triggers", "Split triggers", nullptr, true },
	    { "demos", "Demos & boards", nullptr },
	    { "performance", "Performance", "Client" },
	    { "mods", "Mods & modpacks", nullptr, true },
	    { "import", "Import", nullptr },
	    { "general", "General", nullptr },
	    { "session", "Session settings", nullptr, true, true },
	    { "fullgame_screen", "Full game screen", nullptr, true, true },
	};
	inline constexpr std::size_t layout_page_count{ sizeof( layout_pages ) / sizeof( layout_pages[ 0 ] ) };

	// each page's place among them.
	inline constexpr std::size_t video_page{ 0 };
	inline constexpr std::size_t audio_page{ 1 };
	inline constexpr std::size_t controls_page{ 2 };
	inline constexpr std::size_t hud_page{ 3 };
	inline constexpr std::size_t challenge_mode_page{ 4 };
	inline constexpr std::size_t fullgame_page{ 5 };
	inline constexpr std::size_t coop_page{ 6 };
	inline constexpr std::size_t viewsnaps_page{ 7 };
	inline constexpr std::size_t triggers_page{ 8 };
	inline constexpr std::size_t demos_page{ 9 };
	inline constexpr std::size_t performance_page{ 10 };
	inline constexpr std::size_t mods_page{ 11 };
	inline constexpr std::size_t import_page{ 12 };
	inline constexpr std::size_t general_page{ 13 };

	// the Session settings panel's rows (session_rows.h): a page in the style of those with their own document,
	// which the pause menu opens.
	inline constexpr std::size_t session_page{ 14 };
	inline constexpr const char* session_page_id{ "session" };

	// the rows a player sets on the Full game screen, before a run.
	inline constexpr std::size_t fullgame_screen_page{ 15 };

	// how a row shows.
	enum class shown_as_t {
		plain,            // a switch, a list, or an exact number between - and +
		slider,           // a number where a rough value is fine: a slider with a number field
		advanced,         // folded away under the section's Advanced row
		advanced_slider,  // both
	};

	// one row, by its setting's name or, for the game's own, its cvar.
	struct layout_row_t {
		const char* m_name;
		shown_as_t  m_shown_as{ };
		const char* m_old_names{ };  // what it was called before, which the search still finds; null for nothing
	};

	struct layout_section_t {
		const char*         m_id;  // unique: heading buttons, notes and pictures go by it
		std::size_t         m_page;
		const char*         m_label;
		const char*         m_advanced;  // what its Advanced row says is in it; null for none
		const layout_row_t* m_rows;
		std::size_t         m_row_count;
		const char*         m_where{ };  // on a hidden page, where a player finds its rows; null on any other

		const layout_row_t* begin( ) const noexcept {
			return m_rows;
		}

		const layout_row_t* end( ) const noexcept {
			return m_rows + m_row_count;
		}
	};

	// the sections something else sets a heading button, a note or a picture on.
	inline constexpr const char* hud_section{ "HUD" };
	inline constexpr const char* indicator_section{ "Portal indicator" };
	inline constexpr const char* savestates_section{ "Savestates" };
	inline constexpr const char* tools_section{ "Tools" };
	inline constexpr const char* takeover_section{ "Takeover" };
	inline constexpr const char* updates_section{ "Updates" };

	// the sections of what is set on another screen, not in Settings.
	inline constexpr const char* run_section{ "Run" };
	inline constexpr const char* recorded_partner_section{ "Recorded partner" };
	inline constexpr const char* fullgame_run_section{ "Full game run" };

	// the row that restarts the game with or without instant savestates.
	inline constexpr const char* instant_savestates_row{ "tool_instant_savestates" };

	// every section, page by page in the navigation's order.
	const layout_section_t* layout_sections( std::size_t& count ) noexcept;

	// a section by its id, and the row a setting has with its section; null for one the layout doesn't name.
	const layout_section_t* find_section( const char* id ) noexcept;
	const layout_row_t*     find_layout_row( const char* name, const layout_section_t** section = nullptr ) noexcept;

	// a page's place in the navigation by its id; layout_page_count for none.
	std::size_t layout_page( const char* id ) noexcept;

	// the id of the section a client row shows in, on Settings' own pages or, for a row only the Session settings
	// panel has, there. a row the layout doesn't name keeps its own section's.
	const char* shown_section( const setting_info_t& info ) noexcept;

	// a section's name as its heading shows it: its id for one the layout doesn't name.
	const char* section_label( const char* id ) noexcept;

	// the page a client row shows on.
	std::size_t shown_page( const setting_info_t& info ) noexcept;

	// a row none of Settings' own pages shows: it is on a hidden one.
	bool off_settings( const setting_info_t& info ) noexcept;

	// the page a section sits on: general_page for one the layout doesn't name.
	std::size_t section_page( const char* id ) noexcept;

	// settings.ini's order (Config::set_file_order): a client setting under its page's id, after a comment with its
	// section, in the order Settings lists them. false for a mod's.
	bool file_place( void* context, const setting_info_t& info, setting_file_place_t& place ) noexcept;
}
