#include "coop_link.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "coop/coop_lobby_screen.h"
#include "coop/coop_spawn.h"
#include "menus/pause_screen.h"
#include "practice/practice.h"
#include "report.h"
#include "run/restart.h"

// what the coop link asks of the client, and who gets what comes over it.
namespace p2sr::coop {
	// the lines go through the engine bridge's coop channel.
	void Link::install( ) {
		if( !install( client_sources( ) ) ) {
			fail( "there is no room for its listeners" );
			return;
		}

		connect( );
	}

	void Link::report( Report& report ) const {
		report_session( report );
		report_clocks( report );
	}

	void Link::report_session( Report& report ) const {
		const game_state_t&  state   = client( ).game_state( );
		const coop_partner_t partner = m_sources.m_partner ? m_sources.m_partner( m_sources.m_context )
		                                                   : coop_partner_t::none;

		const bool guest = connected( coop_role_t::guest );

		report.state( "coop_peer", coop_role_name( state.m_coop_role ) );
		report.value( "partner", coop_partner_name( partner ) );
		report.value( "protocol", partner_protocol( ) );
		report.value( "challenge", state.m_challenge_mode );
		report.value( "mode_owner", host_leads_mode( ) ? "host" : "own" );

		// what a guest can ask its host for. the host may still say no.
		report.value( "asks_restarts", guest );
		report.value( "asks_bookmarks", guest && partner_protocol( ) >= coop_teleport_protocol );
		report.value( "asks_savestates", guest && partner_protocol( ) >= coop_savestate_protocol );
	}

	// whose time each of the two timers shows.
	void Link::report_clocks( Report& report ) const {
		const timer::Timer&    chamber = get< timer::Timer >( );
		const fullgame::Timer& run     = get< fullgame::Timer >( );

		const bool  guest = linked( coop_role_t::guest );
		const char* word  = "local";

		if( linked( coop_role_t::host ) )
			word = "sending";
		else if( guest )
			word = chamber.following( ) || run.following( ) ? "following" : "waiting";

		report.state( "timer_source", word );
		report.value( "chamber", chamber.following( ) ? "host" : "own" );
		report.value( "full_game", run.following( ) ? "host" : "own" );
	}

	link_sources_t Link::client_sources( ) const {
		link_sources_t sources{ };
		sources.m_context = &client( );

		// the timers both players see.
		sources.m_events   = &events( );
		sources.m_timer    = &get< timer::Timer >( );
		sources.m_fullgame = &get< fullgame::Timer >( );

		// this player, whose mode is the guest's too when it hosts.
		sources.m_role = component_callback< &Link::player_role >;
		sources.m_mode = member_callback< &Client::mode >;

		// the partner, and which protocol its client speaks.
		sources.m_partner  = engine_callback< &EngineBridge::coop_partner >;
		sources.m_protocol = engine_callback< &EngineBridge::coop_partner_protocol >;

		sources.m_partner_id = component_callback< &Link::partner_now >;

		// the channel.
		sources.m_send            = engine_callback< &EngineBridge::send_coop_sync >;
		sources.m_ask             = engine_callback< &EngineBridge::send_coop_ask >;
		sources.m_set_setting     = engine_callback< &EngineBridge::set_coop_setting >;
		sources.m_partner_setting = engine_callback< &EngineBridge::coop_partner_setting >;

		return sources;
	}

	coop_role_t Link::player_role( ) const {
		return client( ).game_state( ).m_coop_role;
	}

	std::uint64_t Link::partner_now( ) const {
		return partner_id( get< coop_lobby::CoopLobbyScreen >( ).game_session( ) );
	}

	void Link::connect( ) {
		// the bridge hands its lines to the link.
		game( ).set_coop_sync_listener( member_callback< &Link::receive >, this );
		game( ).set_coop_ask_listener( member_callback< &Link::receive_ask >, this );

		connect_spawn_fix( );

		// the host's mode.
		set_mode_listener( member_callback< &Client::apply_mode >, &client( ) );

		// a restart: the host makes it, the guest hears the answer.
		set_restart_listener( member_callback< &Link::restart_for_guest >, this );
		set_restart_answer_listener( component_callback< &restart::Restart::host_answered >, &client( ) );

		// a guest's bookmark, the same way.
		set_teleport_listener( member_callback< &Link::load_guest_bookmark >, this );
		set_teleport_answer_listener( component_callback< &practice::Practice::host_answered >, &client( ) );

		// savestates: the host makes them for its guest too, and the guest's timer follows every one.
		set_savestate_listener( member_callback< &Link::use_guest_savestate >, this );
		set_savestate_answer_listener( component_callback< &practice::Practice::savestate_answered >,
		                               component_callback< &Link::follow_host_savestate >, &client( ) );
	}

	// the coop spawn fix talks to orange's client, whether or not the link's own row is on.
	void Link::connect_spawn_fix( ) {
		CoopSpawn& fix = get< CoopSpawn >( );

		// what the fix sends.
		coop_spawn_link_t spawn{ };
		spawn.m_context = this;
		spawn.m_send    = member_callback< &Link::send_spawn >;
		spawn.m_post    = member_callback< &Link::post_spawn >;
		spawn.m_partner = member_callback< &Link::partner_spawn >;
		fix.set_link( spawn );

		// and what it gets.
		set_spawn_listener( member_callback< &CoopSpawn::receive >, &fix );
	}

	// the host runs its own Restart, unless it is in a menu or loading.
	restart_answer_t Link::restart_for_guest( ) {
		const game_state_t& state = client( ).game_state( );

		// is there a level to restart?
		if( !state.m_map[ 0 ] || state.m_loading )
			return restart_answer_t::busy;

		// is the host in a menu?
		if( state.m_paused || get< pause::PauseScreen >( ).showing( ) )
			return restart_answer_t::busy;

		// restart it.
		if( !get< restart::Restart >( ).request( ) )
			return restart_answer_t::refused;

		return restart_answer_t::done;
	}

	// the host's practice tools move the guest's player, or say why not.
	coop_teleport_answer_t Link::load_guest_bookmark( const teleport_request_t& request ) {
		return get< practice::Practice >( ).guest_load( request.m_position, request.m_angles, request.m_velocity );
	}

	// the host's practice tools save or load for the guest, or say why not.
	coop_savestate_reply_t Link::use_guest_savestate( const savestate_request_t& request ) {
		return get< practice::Practice >( ).guest_savestate( request.m_load, request.m_slot );
	}

	// the guest: the host's game saved or loaded.
	void Link::follow_host_savestate( coop_savestate_news_t news, std::size_t slot, const char* why ) {
		if( news == coop_savestate_news_t::loaded )
			game( ).expect_host_load( );

		get< practice::Practice >( ).host_savestate( news, slot, why );
	}
}
