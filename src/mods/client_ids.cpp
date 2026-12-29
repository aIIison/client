// every name the client's own screens and data models take.
#include "client_ids.h"

#include "boards/playback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "console/console.h"
#include "components.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demos_screen.h"
#include "fullgame/fullgame_hud.h"
#include "fullgame/fullgame_screen.h"
#include "game_options/game_options_screen.h"
#include "game_options/key_map_screen.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "partner_screen/partner_screen.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "settings/session_panel.h"
#include "settings/settings_screen.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_screen.h"

#include <algorithm>

namespace p2sr::mods {
	namespace {
		std::vector< std::string > collect_ids( ) {
			std::vector< std::string > all{
			    // data models: a constant on the screen where it has one; the literals are models whose screens
			    // have none.
			    hud::Hud::model_name,
			    fullgame::FullgameHud::model_name,
			    boards::PlaybackControls::model_name,
			    coop_lobby::CoopLobbyScreen::model_name,
			    demos::DemosScreen::model_name,
			    fullgame::FullgameScreen::model_name,
			    hud::HudEditor::model_name,
			    loading::LoadingScreen::model_name,
			    pause::PauseScreen::model_name,
			    partner_screen::PartnerScreen::model_name,
			    practice::PracticeScreen::model_name,
			    triggers::TriggersPage::model_name,
			    triggers::TriggerTools::model_name,
			    ModsScreen::model_name,
			    modpacks::ModpacksPage::model_name,
			    custom_actions::CustomActionsPage::model_name,
			    chat::Chat::model_name,
			    cm::CmFinishScreen::model_name,
			    workshop::FinishScreen::model_name,
			    console::Console::model_name,
			    livesplit_import::LivesplitImport::model_name,
			    loading::BootScreen::model_name,
			    loading::SwitchingScreen::model_name,
			    preflight::PreflightScreen::model_name,
			    sar_import::SarImportScreen::model_name,
			    settings::SessionPanel::model_name,
			    settings::SettingsScreen::frame_model_name,
			    viewsnaps::ViewsnapsPage::model_name,
			    viewsnaps::ViewsnapsPanel::model_name,
			    game_options::KeyMapScreen::model_name,
			    viewsnaps::ViewsnapHud::model_name,
			    workshop::WorkshopScreen::model_name,
			    "cm",
			    "menu",
			    "game_options",
			    "player",
			    "subtitles",
			    "takeover",
			    "crosshair_pictures",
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
			    partner_screen::PartnerScreen::screen_id,
			    practice::PracticeScreen::screen_id,
			    settings::SettingsScreen::screen_id,
			    triggers::TriggersPage::screen_id,
			    triggers::TriggerTools::screen_id,
			    ModsScreen::screen_id,
			    game_options::GameOptionsScreen::screen_id,
			    chat::Chat::screen_id,
			    cm::CmFinishScreen::screen_id,
			    workshop::FinishScreen::screen_id,
			    console::Console::screen_id,
			    livesplit_import::LivesplitImport::screen_id,
			    loading::BootScreen::screen_id,
			    loading::SwitchingScreen::screen_id,
			    preflight::PreflightScreen::screen_id,
			    sar_import::SarImportScreen::screen_id,
			    settings::SessionPanel::screen_id,
			    viewsnaps::ViewsnapsPage::screen_id,
			    viewsnaps::ViewsnapsPanel::screen_id,
			    workshop::WorkshopScreen::screen_id,
			};

			// what adds itself.
			all.insert( all.end( ), component_names( ).begin( ), component_names( ).end( ) );
			return all;
		}
	}

	const std::vector< std::string >& client_ids( ) {
		static const std::vector< std::string > ids = collect_ids( );
		return ids;
	}

	bool client_id( const std::string& id ) {
		const std::vector< std::string >& ids = client_ids( );
		return std::find( ids.begin( ), ids.end( ), id ) != ids.end( );
	}
}
