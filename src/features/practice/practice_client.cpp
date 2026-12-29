#include "practice.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/game_part.h"
#include "client/part_callbacks.h"
#include "coop/coop_link.h"
#include "coop/host_swap.h"
#include "coop/remote_view.h"
#include "fps/multicore.h"
#include "practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "report.h"
#include "run/instant_restart.h"
#include "server/entities.h"
#include "takeover/takeover.h"
#include "triggers/split_triggers.h"
#include "ui.h"

// what the practice tools ask of the client. each tool checks its row and the mode when it is used, so nothing here
// depends on the mode at start.
namespace p2sr::practice {
	namespace {
		Client& client_of( void* context ) {
			return *static_cast< Client* >( context );
		}

		coop::Link& link_of( void* context ) {
			return client_of( context ).get< coop::Link >( );
		}

		// -- the player --

		// the local player is the server's player 0, a guest its player 1.
		bool teleport_player( void* context, const vector_t* position, const vector_t* angles,
		                      const vector_t* velocity ) {
			const Client& client = client_of( context );
			client.get< instant_restart::InstantRestart >( ).player_placed( );

			return client.game( ).m_engine.teleport( 0, position, angles, velocity );
		}

		bool teleport_guest( void* context, const vector_t* position, const vector_t* angles,
		                     const vector_t* velocity ) {
			return client_of( context ).game( ).m_engine.teleport( 1, position, angles, velocity );
		}

		bool player_noclips( void* context, bool& on ) {
			constexpr std::int32_t first_player{ 1 };  // the entity after the world

			std::int64_t move_type{ };
			if( !client_of( context ).game( ).m_engine.server_entity_field( first_player, "m_MoveType", move_type ) )
				return false;

			on = move_type == sdk::MOVETYPE_NOCLIP;
			return true;
		}

		// -- the session --

		// a P2SR guest follows its host's mode over the coop link.
		bool guest_follows_mode( void* context ) {
			const Client& client = client_of( context );

			// is there a link?
			if( !client.get< coop::Link >( ).installed( ) )
				return false;

			// is this the host?
			if( client.game_state( ).m_coop_role != coop_role_t::host )
				return false;

			// is the guest on the client too?
			return client.game( ).m_engine.coop_partner( ) == coop_partner_t::p2sr;
		}

		bool splitscreen_session( void* context ) {
			return client_of( context ).game( ).m_engine.coop_partner( ) == coop_partner_t::splitscreen;
		}

		// switched on and working, whatever the mode.
		bool row_on( void* context, feature_t row ) {
			const Client& client = client_of( context );

			return client.feature( row ) != 0 && client.feature_available( row );
		}

		// -- a coop guest's bookmarks --

		// why the host can't load one now; null when it can.
		const char* host_problem( void* context ) {
			if( !client_of( context ).get< coop::Link >( ).works( ) )
				return "the coop link couldn't start, and only the host's game can move a player";

			return link_of( context ).teleport_problem( );
		}

		bool ask_host( void* context, const bookmark_t& bookmark ) {
			coop::teleport_request_t request{ };
			request.m_position = bookmark.m_position;
			request.m_angles   = bookmark.m_angles;
			request.m_velocity = bookmark.m_velocity;

			return link_of( context ).request_teleport( request );
		}

		// -- savestates in online coop --

		// why this partner's game couldn't follow one; null when it can.
		const char* partner_problem( void* context ) {
			if( !client_of( context ).get< coop::Link >( ).works( ) )
				return "the coop link couldn't start, so your partner's game couldn't follow";

			return link_of( context ).savestate_problem( );
		}

		bool ask_savestate( void* context, bool load, std::size_t slot ) {
			return link_of( context ).request_savestate( { load, slot } );
		}

		bool tell_guest_of( void* context, coop_savestate_news_t news, std::size_t slot, const char* why ) {
			coop::Link& link = link_of( context );
			if( news == coop_savestate_news_t::failed )
				return link.savestate_failed( slot, why );

			return link.savestate_done( news == coop_savestate_news_t::loaded, slot );
		}
	}

	void Practice::install( ) {
		if( !install( client_sources( ) ) )
			fail( "their key settings or listeners couldn't be added" );
	}

