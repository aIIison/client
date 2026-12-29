#include "coop_part.h"

#include "boards/boards.h"
#include "coop/chat.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "game_state.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "partner_segments.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "takeover/takeover.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

// practising a coop map with a recorded partner, and driving a player from a demo in the tests.
namespace p2sr {

	void CoopPart::install_recorded_partner( ) {
		const recorded_partner::sources_t sources   = partner_sources( );
		const bool                        installed = m_recorded_partner.install( sources );

		m_client->require( feature_t::recorded_partner, installed,
		                   "recorded_partner couldn't start: its settings or listeners couldn't be added" );

		// the run's demos, level by level.
		partner_sets::sources_t sets = partner_sets::amc_sources( );
		sets.m_user_data             = m_client->user_data( );
		sets.m_game_root             = &Client::game_root;
		m_client->require( m_partner_sets.install( std::move( sets ) ), "The AMC partner set couldn't start" );

		if( m_client->test_mode( ) )
			install_test_drive( sources );

		install_partner_session( );
	}

	recorded_partner::sources_t CoopPart::partner_sources( ) const {
		recorded_partner::sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, and the demo it plays.
		sources.m_events    = &m_client->events( );
		sources.m_config    = &m_client->config( );
		sources.m_demo      = coop_callback< &CoopPart::partner_demo >;
		sources.m_game_root = &Client::game_root;

		// how it starts a map.
		sources.m_start = coop_callback< &CoopPart::start_partner >;
		sources.m_run   = member_callback< &Client::run_command >;

		// what the player sees of it.
		sources.m_toast   = &show_toast< toast_t::info >;
		sources.m_sync    = coop_callback< &CoopPart::note_wait >;
		sources.m_chat    = coop_callback< &CoopPart::show_partner_chat >;
		sources.m_name    = coop_callback< &CoopPart::name_partner >;
		sources.m_problem = coop_callback< &CoopPart::partner_problem >;

		// a takeover of the other half of its run.
		sources.m_in_step = component_callback< &takeover::Takeover::in_run >;

		add_engine_sources( sources );
		return sources;
	}

	// what it needs of the engine.
	void CoopPart::add_engine_sources( recorded_partner::sources_t& sources ) const {
		// its commands go in, and its player moves.
		sources.m_set_source = engine_callback< &EngineBridge::set_command_source >;
		sources.m_teleport   = engine_callback< &EngineBridge::teleport >;
		sources.m_place      = engine_callback< &EngineBridge::place_player >;
		sources.m_set_view   = engine_callback< &EngineBridge::set_view_angles >;
		sources.m_set_damage = engine_callback< &EngineBridge::set_player_damage >;

		// it fades where it would pop.
		sources.m_fade = engine_callback< &EngineBridge::set_player_fade >;

		// what it drops goes where the run's went.
		sources.m_entity = engine_callback< &EngineBridge::server_entity >;
		sources.m_move   = engine_callback< &EngineBridge::move_entity >;
		sources.m_field  = engine_callback< &EngineBridge::server_entity_field >;

		// the run's clock.
		sources.m_timer_ticks     = engine_callback< &EngineBridge::cm_timer_ticks >;
		sources.m_set_run_start   = engine_callback< &EngineBridge::set_run_start >;
		sources.m_run_start_waits = engine_callback< &EngineBridge::run_start_waits >;

		// what it stands on and walks into.
		sources.m_paint           = engine_callback< &EngineBridge::paint_at >;
		sources.m_sweep           = engine_callback< &EngineBridge::sweep >;
		sources.m_sweep_past      = engine_callback< &EngineBridge::sweep_past >;
		sources.m_players_collide = engine_callback< &EngineBridge::players_collide >;

		// a camera of the map can have it.
		sources.m_held = engine_callback< &EngineBridge::player_held >;

		// the tests also compare where it looks.
		if( m_client->test_mode( ) ) {
			sources.m_client_view     = engine_callback< &EngineBridge::client_view >;
			sources.m_sent_eye_angles = engine_callback< &EngineBridge::sent_eye_angles >;
		}
	}

	// always in challenge mode, and in Solo Co-op even when a partner is there.
	bool CoopPart::start_partner( const char* map ) {
		m_client->set_mode( run_mode_t::practice );

		// is there a run to play with?
		if( !m_recorded_partner.arm( map ) )
			return false;

		if( start_solo_coop( map, true ) )
			return true;

		// the map didn't start, so the partner doesn't wait for it.
		m_recorded_partner.stop( );
		return false;
	}

	// -- what it asks of the client --

	// the boards' answer about the partner's demo, as the partner knows it. it always plays the WR.
	recorded_partner::demo_state_t CoopPart::partner_demo( const char* map, robot_t robot, char* path, std::size_t size,
	                                                       std::int32_t* ticks ) {
		constexpr auto  record = timer::comparison_t::world_record;
		boards::Boards& boards = m_client->get< boards::Boards >( );

		switch( boards.partner_demo( map, record, robot, path, size, ticks ) ) {
		case boards::run_status_t::ready:
			return recorded_partner::demo_state_t::ready;

		case boards::run_status_t::downloading:
			return recorded_partner::demo_state_t::downloading;

		case boards::run_status_t::no_demo:
			return recorded_partner::demo_state_t::no_demo;

		case boards::run_status_t::unknown:
			return recorded_partner::demo_state_t::unknown;

		default:
			return recorded_partner::demo_state_t::failed;
		}
	}

