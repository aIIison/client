#include "practice.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "coop/coop_link.h"
#include "fullgame/fullgame.h"
#include "practice_rows.h"
#include "report.h"
#include "run/instant_restart.h"
#include "run/run_mode.h"
#include "server/entities.h"
#include "takeover/takeover.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string>

// the practice tools' life: starting and stopping, bookmarks, noclip and timescale. their settings and keys
// are in practice_actions.cpp and savestates in practice_savestates.cpp.
namespace p2sr::practice {
	void Practice::say( print_fn_t print, void* context, const char* line ) {
		if( print )
			print( context, line );
	}

	Practice::Practice( ) : SelfAdding{ "practice_tools", stage_t::run } {
	}

	// each tool checks its row and the mode when it is used, so nothing here depends on the mode at start.
	void Practice::install( ) {
		// follow the run mode and the map.
		listen< &Practice::on_mode >( );
		listen< &Practice::on_map >( );

		if( !add_settings( ) )
			fail( "their key settings couldn't be added" );
	}

	void Practice::remove( ) {
		// an sv_cheats that still waits runs now.
		release_cheats( );

		// forget what the player saved.
		m_bookmarks.clear( );
		m_host_load_slot = 0;
		m_asked          = { };
	}

	// -- what it says of itself --

	// practice's cheats, when they couldn't be turned on.
	std::string Practice::status( ) const {
		const char* const problem = cheats_problem( );

		return problem ? std::string{ "practice cheats: not turned on: " } + problem : std::string{ };
	}

	void Practice::report( Report& report ) const {
		// a tool that is on can be used now. whether a coop guest may use it too is the host's say.
		report.state( "savestates", get< Savestates >( ).state_word( ) );
		report.value( "ready", works( ) && game( ).instant_savestates( ) );
		report.value( "guest_allowed", works( ) && config( ).toggle( m_guest_savestates_setting ) );
		report.value( "asked_host", m_host_load_slot != 0 );

		report.state( "teleports", get< Teleports >( ).state_word( ) );
		report.value( "guest_allowed", works( ) && config( ).toggle( m_guest_bookmarks_setting ) );

		report.state( "noclip", get< Noclip >( ).state_word( ) );
		report.value( "flying", works( ) && noclipping( ) );

		// the speed itself is a variable, which the demo has.
		report.state( "timescale", get< Timescale >( ).state_word( ) );
	}

	// -- whether a tool may act --

	bool Practice::row_on( feature_t row ) const {
		return client( ).feature( row ) != 0 && client( ).feature_available( row );
	}

	bool Practice::guest( ) const {
		return client( ).game_state( ).m_coop_role == coop_role_t::guest;
	}

	bool Practice::allowed( feature_t row, const char* tool, print_fn_t print, void* context, bool on_guest ) const {
		char line[ 160 ];

		// is the tool there at all?
		if( !works( ) || !row_on( row ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] Can't use %s. The tool is switched off or couldn't start in this game session.",
			               tool );
			say( print, context, line );

			return false;
		}

		// only in practice mode; require_practice tells the player itself.
		if( !run_mode::require_practice( client( ).mode( ), tool ) )
			return false;

		// nor while a run plays the player.
		if( get< takeover::Takeover >( ).plays( ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s: wait until the takeover gives you the controls", tool );
			say( print, context, line );

			return false;
		}

		// a guest's game doesn't run the server.
		if( !on_guest && guest( ) ) {
			std::snprintf( line, sizeof( line ),
			               "[p2sr] You can't use %s as a coop guest. The host runs the server.", tool );
			say( print, context, line );

			return false;
		}

		// there has to be a map.
		const game_state_t& state = client( ).game_state( );

		if( !state.m_map[ 0 ] || state.m_loading ) {
			std::snprintf( line, sizeof( line ), "[p2sr] Load a map to use %s.", tool );
			say( print, context, line );

			return false;
		}

		return true;
	}

