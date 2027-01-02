#include "practice_screen.h"

#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "display_format.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "partner_sets/progress.h"
#include "recorded_partner/recorded_partner.h"
#include "takeover/takeover.h"
#include "text.h"

// the Practice screen's recorded partner: the run it would play on the selected coop map, its demos, and a start with it.
namespace p2sr::practice {
	const char* demo_text( recorded_partner::demo_state_t state, robot_t partner ) noexcept {
		switch( state ) {
		case recorded_partner::demo_state_t::downloading:
			return "Downloading";
		case recorded_partner::demo_state_t::ready:
			return "Ready";
		case recorded_partner::demo_state_t::no_demo:
			return partner == robot_t::blue ? "No demo of the blue robot" : "No demo of the orange robot";
		case recorded_partner::demo_state_t::failed:
			return "Couldn't be downloaded";
		default:
			return "Waiting for the board";
		}
	}

	namespace {
		// why the partner can't be chosen; null when it can. the WR's joins once its demo is there.
		const char* partner_problem( const partner_run_t& run ) noexcept {
			if( run.m_problem )
				return run.m_problem;

			switch( run.m_demo ) {
			case recorded_partner::demo_state_t::no_demo:
				return "This run has no demo of the partner's robot";
			case recorded_partner::demo_state_t::failed:
				return "The partner's demo couldn't be downloaded: Retry download tries again";
			default:
				return nullptr;
			}
		}
	}

	// -- what its card shows --

	// in run mode too: starting it switches to practice.
	bool PracticeScreen::partner_offered( ) const {
		// a partner who is here plays the other robot.
		if( client( ).game_state( ).online_coop( ) )
			return false;

		return get< recorded_partner::RecordedPartner >( ).switched_on( );
	}

	std::uint32_t PracticeScreen::partner_revision( ) const {
		const boards::Boards&       boards = get< boards::Boards >( );
		const partner_sets::state_t demos  = get< partner_sets::PartnerSets >( ).state( );

		return boards.revision( ) + boards.runs_revision( ) + partner_sets::revision_of( demos );
	}

	// the partner's run on the selected map: who, how fast, and its demo.
	// kept while there is no partner, so the card fades out unchanged.
	void PracticeScreen::build_partner( ) {
		if( m_partner == 0 )
			return;

		m_partner_revision = partner_revision( );

		// ask for the run.
		partner_run_t run{ };
		run.m_player = m_partner_run.m_player;
		run.m_ticks  = no_time;

		if( m_challenge )
			read_record_run( run );
		else
			read_full_run( run );

		// can it be chosen?
		const recorded_partner::demo_state_t demo   = run.m_demo;
		const bool                           failed = demo == recorded_partner::demo_state_t::failed;

		m_partner_problem  = partner_problem( run );
		m_partner_usable   = !m_partner_problem;
		m_with_partner     = m_partner_usable && m_prefer_partner ? 1 : 0;
		m_download_offered = failed || run.m_to_download;

		// the full run can't start everywhere.
		m_partner_shown = m_challenge || demo != recorded_partner::demo_state_t::no_demo;
		if( !m_partner_shown )
			return;

		m_partner_run    = run;
		m_timing_offered = m_challenge && m_timing_setting != invalid_setting;

		// who plays it, and how fast.
		m_partner_known = m_partner_run.m_runners[ 0 ] != 0;
		if( !m_partner_known )
			copy_text( m_partner_run.m_runners, display::missing_text );

		m_partner_timed = m_partner_run.m_ticks != no_time;
		display::format_time( m_partner_run.m_ticks, m_partner_time, sizeof( m_partner_time ) );

		// which robot it plays, and how its demo is doing.
		m_player_orange = m_partner_run.m_player == robot_t::orange;
		m_partner_state = static_cast< std::int32_t >( demo );

		if( m_partner_run.m_demos[ 0 ] )
			copy_text( m_partner_demo, m_partner_run.m_demos );
		else
			copy_text( m_partner_demo, demo_text( demo, m_player_orange ? robot_t::blue : robot_t::orange ) );

		// these fade out as they were.
		if( m_download_offered )
			copy_text( m_download_label, failed ? "Retry download" : "Download" );

		if( !m_challenge )
			copy_text( m_partner_goes_on, m_partner_run.m_goes_on );
	}

