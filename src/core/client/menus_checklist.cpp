#include "menus_part.h"

#include "console.h"
#include "display_format.h"
#include "feature_table.h"
#include "find_or_add.h"
#include "hud_part.h"
#include "import_part.h"
#include "settings/button_row.h"
#include "settings/settings_model.h"
#include "settings_part.h"

#include <cstddef>
#include <cstdint>
#include <string>

// the runner checklist's lines: how each stands and what it does. It opens once by itself, at the first start.
namespace p2sr {

	namespace {
		using menu::checklist_state_t;
		using menu::checklist_step_t;

		constexpr const char* checklist_row{ "tool_checklist" };
	}

	void MenusPart::install_checklist( ) {
		if( !m_client->feature_available( feature_t::main_menu ) )
			return;

		// the row in Settings that opens it again.
		const setting_info_t row = settings::button_row( checklist_row, "Import", "Runner checklist",
		                                                 "SAR, LiveSplit, speedrun.com and your HUD, one after the other." );

		settings::row_tool_t tool{ };
		tool.m_setting     = checklist_row;
		tool.m_context     = m_client;
		tool.m_labels[ 0 ] = "Open";
		tool.m_act         = menus_callback< &MenusPart::open_checklist_row >;

		if( find_or_add( m_client->config( ), row ) != invalid_setting )
			m_client->settings( ).m_settings.set_row_tool( tool );

		// what it shows and does.
		menu::RunnerChecklist::sources_t sources{ };
		sources.m_ui           = &m_client->ui( );
		sources.m_config       = &m_client->config( );
		sources.m_events       = &m_client->events( );
		sources.m_context      = m_client;
		sources.m_state        = menus_callback< &MenusPart::checklist_state >;
		sources.m_act          = menus_callback< &MenusPart::do_checklist_step >;
		sources.m_restart_keys = menus_callback< &MenusPart::restart_keys >;

		if( !m_checklist.install( sources ) ) {
			m_client->require( false, "the runner checklist couldn't start: the UI refused its document or data" );
			return;
		}

		// a scripted check opens it itself.
		if( !m_checklist.shown_before( ) && !m_client->test_mode( ) )
			wait_for_checklist( );
	}

	// -- opening it --

	// at the first start, over the main menu once that is all there. the boards' own first import can take minutes, so
	// it doesn't wait for that.
	void MenusPart::wait_for_checklist( ) {
		m_client->events( ).add_listener< frame_event_t >( menus_callback< &MenusPart::open_first_checklist >, m_client );
	}

	void MenusPart::open_first_checklist( const frame_event_t& ) {
		if( !m_menu.ready( ) )
			return;

		open_checklist( );

		m_client->events( ).remove_listener< frame_event_t >( menus_callback< &MenusPart::open_first_checklist >,
		                                                      m_client );
	}

	void MenusPart::open_checklist_row( std::int32_t ) {
		open_checklist( );
	}

	bool MenusPart::open_checklist( ) {
		m_client->imports( ).look_for_setup( );

		return m_checklist.open( );
	}

	// -- the lines --

	checklist_state_t MenusPart::checklist_state( checklist_step_t step ) const {
		switch( step ) {
		case checklist_step_t::board_times:
			return board_times_state( );
		case checklist_step_t::sar:
			return m_client->imports( ).sar_state( );
		case checklist_step_t::livesplit:
			return m_client->imports( ).livesplit_state( );
		case checklist_step_t::speedrun_name:
			return speedrun_name_state( );
		case checklist_step_t::hud:
			return { m_client->feature_available( feature_t::hud ), m_hud_seen, false,
			         "What you see while you play, and where. A SAR HUD doesn't come over." };
		}

		return { false };
	}

	checklist_state_t MenusPart::board_times_state( ) const {
		const boards::BoardImport& import = m_boards.board_import( );
		checklist_state_t          state{ m_boards.installed( ) };

		// how far a running import is.
		if( import.running( ) ) {
			char done[ 24 ]{ };
			display::format_count( import.chambers_done( ), import.chamber_count( ), done, sizeof( done ) );

			state.m_note = "On their way";
			if( import.chamber_count( ) > 0 )
				state.m_note += display::middle_dot + std::string{ done } + " chambers";

			return state;
		}

		// what came in, now or at an earlier start.
		state.m_done = m_boards.imported( );

		if( import.state( ) == boards::import_state_t::done )
			state.m_note = display::count_text( import.pb_count( ), "PB", "PBs" ) + " and " +
			               display::count_text( import.gold_count( ), "gold", "golds" ) + " came over by themselves.";
		else if( state.m_done )
			state.m_note = "Your PBs and golds are here.";
		else if( import.state( ) == boards::import_state_t::failed ) {
			state.m_problem = true;
			state.m_note    = "The boards can't be reached. The next start tries again.";
		}
		else
			state.m_note = "They come over by themselves.";

		return state;
	}

	checklist_state_t MenusPart::speedrun_name_state( ) const {
		const Config&      config = m_client->config( );
		const setting_id_t name   = config.find( speedrun::name_setting );

		// no name yet.
		if( name == invalid_setting || !config.text( name )[ 0 ] )
			return { name != invalid_setting, false, false, "Your full game times and places show on the main menu." };

		// the player card asked for it: their best run, or why there is none.
		const menu::player_card_view_t& card = m_player_card.view( );

		if( m_player_card.runner_found( ) && card.m_run_count > 0 ) {
			const menu::card_run_t& run = card.m_runs[ 0 ];

			return { true, true, false,
			         std::string{ run.m_name } + display::middle_dot + run.m_time + display::middle_dot + run.m_rank };
		}

		return { true, m_player_card.runner_found( ), !m_player_card.runner_found( ), m_player_card.runs_note( ) };
	}

	void MenusPart::do_checklist_step( checklist_step_t step ) {
		switch( step ) {
		case checklist_step_t::sar:
			m_client->imports( ).open_sar_review( );
			break;
		case checklist_step_t::livesplit:
			m_client->imports( ).m_livesplit_import.open( );
			break;
		case checklist_step_t::hud:
			m_hud_seen = m_client->hud( ).open_hud_editor( );
			break;
		default:
			break;
		}
	}

	std::string MenusPart::restart_keys( ) const {
		return m_client->settings( ).m_game_options.model( ).key_labels_of( "p2sr_restart" );
	}

}
