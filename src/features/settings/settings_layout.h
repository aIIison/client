#pragma once

#include "config.h"

#include <cstddef>

// where the settings list shows the client's rows: its pages, the
// sections on each and their order, kept in this one place. Features keep
// their own section names; the layout moves a section, or a single row,
// under the section a player looks for. A section it doesn't name lands on
// General after the named ones, so a row added later still shows. A mod's
// rows go on the Mods page, which shows one mod's sections at a time.
// The game's own pages (Video, Audio, Controls) can hold client sections too:
// their documents show them after the game's options, in the list's
// own row markup. Portable, no state.
namespace p2sr::settings {
	struct layout_page_t {
		const char* m_id;     // stable, for the navigation and the sandbox
		const char* m_label;  // as the navigation shows it
		bool        m_game;   // it has its own document, which shows its rows itself: the game's own pages and Mods
	};

	// the list's pages, in the list's own order (the navigation's is
	// nav_order below), then the pages that show their rows themselves: Mods
	// (a mod's rows, under its name) and the game's pages; a page
	// without rows isn't shown.
	inline constexpr layout_page_t layout_pages[]{
	    { "timer", "Timer & splits", false },
	    { "practice", "Practice", false },
	    { "hud", "HUD & crosshair", false },
	    { "demos", "Demos & boards", false },
	    { "performance", "Performance", false },
	    { "viewsnaps", "Viewsnaps", true },
	    { "general", "General", false },
	    { "mods", "Mods", true },
	    { "video", "Video", true },
	    { "audio", "Audio", true },
	    { "controls", "Controls", true },
	    { "session", "Session settings", true },
	};
	inline constexpr std::size_t layout_page_count{ sizeof( layout_pages ) / sizeof( layout_pages[ 0 ] ) };
	inline constexpr std::size_t timer_page{ 0 };
	inline constexpr std::size_t practice_page{ 1 };
	inline constexpr std::size_t hud_page{ 2 };
	inline constexpr std::size_t demos_page{ 3 };
	inline constexpr std::size_t performance_page{ 4 };
	inline constexpr std::size_t viewsnaps_page{ 5 };
	inline constexpr std::size_t general_page{ 6 };
	inline constexpr std::size_t mods_page{ 7 };
	inline constexpr std::size_t video_page{ 8 };
	inline constexpr std::size_t audio_page{ 9 };
	inline constexpr std::size_t controls_page{ 10 };

	// the Session settings panel's rows (session_rows.h): a page in the
	// game pages' style that the pause menu opens, in no navigation; the list
	// leaves it out.
	inline constexpr std::size_t session_page{ 11 };
	inline constexpr const char* session_page_id{ "session" };

	// the navigation's order, by page id: the game's own settings first
	// (Video, Audio, Controls), then the client's by how often a runner
	// opens them, then the mods, General and About. It covers every page,
	// the list's and the ones other features add (SettingsScreen::add_page),
	// so a page is put in its place by adding its id here. A page with no
	// id here goes before About. An id with no page is skipped.
	inline constexpr const char* nav_order[]{
	    "video",          "audio",       "controls",  "hud",  "timer",    "demos",   "practice", "triggers",
	    "custom_actions", "performance", "viewsnaps", "mods", "modpacks", "general", "about",
	};
	inline constexpr std::size_t nav_count{ sizeof( nav_order ) / sizeof( nav_order[ 0 ] ) };

	// a page's place in nav_order; a page it doesn't name has About's.
	std::size_t nav_rank( const char* id ) noexcept;

	// a layout page's place in layout_pages by its id; layout_page_count
	// for none.
	std::size_t layout_page( const char* id ) noexcept;

	// a client section's rows in groups: each group under a smaller
	// heading, its rows in the order named; a row of the section that no
	// group names follows them, under none. Rows are named by setting (a
	// feature row's "feature_<row>").
	struct row_group_t {
		const char*        m_section;  // the shown section
		const char*        m_label;
		const char* const* m_rows;
		std::size_t        m_count;
	};

	// the groups of a shown section, in order; 0 for a section without.
	std::size_t row_groups( const char* section, const row_group_t*& groups ) noexcept;

	// whether a group of the section names the setting.
	bool grouped( const char* section, const char* name ) noexcept;

	// the section a client row shows under: the Session settings panel's
	// for a row only the panel shows (session_rows.h), the layout's for its
	// name, then for its section, else its own section ("General" for none).
	const char* shown_section( const setting_info_t& info ) noexcept;

	// the page a client row shows on: session_page for a row only the
	// panel shows, else its shown section's.
	std::size_t shown_page( const setting_info_t& info ) noexcept;

	// the page a shown section sits on: general_page for one the layout
	// doesn't name.
	std::size_t section_page( const char* section ) noexcept;

	// a shown section's place among the layout's sections; past them all for
	// one it doesn't name.
	std::size_t section_rank( const char* section ) noexcept;

	// settings.ini's order (Config::set_file_order): a client setting under
	// its page's id, after a comment with its shown section, pages in the
	// navigation's order and sections in the layout's. false for a mod's.
	bool file_place( void* context, const setting_info_t& info, setting_file_place_t& place ) noexcept;
}