	bool Practice::cheats_on( print_fn_t print, void* context ) {
		float cheats    = 0.0f;
		float timescale = 1.0f;

		if( !client( ).variable_value( "sv_cheats", cheats ) || !client( ).variable_value( "host_timescale", timescale ) ) {
			say( print, context,
			     "[p2sr] sv_cheats or host_timescale isn't there, so it couldn't be put back later; nothing changed" );

			return false;
		}

		// keep the values from before, then turn cheats on.
		m_restore.remember( static_cast< std::int32_t >( cheats ), timescale );
		return cheats != 0.0f || game( ).run_command( "sv_cheats 1" );
	}

	// -- bookmarks --

	bool Practice::host_takes_bookmarks( print_fn_t print, void* context ) const {
		if( !guest( ) )
			return true;

		// can the host load one now?
		const coop::Link& link    = get< coop::Link >( );
		const char*       problem = "the coop link couldn't start, and only the host's game can move a player";

		if( link.works( ) )
			problem = link.teleport_problem( );

		if( !problem )
			return true;

		// no: say why.
		char line[ 256 ];
		std::snprintf( line, sizeof( line ), "[p2sr] bookmarks are unavailable on a coop guest: %s", problem );
		say( print, context, line );

		return false;
	}

	bool Practice::save_bookmark( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( Teleports::which( ), "bookmarks", print, context, true ) ||
		    !host_takes_bookmarks( print, context ) )
			return false;

		const game_state_t& state = client( ).game_state( );

		if( !m_bookmarks.save( slot, state.m_map, state.m_player ) ) {
			say( print, context, "[p2sr] bookmark: that slot doesn't exist (1 to 9)" );
			return false;
		}

		char line[ 96 ];
		std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u saved", static_cast< unsigned >( slot ) );
		say( print, context, line );