	void PracticeScreen::read_record_run( partner_run_t& run ) {
		const char* const map = game_maps( )[ m_selected ].m_file;

		run.m_demo = get< recorded_partner::RecordedPartner >( ).demo( map, run.m_player );

		// its time and players, once the boards know them.
		timer::board_run_t board{ };
		get< boards::Boards >( ).board_run( map, timer::comparison_t::world_record, board );

		run.m_ticks = board.m_ticks;
		copy_text( run.m_runners, board.m_label );
	}

	void PracticeScreen::read_full_run( partner_run_t& run ) {
		using partner_sets::phase_t;
		using recorded_partner::demo_state_t;

		const char* const map = game_maps( )[ m_selected ].m_file;

		// never from a hub or Art Therapy.
		const partner_session::start_point_t* const point = partner_session::find_start_point( map );
		if( !point ) {
			run.m_demo    = demo_state_t::no_demo;
			run.m_problem = "All Main Courses can't start in this chamber";
			return;
		}

		// who plays it, how fast, and how far it goes on.
		const partner_sets::PartnerSets& sets  = get< partner_sets::PartnerSets >( );
		const partner_sets::state_t      state = sets.state( );
		const partner_sets::level_t      level = sets.level( map );

		run.m_ticks = level.m_segment ? level.m_segment->m_ticks : no_time;
		copy_text( run.m_runners, partner_sets::runners_text( level ) );
		copy_text( run.m_goes_on, partner_session::goes_on_text( *point ) );

		// are the demos of every level it goes through here?
		run.m_problem = get< partner_session::PartnerSession >( ).blocked( *point );
		if( !run.m_problem ) {
			run.m_demo = demo_state_t::ready;
			return;
		}

		const bool idle = state.m_phase == phase_t::idle || state.m_phase == phase_t::cancelled;

		if( idle && level.failed( ) ) {
			run.m_demo = demo_state_t::failed;
			return;
		}

		run.m_demo        = state.m_phase == phase_t::downloading ? demo_state_t::downloading : demo_state_t::unknown;
		run.m_to_download = idle;
		copy_text( run.m_demos, partner_sets::progress_text( state ) );
	}

	// -- its choices --

	void PracticeScreen::set_player_robot( robot_t robot ) {
		if( robot == robot_t::none )
			return;

		m_partner_run.m_player = robot;
		choices_changed( );
	}

	bool PracticeScreen::set_start_partner( bool partner ) {
		if( partner && m_partner_problem ) {
			toast( m_partner_problem );
			return false;
		}

		m_prefer_partner = partner;
		choices_changed( );

		return true;
	}

	void PracticeScreen::set_partner_exact( bool exact ) {
		if( !m_timing_offered || m_partner == 0 )
			return;

		m_partner_exact = exact;
		choices_changed( );
	}

	void PracticeScreen::download_partner( ) {
		if( m_partner == 0 || !m_download_offered )
			return;

		// the WR's after it failed, or the full run's that are missing.
		if( m_challenge )
			get< boards::Boards >( ).retry_partner_demo( );
		else
			get< partner_sets::PartnerSets >( ).download( );

		build_choices( );
		publish( );
	}

	// -- the start --

	bool PracticeScreen::start_partner( ) {
		const cm_map_t* map = selected_map( );
		if( m_partner == 0 || !map )
			return false;

		keep_choices( );

		if( const char* const why = practise_with_partner( map->m_file ) ) {
			toast( why );
			return false;
		}

		remember_map( );

		return true;
	}

	// a session that follows its chamber changes. out of challenge mode it is a full run from there.
	const char* PracticeScreen::practise_with_partner( const char* map ) {
		get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::practice );
		get< takeover::Takeover >( ).stop( );

		recorded_partner::RecordedPartner& partner = get< recorded_partner::RecordedPartner >( );

		if( m_challenge )
			return partner.start( map ) ? nullptr : "The chamber couldn't start with a recorded partner";

		partner_session::start_point_t from{ };
		from.m_map = map;

		return get< partner_session::PartnerSession >( ).start( partner.player_robot( ), from );
	}
}
