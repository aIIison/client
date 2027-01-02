#pragma once

#include "private_member.h"
#include "settings/settings_screen.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what the Settings screen and the parts it opens over its rows show, as they bound it.
namespace p2sr::tests {
	namespace {
		using settings::PlaceEditor;
		using settings::RowMenu;
		using settings::SettingsScreen;

		// the screen. the picked row and the highlighted one are setting ids, -1 for none.
		std::int32_t SettingsScreen::* g_picked_row{ };
		std::int32_t SettingsScreen::* g_highlighted_row{ };
		char ( SettingsScreen::*g_about_text )[ sizeof( settings::row_t::m_description ) ]{ };
		char ( SettingsScreen::*g_about_does )[ sizeof( settings::row_t::m_action_label0 ) ]{ };
		bool SettingsScreen::* g_preview_shown{ };
		bool SettingsScreen::* g_over_game{ };

		// a row's menu.
		std::int32_t RowMenu::*                                     g_menu_row{ };
		std::array< settings::row_menu_item_t, RowMenu::max_items > RowMenu::* g_menu_items{ };
		std::size_t RowMenu::* g_menu_count{ };
		std::size_t RowMenu::* g_menu_at{ };

		// the place editor.
		std::array< settings::place_line_t, settings::max_exceptions + 1 > PlaceEditor::* g_lines{ };
		std::size_t PlaceEditor::* g_line_count{ };
		std::int32_t PlaceEditor::* g_picked_line{ };
		settings::MapSearch PlaceEditor::* g_found_maps{ };
	}

	template struct private_member_t< g_picked_row, &SettingsScreen::m_picked >;
	template struct private_member_t< g_highlighted_row, &SettingsScreen::m_highlight >;
	template struct private_member_t< g_about_text, &SettingsScreen::m_about_text >;
	template struct private_member_t< g_about_does, &SettingsScreen::m_about_does >;
	template struct private_member_t< g_preview_shown, &SettingsScreen::m_preview_shown >;
	template struct private_member_t< g_over_game, &SettingsScreen::m_over_game >;

	template struct private_member_t< g_menu_row, &RowMenu::m_owner >;
	template struct private_member_t< g_menu_items, &RowMenu::m_items >;
	template struct private_member_t< g_menu_count, &RowMenu::m_count >;
	template struct private_member_t< g_menu_at, &RowMenu::m_highlighted >;

	template struct private_member_t< g_lines, &PlaceEditor::m_lines >;
	template struct private_member_t< g_line_count, &PlaceEditor::m_line_count >;
	template struct private_member_t< g_picked_line, &PlaceEditor::m_selected >;
	template struct private_member_t< g_found_maps, &PlaceEditor::m_search >;
}
