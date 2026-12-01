#include "client_ids.h"

#include "boards/playback.h"
#include "cm/cm_screen.h"
#include "coop_lobby/coop_lobby_screen.h"
#include "demos_screen/demos_screen.h"
#include "fullgame/fullgame_hud.h"
#include "fullgame_screen/fullgame_screen.h"
#include "game_options/game_options_screen.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "loading/loading_screen.h"
#include "menu/menu_screen.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "pause/pause_screen.h"
#include "practice_screen/practice_screen.h"
#include "settings/about_page.h"
#include "settings/settings_screen.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"

#include <algorithm>

namespace p2sr::mods {
	static_assert( game_options::page_count == 4, "list every game options screen id below" );

	const std::vector< std::string >& client_ids( ) {
		static const std::vector< std::string > ids{
		    // data models: a constant on the screen where it has one. the
		    // literals are the screens whose files are being reworked; they
		    // get constants with them.
		    hud::Hud::model_name,
		    fullgame::FullgameHud::model_name,
		    boards::PlaybackControls::model_name,
		    coop_lobby::CoopLobbyScreen::model_name,
		    demos::DemosScreen::model_name,
		    fullgame::FullgameScreen::model_name,
		    hud::HudEditor::model_name,
		    loading::LoadingScreen::model_name,
		    pause::PauseScreen::model_name,
		    practice::PracticeScreen::model_name,
		    triggers::TriggersPage::model_name,
		    triggers::TriggerTools::model_name,
		    ModsScreen::model_name,
		    settings::AboutPage::model_name,
		    modpacks::ModpacksPage::model_name,
		    "cm",
		    "menu",
		    "game_options",
		    // screens.
		    boards::PlaybackControls::screen_id,
		    cm::CmScreen::screen_id,
		    coop_lobby::CoopLobbyScreen::screen_id,
		    demos::DemosScreen::screen_id,
		    fullgame::FullgameScreen::screen_id,
		    hud::HudEditor::screen_id,
		    loading::LoadingScreen::screen_id,
		    menu::MenuScreen::screen_id,
		    pause::PauseScreen::screen_id,
		    practice::PracticeScreen::screen_id,
		    settings::SettingsScreen::screen_id,
		    triggers::TriggersPage::screen_id,
		    triggers::TriggerTools::screen_id,
		    ModsScreen::screen_id,
		    settings::AboutPage::screen_id,
		    modpacks::ModpacksPage::screen_id,
		    game_options::GameOptionsScreen::screen_ids[ 0 ],
		    game_options::GameOptionsScreen::screen_ids[ 1 ],
		    game_options::GameOptionsScreen::screen_ids[ 2 ],
		    game_options::GameOptionsScreen::screen_ids[ 3 ],
		};
		return ids;
	}

	bool client_id( const std::string& id ) {
		const std::vector< std::string >& ids = client_ids( );
		return std::find( ids.begin( ), ids.end( ), id ) != ids.end( );
	}
}