		return true;
	}

	bool Practice::load_bookmark( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( Teleports::which( ), "bookmarks", print, context, true ) ||
		    !host_takes_bookmarks( print, context ) )
			return false;

		// was that slot saved here?
		const bookmark_t* bookmark = m_bookmarks.find( slot, client( ).game_state( ).m_map );
		char              line[ 96 ];

		if( !bookmark ) {
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u isn't saved on this map",
			               static_cast< unsigned >( slot ) );
			say( print, context, line );

			return false;
		}

		// a guest's goes to its host; the answer says how it went.
		if( guest( ) ) {
			const coop::teleport_request_t request{ bookmark->m_position, bookmark->m_angles, bookmark->m_velocity };

			if( !get< coop::Link >( ).request_teleport( request ) ) {
				say( print, context, "[p2sr] bookmark: the load couldn't be sent to your host" );
				return false;
			}

			m_host_load_slot = slot;
			return true;
		}

		// anyone else's moves the player right here: the server's player 0.
		get< instant_restart::InstantRestart >( ).player_placed( );

		if( !game( ).teleport( 0, &bookmark->m_position, &bookmark->m_angles, &bookmark->m_velocity ) ) {
			say( print, context, "[p2sr] bookmark: the teleport failed (no player on the server)" );
			return false;
		}

		std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u loaded", static_cast< unsigned >( slot ) );
		say( print, context, line );

		return true;
	}

	coop_teleport_answer_t Practice::guest_load( const vector_t& position, const vector_t& angles,
	                                             const vector_t& velocity ) {
		const game_state_t& state = client( ).game_state( );

		// are bookmarks on here?
		if( !works( ) || !row_on( Teleports::which( ) ) )
			return coop_teleport_answer_t::off;

		// does this host let its guest load them now?
		if( client( ).mode( ) != run_mode_t::practice )
			return coop_teleport_answer_t::run_mode;

		if( !config( ).toggle( m_guest_bookmarks_setting ) )
			return coop_teleport_answer_t::refused;

		// is there a map to move in?
		if( !state.m_map[ 0 ] || state.m_loading )
			return coop_teleport_answer_t::busy;

		// move the guest's player, which is the server's player 1.
		if( state.m_coop_role != coop_role_t::host || !game( ).teleport( 1, &position, &angles, &velocity ) )
			return coop_teleport_answer_t::failed;

		console_detail( "[p2sr] bookmarks: moved your coop guest to its bookmark\n" );
		return coop_teleport_answer_t::done;
	}

	void Practice::host_answered( coop_teleport_answer_t answer ) {
		// was a load waiting for this answer?
		const std::size_t slot = m_host_load_slot;
		if( !slot )
			return;

		m_host_load_slot = 0;

		// what kept the host from it?
		const char* why{ };
		switch( answer ) {
		case coop_teleport_answer_t::done:
			break;
		case coop_teleport_answer_t::refused:
			why = "your host refuses guest bookmarks (Guest bookmarks in its Session settings)";
			break;
		case coop_teleport_answer_t::run_mode:
			why = "your host isn't in Practice mode";
			break;
		case coop_teleport_answer_t::busy:
			why = "your host is loading; try again";
			break;
		case coop_teleport_answer_t::failed:
			why = "your host's game couldn't move your player";
			break;
		default:
			why = "your host has bookmarks switched off";
			break;
		}

		// tell the player.
		char line[ 160 ];

		if( why )
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u didn't load: %s", static_cast< unsigned >( slot ),
			               why );
		else
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u loaded", static_cast< unsigned >( slot ) );

		action_say( line );
	}

	void Practice::bookmark( int count, const char* const* arguments, print_fn_t print, void* context ) {
		// save or load, and which slot?
		const char* verb = count > 1 ? arguments[ 1 ] : "";
		std::size_t slot = 1;
		if( count > 2 && !parse_slot( arguments[ 2 ], slot ) ) {
			say( print, context, "[p2sr] bookmark: the slot is a number from 1 to 9" );
			return;
		}

		// do it.
		if( equal_without_case( verb, "save" ) )
			save_bookmark( slot, print, context );
		else if( equal_without_case( verb, "load" ) )
			load_bookmark( slot, print, context );
		else
			say( print, context, "[p2sr] usage: p2sr_bookmark save|load [1-9]" );
	}

	// -- noclip and timescale --

	void Practice::noclip( int count, const char* const* arguments, print_fn_t print, void* context ) {
		if( !allowed( Noclip::which( ), "noclip", print, context, true ) )
			return;

		// on or off as asked, or the other way round.
		const bool on = count > 1 ? arguments[ 1 ][ 0 ] != '0' : !noclipping( );

		// it needs sv_cheats.
		if( guest( ) ) {
			// the host's sv_cheats, which the game copies to its guest.
			float cheats = 0.0f;
			if( on && ( !client( ).variable_value( "sv_cheats", cheats ) || cheats == 0.0f ) ) {
				say( print, context, "[p2sr] noclip needs sv_cheats on in the host's game" );
				return;
			}
		}
		else if( !cheats_on( print, context ) )
			return;

		// switch it.
		if( !game( ).run_command( on ? "noclip 1" : "noclip 0" ) ) {
			say( print, context, "[p2sr] noclip: the console command couldn't run" );
			return;
		}

		m_restore.set_noclip( on );
	}

	bool Practice::noclipping( ) const {
		constexpr std::int32_t first_player{ 1 };  // the entity after the world

		// where the game doesn't say, what the tools did last stands.
		std::int64_t move_type{ };
		if( !game( ).server_entity_field( first_player, "m_MoveType", move_type ) )
			return m_restore.noclip( );

		return move_type == sdk::MOVETYPE_NOCLIP;
	}

	void Practice::timescale( int count, const char* const* arguments, print_fn_t print, void* context ) {
		// a speed the game can run at?
		float value = 1.0f;
		if( count < 2 || !parse_timescale( arguments[ 1 ], value ) ) {
			say( print, context, "[p2sr] usage: p2sr_timescale <0.1 to 10>" );
			return;
		}

		if( !allowed( Timescale::which( ), "timescale", print, context ) || !cheats_on( print, context ) )
			return;

		// set it.
		char text[ 24 ], command[ 48 ];
		format_fixed( text, sizeof( text ), value, 3 );
		std::snprintf( command, sizeof( command ), "host_timescale %s", text );

		if( !game( ).run_command( command ) )
			say( print, context, "[p2sr] timescale: the console command couldn't run" );
	}

	bool Practice::may_noclip( ) const {
		if( noclipping( ) || !guest( ) )
			return noclipping( );

		// a guest may by the game's own command, while its host has cheats on.
		float cheats = 0.0f;
		return client( ).variable_value( "sv_cheats", cheats ) && cheats != 0.0f;
	}

	bool Practice::guest_follows( ) const {
		// is there a link, and is this the host?
		if( !get< coop::Link >( ).works( ) || client( ).game_state( ).m_coop_role != coop_role_t::host )
			return false;

		// is the guest on the client too?
		return game( ).coop_partner( ) == coop_partner_t::p2sr;
	}

	void Practice::restore( ) {
		m_restore.set_noclip( may_noclip( ) );

		// the commands that put everything back.
		char              commands[ Restore::max_commands ][ Restore::command_length ];
		const std::size_t count = m_restore.take_commands( commands );
		const bool        keep  = get< fullgame::Timer >( ).solo_coop_run( );
		const bool        hold  = guest_follows( );

		for( std::size_t index = 0; index < count; ++index ) {
			const bool cheats = std::strncmp( commands[ index ], "sv_cheats", 9 ) == 0;

			// the run's category keeps cheats on: Solo Co-op.
			if( cheats && keep )
				continue;

			// a guest that follows this host needs them a moment longer.
			if( cheats && hold && hold_cheats( commands[ index ] ) )
				continue;

			game( ).run_command( commands[ index ] );
		}
	}

	bool Practice::hold_cheats( const char* command ) {
		if( !events( ).add_listener< frame_event_t >( member_callback< &Practice::on_cheats_hold >, this ) )
			return false;

		copy_text( m_held_cheats, command );
		m_cheats_hold = cheats_hold_seconds;

		return true;
	}

	void Practice::release_cheats( ) {
		if( !m_held_cheats[ 0 ] )
			return;

		events( ).remove_listener< frame_event_t >( member_callback< &Practice::on_cheats_hold >, this );
		game( ).run_command( m_held_cheats );
		m_held_cheats[ 0 ] = '\0';
	}

	void Practice::on_cheats_hold( const frame_event_t& event ) {
		m_cheats_hold -= event.m_frame_time;

		if( m_cheats_hold <= 0.0f )
			release_cheats( );
	}

	const char* Practice::cheats_problem( ) const {
		if( !works( ) || client( ).mode( ) != run_mode_t::practice )
			return nullptr;

		if( guest( ) )
			return "the host's game decides sv_cheats, so a coop guest can't turn it on";

		return m_cheats_failed ? "sv_cheats or host_timescale wasn't found" : nullptr;
	}

	// -- events --

	void Practice::on_mode( const mode_changed_event_t& event ) {
		// run mode: nothing of the tools may stay, nor a savestate come after it.
		if( event.m_mode == run_mode_t::run ) {
			game( ).drop_savestate( "Practice mode ended" );
			restore( );
			return;
		}

		// an sv_cheats still held from the last switch to run goes first, so
		// the value from before is the one remembered.
		release_cheats( );

		// practice mode has cheats on from the start, not only once a tool is used.
		// a coop guest's game can't change the host's.
		if( event.m_mode == run_mode_t::practice && !guest( ) )
			m_cheats_failed = !cheats_on( nullptr, nullptr );
	}

	void Practice::on_map( const map_loaded_event_t& event ) {
		// a new level never hears of what this guest asked for before it.
		m_asked = { };

		// another map drops the instant savestates; a reload of this one keeps them.
		const char* map = event.m_map ? event.m_map : "";
		for( instant_slot_t& slot : m_instant_slots ) {
			if( std::strcmp( slot.m_map, map ) != 0 )
				slot.m_map[ 0 ] = '\0';
		}
	}
}