	// it waited for the player: the run-finished panel lists that.
	void CoopPart::note_wait( const partner_sync::event_t& event ) {
		partner_sync::record( m_partner_waits, event );
	}

	void CoopPart::show_partner_chat( std::int32_t player, const char* text ) {
		m_client->get< chat::Chat >( ).receive( player, 0, text, nullptr );
	}

	// an orange partner's runner on the coop scoreboard.
	bool CoopPart::name_partner( const char* name ) {
		// the game says so in the chat, which leaves that line out.
		m_client->get< chat::Chat >( ).client_renamed( name );

		return m_client->game( ).m_engine.name_second_player( name );
	}

	void CoopPart::partner_problem( const char* why ) {
		m_client->require( false, why );
	}

	// -- a full run with a partner --

	void CoopPart::install_partner_session( ) {
		// without the partner there is nobody to play it with.
		if( !m_recorded_partner.installed( ) )
			return;

		m_client->require( m_partner_session.install( session_sources( ) ),
		                   "A full run with a recorded partner couldn't start: no room for its event listeners" );
	}

	partner_session::sources_t CoopPart::session_sources( ) {
		partner_session::sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, the run's demos and who plays them.
		sources.m_events  = &m_client->events( );
		sources.m_sets    = &m_partner_sets;
		sources.m_partner = &m_recorded_partner;

		// how a session starts.
		sources.m_leave_lobby = coop_callback< &CoopPart::leave_lobby >;
		sources.m_partner_on  = coop_callback< &CoopPart::partner_on >;
		sources.m_practise    = coop_callback< &CoopPart::practise >;
		sources.m_start_map   = coop_callback< &CoopPart::start_run_level >;
		sources.m_changed     = coop_callback< &CoopPart::full_run_changed >;

		// the saved progress is safe from a match session.
		sources.m_match_session = coop_callback< &CoopPart::match_session >;
		sources.m_marks_unsaved = engine_callback< &EngineBridge::marks_unsaved >;
		sources.m_leave_map     = member_callback< &Client::menus, &MenusPart::leave_map >;

		sources.m_notice = &show_toast< toast_t::info >;

		// the hub as in a real run.
		sources.m_set_finished = engine_callback< &EngineBridge::set_finished_courses >;
		sources.m_set_global   = engine_callback< &EngineBridge::set_server_global >;

		if( m_client->test_mode( ) )
			sources.m_drive = coop_callback< &CoopPart::m_test_drive, &recorded_partner::TestDrive::play_level >;

		return sources;
	}

	// a match session would save the levels that are finished with the partner.
	const char* CoopPart::leave_lobby( ) {
		m_lobby_gate.drop( );

		if( !match_session( ) )
			return nullptr;

		m_match_lobby.leave( );

		return match_session( ) ? "The coop lobby couldn't be closed or checked, so a full run can't start" : nullptr;
	}

	// until the game's matchmaking was asked there may be one.
	bool CoopPart::match_session( ) const {
		return m_test_lobby == test_lobby_t::session || std::strcmp( m_match_lobby.any_session( ), "0" ) != 0;
	}

	bool CoopPart::partner_on( ) const {
		return m_client->feature_available( feature_t::recorded_partner ) &&
		       m_client->feature( feature_t::recorded_partner ) != 0;
	}

	bool CoopPart::practise( ) {
		m_client->set_mode( run_mode_t::practice );

		return m_client->mode( ) == run_mode_t::practice;
	}

	// never in challenge mode, and without a takeover of an earlier start.
	bool CoopPart::start_run_level( const char* map ) {
		m_client->get< takeover::Takeover >( ).stop( );

		return start_solo_coop( map, false );
	}

	// it is practice alone: a fullgame run that goes ends as a reset, and none starts meanwhile.
	void CoopPart::full_run_changed( bool active ) {
		fullgame::Timer& timer = m_client->get< fullgame::Timer >( );

		if( active )
			timer.reset_run( );

		timer.set_enabled( !active && timer.on( ) );
	}

	// -- p2sr_test_drive --

	// a player driven from a demo the way the partner is. test mode only.
	void CoopPart::install_test_drive( const recorded_partner::sources_t& partner_sources ) {
		recorded_partner::test_drive_sources_t sources{ };

		// the partner's own engine side, but this player can die.
		sources.m_replay              = recorded_partner::replay_sources( partner_sources );
		sources.m_replay.m_set_damage = nullptr;
		sources.m_timer_ticks         = partner_sources.m_timer_ticks;
		sources.m_run_start_waits     = partner_sources.m_run_start_waits;

		// what it follows, and where the demos and maps are.
		sources.m_events    = &m_client->events( );
		sources.m_user_data = m_client->user_data( ).c_str( );
		sources.m_game_root = &Client::game_root;

		// the player it drives.
		sources.m_player = engine_callback< &EngineBridge::server_player >;
		sources.m_drawn  = engine_callback< &EngineBridge::drawn_view >;

		// the partner beside it.
		sources.m_partner_slot =
		    coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::slot >;
		sources.m_partner_clock =
		    coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::run_clock >;

		// a full run's level is over for both.
		sources.m_level_over =
		    coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::level_over >;

		// and it gets out of the partner's way.
		sources.m_partner_blocked =
		    coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::blocked_by_player >;

		const bool installed = m_test_drive.install( sources );

		m_client->require( installed, "p2sr_test_drive couldn't start: no room for its event listeners" );
	}
}
