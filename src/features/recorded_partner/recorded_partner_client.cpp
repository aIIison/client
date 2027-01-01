#include "recorded_partner.h"

#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "coop/chat.h"
#include "run/map_start.h"
#include "takeover/takeover.h"
#include "ui.h"

// what the recorded partner asks of the client.
namespace p2sr::recorded_partner {
	void RecordedPartner::install( ) {
		if( !install( client_sources( ) ) )
			fail( "its settings or listeners couldn't be added" );
	}

	sources_t RecordedPartner::client_sources( ) const {
		sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, and the demo it plays.
		sources.m_events    = &events( );
		sources.m_config    = &config( );
		sources.m_demo      = component_callback< &RecordedPartner::board_demo >;
		sources.m_game_root = &Client::game_root;

		// how it starts a map.
		sources.m_start = component_callback< &RecordedPartner::start >;
		sources.m_run   = member_callback< &Client::run_command >;

		// what the player sees of it.
		sources.m_toast   = &show_toast< toast_t::info >;
		sources.m_sync    = component_callback< &RecordedPartner::note_wait >;
		sources.m_chat    = component_callback< &RecordedPartner::show_in_chat >;
		sources.m_name    = component_callback< &RecordedPartner::name_player >;
		sources.m_problem = component_callback< &RecordedPartner::report_problem >;

		// a takeover of the other half of its run.
		sources.m_in_step = component_callback< &takeover::Takeover::in_run >;

		add_engine_sources( sources );
		return sources;
	}

	// what it needs of the engine.
	void RecordedPartner::add_engine_sources( sources_t& sources ) const {
		// its commands go in, and its player moves.
		sources.m_set_source = engine_callback< &EngineBridge::set_command_source >;
		sources.m_teleport   = engine_callback< &EngineBridge::teleport >;
		sources.m_place      = engine_callback< &EngineBridge::place_player >;
		sources.m_set_view   = engine_callback< &EngineBridge::set_view_angles >;
		sources.m_set_damage = engine_callback< &EngineBridge::set_player_damage >;
		sources.m_set_jumped = engine_callback< &EngineBridge::set_player_jumped >;
		sources.m_end_crouch = engine_callback< &EngineBridge::end_player_crouch >;

		sources.m_set_crouch_time = engine_callback< &EngineBridge::set_player_crouch_time >;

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
		if( client( ).test_mode( ) ) {
			sources.m_client_view     = engine_callback< &EngineBridge::client_view >;
			sources.m_sent_eye_angles = engine_callback< &EngineBridge::sent_eye_angles >;
		}
	}

	bool RecordedPartner::start( const char* map ) {
		client( ).set_mode( run_mode_t::practice );

		// is there a run to play with?
		if( !arm( map ) )
			return false;

		if( get< map_start::MapStart >( ).start_solo_coop( map, true ) )
			return true;

		// the map didn't start, so the partner doesn't wait for it.
		stop( );
		return false;
	}

	// the boards' answer about the partner's demo, as the partner knows it. it always plays the WR.
	demo_state_t RecordedPartner::board_demo( const char* map, robot_t robot, char* path, std::size_t size,
	                                          std::int32_t* ticks ) {
		constexpr auto record = timer::comparison_t::world_record;

		switch( get< boards::Boards >( ).partner_demo( map, record, robot, path, size, ticks ) ) {
		case boards::run_status_t::ready:
			return demo_state_t::ready;

		case boards::run_status_t::downloading:
			return demo_state_t::downloading;

		case boards::run_status_t::no_demo:
			return demo_state_t::no_demo;

		case boards::run_status_t::unknown:
			return demo_state_t::unknown;

		default:
			return demo_state_t::failed;
		}
	}

	// it waited for the player: the run-finished panel lists that.
	void RecordedPartner::note_wait( const partner_sync::event_t& event ) {
		partner_sync::record( m_waits, event );
	}

	void RecordedPartner::show_in_chat( std::int32_t player, const char* text ) {
		get< chat::Chat >( ).receive( player, 0, text, nullptr );
	}

	// an orange partner's runner on the coop scoreboard.
	bool RecordedPartner::name_player( const char* name ) {
		// the game says so in the chat, which leaves that line out.
		get< chat::Chat >( ).client_renamed( name );

		return game( ).name_second_player( name );
	}

	void RecordedPartner::report_problem( const char* why ) {
		client( ).require( false, why );
	}
}