	practice_sources_t Practice::client_sources( ) {
		practice_sources_t sources{ };
		sources.m_context = &client( );

		// what they follow and read.
		sources.m_events = &events( );
		sources.m_config = &config( );
		sources.m_state  = &client( ).game_state( );

		// the game.
		sources.m_run      = member_callback< &Client::run_command >;
		sources.m_cvar     = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_noclips  = &player_noclips;
		sources.m_teleport = &teleport_player;
		sources.m_toast    = &show_toast< toast_t::success >;

		// the session.
		sources.m_mode          = member_callback< &Client::mode >;
		sources.m_keep_cheats   = member_callback< &Client::solo_coop_run >;
		sources.m_guest_follows = &guest_follows_mode;
		sources.m_splitscreen   = &splitscreen_session;
		sources.m_row           = &row_on;
		sources.m_run_plays     = component_callback< &takeover::Takeover::plays >;

		// instant savestates, and what comes back with one besides the game.
		sources.m_instant         = component_callback< &Practice::request_savestate >;
		sources.m_drop_instant    = engine_callback< &EngineBridge::drop_savestate >;
		sources.m_instant_problem = component_callback< &Savestates::instant_problem >;
		sources.m_timer           = &get< timer::Timer >( );
		sources.m_triggers        = &get< triggers::SplitTriggers >( ).matcher( );
		sources.m_route_line      = &get< route_line::RouteLine >( );

		// a coop guest's bookmarks: only its host's server can move a player.
		sources.m_host_problem   = &host_problem;
		sources.m_ask_host       = &ask_host;
		sources.m_teleport_guest = &teleport_guest;

		// savestates in online coop go over the link too.
		sources.m_partner_problem = &partner_problem;
		sources.m_ask_savestate   = &ask_savestate;
		sources.m_tell_guest      = &tell_guest_of;

		return sources;
	}

	// practice's cheats, when they couldn't be turned on.
	std::string Practice::status( ) const {
		const char* const problem = cheats_problem( );

		return problem ? std::string{ "practice cheats: not turned on: " } + problem : std::string{ };
	}

	void Practice::report( Report& report ) const {
		// a tool that is on can be used now. whether a coop guest may use it too is the host's say.
		const Config* config = m_sources.m_config;

		report.state( "savestates", get< Savestates >( ).state_word( ) );
		report.value( "ready", m_installed && !get< Savestates >( ).instant_problem( ) );
		report.value( "guest_allowed", m_installed && config->toggle( m_guest_savestates_setting ) );
		report.value( "asked_host", m_host_load_slot != 0 );

		report.state( "teleports", get< Teleports >( ).state_word( ) );
		report.value( "guest_allowed", m_installed && config->toggle( m_guest_bookmarks_setting ) );

		report.state( "noclip", get< Noclip >( ).state_word( ) );
		report.value( "flying", m_installed && noclipping( ) );

		report.state( "timescale", get< Timescale >( ).state_word( ) );
		report.value( "changed", m_installed && timescaled( ) );
	}

	// -- instant savestates --

	// the engine bridge saves or loads at the start of a frame, then calls savestate_done.
	bool Practice::request_savestate( bool load, std::size_t slot ) {
		// slots count from 1.
		if( slot < 1 )
			return false;

		// ask for it; false when one waits already.
		const savestate_op_t operation = load ? savestate_op_t::load : savestate_op_t::save;

		if( !game( ).request_savestate( operation, slot - 1, component_callback< &Practice::savestate_done >, &client( ) ) )
			return false;

		if( load )
			get< instant_restart::InstantRestart >( ).player_placed( );

		// the multicore fix leaves the render mode alone until it is done.
		get< Multicore >( ).hold( true );
		return true;
	}

	void Practice::savestate_done( const savestate_done_t& result ) {
		const bool        loaded = result.m_op == savestate_op_t::load;
		const std::size_t slot   = result.m_slot + 1;

		get< Savestates >( ).savestate_ran( loaded && result.m_worked );

		if( loaded && result.m_worked )
			get< coop::HostSwap >( ).savestate_loaded( );

		// the load let go of every held button, the partner view's too.
		get< coop::RemoteView >( ).savestate_done( loaded, result.m_worked );
		get< recorded_partner::RecordedPartner >( ).savestate_done( loaded, slot, result.m_worked );

		// tell the player how it went.
		instant_done_t done{ };
		done.m_load   = loaded;
		done.m_slot   = slot;
		done.m_worked = result.m_worked;
		done.m_ms     = result.m_ms;
		done.m_bytes  = result.m_bytes;
		done.m_error  = result.m_error;

		instant_done( done );
	}
}
