#include "runner_checklist.h"

#include "board_submit/board_submit.h"
#include "boards/boards.h"
#include "client.h"
#include "client/hud_part.h"
#include "client/settings_part.h"
#include "display_format.h"
#include "feature_table.h"
#include "find_or_add.h"
#include "game_options/game_options_screen.h"
#include "import/livesplit_import.h"
#include "import/sar_import.h"
#include "import/sar_import_screen.h"
#include "menu_screen.h"
#include "player_card.h"
#include "settings/button_row.h"
#include "settings/settings_model.h"

#include <cstdint>
#include <string>

// the runner checklist's lines: how each stands and what it does.
namespace p2sr::menu {
	namespace {
		constexpr const char* settings_row{ "tool_checklist" };
	}

	// the row in Settings that opens it again.
	void RunnerChecklist::add_settings_row( ) {
		const setting_info_t row = settings::button_row( settings_row, "Import", "Runner checklist",
		                                                 "SAR, LiveSplit, auto-submit, speedrun.com and your HUD, one after the other." );

		settings::row_tool_t tool{ };
		tool.m_setting     = settings_row;
		tool.m_context     = this;
		tool.m_labels[ 0 ] = "Open";
		tool.m_act         = member_callback< &RunnerChecklist::open_from_settings >;

		if( find_or_add( config( ), row ) != invalid_setting )
			client( ).settings( ).m_settings.set_row_tool( tool );
	}

	void RunnerChecklist::open_from_settings( std::int32_t ) {
		open( );
	}

	// a scripted check opens it itself.
	bool RunnerChecklist::opens_by_itself( ) const {
		return !client( ).test_mode( );
	}

	void RunnerChecklist::open_with_menu( ) {
		events( ).add_listener< frame_event_t >( member_callback< &RunnerChecklist::open_first >, this );
	}

	void RunnerChecklist::open_first( const frame_event_t& ) {
		if( !get< MenuScreen >( ).ready( ) )
			return;

		open( );
		events( ).remove_listener< frame_event_t >( member_callback< &RunnerChecklist::open_first >, this );
	}

	void RunnerChecklist::look_for_setup( ) {
		get< sar_import::SarImport >( ).look_for_setup( );
	}

	std::string RunnerChecklist::restart_keys( ) const {
		return get< game_options::GameOptionsScreen >( ).model( ).key_labels_of( "p2sr_restart" );
	}

	// -- how they stand --

	checklist_state_t RunnerChecklist::state_of( checklist_step_t step ) {
		switch( step ) {
		case checklist_step_t::board_times:
			return board_times( );
		case checklist_step_t::sar:
			return get< sar_import::SarImport >( ).sar_state( );
		case checklist_step_t::livesplit:
			return livesplit( );
		case checklist_step_t::auto_submit:
			return auto_submit( );
		case checklist_step_t::speedrun_name:
			return speedrun_name( );
		case checklist_step_t::hud:
			return { client( ).feature_available( feature_t::hud ), m_hud_seen, false,
			         "What you see while you play, and where. A SAR HUD doesn't come over.", "Edit layout" };
		}

		return { false };
	}

	checklist_state_t RunnerChecklist::livesplit( ) const {
		const auto& import   = get< livesplit_import::LivesplitImport >( );
		const bool  imported = import.imported( );

		return { import.installed( ), imported, false,
		         imported ? import.imported_note( ) : "Your PBs, golds and every attempt, from your splits files.",
		         "Import…" };
	}

	checklist_state_t RunnerChecklist::board_times( ) const {
		const boards::Boards&      boards = get< boards::Boards >( );
		const boards::BoardImport& import = boards.board_import( );
		checklist_state_t          state{ boards.installed( ) };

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
		state.m_done = boards.imported( );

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

	checklist_state_t RunnerChecklist::auto_submit( ) const {
		using board_submit::link_state_t;

		board_submit::BoardSubmit& submit  = get< board_submit::BoardSubmit >( );
		const link_state_t         account = submit.state( );
		const bool                 wanted  = config( ).toggle( config( ).find( board_submit::submit_setting ) );
		const std::string          when    = submit.open( ) ? "Your runs go there by themselves."
		                                                    : "Runs go there once the boards approve the client.";

		checklist_state_t state{ submit.installed( ) };

		switch( account ) {
		case link_state_t::loading:
		case link_state_t::checking:
			state.m_note = submit.account_note( );
			break;

		case link_state_t::unlinked:
			state.m_note   = ( submit.row( ).m_sar_has_key ? "Uses SAR's key. " : "Links your account. " ) + when;
			state.m_button = submit.row( ).label( 0 );
			break;

		// a downloaded key comes by itself, a copied one with this.
		case link_state_t::waiting:
			state.m_note   = submit.account_note( );
			state.m_button = submit.row( ).label( 1 );
			break;

		// unlinking is left to Settings.
		case link_state_t::linked:
			state.m_done   = wanted;
			state.m_note   = std::string{ submit.account_note( ) } + ". " + when;
			state.m_button = wanted ? "" : "Turn on";
			break;

		default:
			state.m_problem = true;
			state.m_note    = submit.account_note( );
			state.m_button  = submit.row( ).label( 0 );
			break;
		}

		return state;
	}

	checklist_state_t RunnerChecklist::speedrun_name( ) const {
		const setting_id_t name = config( ).find( speedrun::name_setting );

		// no name yet.
		if( name == invalid_setting || !config( ).text( name )[ 0 ] )
			return { name != invalid_setting, false, false, "Your full game times and places show on the main menu." };

		// the player card asked for it: their best run, or why there is none.
		const PlayerCard&         player = get< PlayerCard >( );
		const player_card_view_t& card   = player.view( );

		if( player.runner_found( ) && card.m_run_count > 0 ) {
			const card_run_t& run = card.m_runs[ 0 ];

			return { true, true, false,
			         std::string{ run.m_name } + display::middle_dot + run.m_time + display::middle_dot + run.m_rank };
		}

		return { true, player.runner_found( ), !player.runner_found( ), player.runs_note( ) };
	}

	void RunnerChecklist::act( checklist_step_t step ) {
		switch( step ) {
		case checklist_step_t::sar:
			open_sar_review( );
			break;
		case checklist_step_t::livesplit:
			get< livesplit_import::LivesplitImport >( ).open( );
			break;
		case checklist_step_t::auto_submit:
			set_up_auto_submit( );
			break;
		case checklist_step_t::hud:
			m_hud_seen = client( ).hud( ).open_hud_editor( );
			break;
		default:
			break;
		}
	}

	void RunnerChecklist::open_sar_review( ) {
		if( !get< sar_import::SarImportScreen >( ).open( ) )
			ui( ).toast( "The SAR setup import can't open right now. Settings > Import has it too.", toast_t::warning );
	}

	// links the account, and turns submitting on for when it may start: BoardSubmit::open holds every run back until then.
	void RunnerChecklist::set_up_auto_submit( ) {
		config( ).set_toggle( config( ).find( board_submit::submit_setting ), true );

		board_submit::BoardSubmit&       submit  = get< board_submit::BoardSubmit >( );
		const board_submit::link_state_t account = submit.state( );

		if( account == board_submit::link_state_t::waiting )
			submit.press( 1 );
		else if( account != board_submit::link_state_t::linked )
			submit.press( 0 );
	}
}
