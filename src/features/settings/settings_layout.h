#pragma once

#include "config.h"

#include <cstddef>

// where the settings list shows the client's rows (#898): its pages, the
// sections on each and their order, kept in this one place. Features keep
// their own section names; the layout moves a section, or a single row,
// under the section a player looks for. A section it doesn't name lands on
// General after the named ones, so a row added later still shows. A mod's
// rows go on Mod settings, one section per mod. Portable, no state.
namespace p2sr::settings {
	struct layout_page_t {
		const char* m_id;     // stable, for the navigation and the sandbox
		const char* m_label;  // as the navigation shows it
	};

	// the list's pages, in the list's own order (the navigation's is
	// nav_order below); a page without rows isn't shown.
	inline constexpr layout_page_t layout_pages[]{
	    { "timer", "Timer & splits" },
	    { "practice", "Practice" },
	    { "hud", "HUD & crosshair" },
	    { "demos", "Demos & boards" },
	    { "performance", "Performance" },
	    { "general", "General" },
	    { "mod_settings", "Mod settings" },
	};
	inline constexpr std::size_t layout_page_count{ sizeof( layout_pages ) / sizeof( layout_pages[ 0 ] ) };
	inline constexpr std::size_t general_page{ 5 };
	inline constexpr std::size_t mods_page{ 6 };

	// the navigation's order, by page id: the game's own settings first
	// (Video, Audio, Controls), then the client's by how often a runner
	// opens them, then the mods, General and About. It covers every page,
	// the list's and the ones other features add (SettingsScreen::add_page),
	// so a page is put in its place by adding its id here. A page with no
	// id here goes before About. An id with no page is skipped.
	inline constexpr const char* nav_order[]{
	    "video",
	    "audio",
	    "controls",
	    "hud",
	    "timer",
	    "demos",
	    "practice",
	    "triggers",
	    "custom_actions",
	    "performance",
	    "mods",
	    "modpacks",
	    "mod_settings",
	    "general",
	    "about",
	};
	inline constexpr std::size_t nav_count{ sizeof( nav_order ) / sizeof( nav_order[ 0 ] ) };

	// a page's place in nav_order; a page it doesn't name has About's.
	std::size_t nav_rank( const char* id ) noexcept;

	// the section a client row shows under: the layout's for its name, then
	// for its section, else its own section ("General" for none).
	const char* shown_section( const setting_info_t& info ) noexcept;

	// the page a shown section sits on: general_page for one the layout
	// doesn't name.
	std::size_t section_page( const char* section ) noexcept;

	// a shown section's place among the layout's sections; past them all for
	// one it doesn't name.
	std::size_t section_rank( const char* section ) noexcept;
}
