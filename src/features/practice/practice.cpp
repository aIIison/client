#include "practice.h"

#include "console.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the practice tools' life: starting and stopping, bookmarks, savestates, noclip and timescale.
// their settings and keys are in practice_actions.cpp, the segment loops in practice_segments.cpp.
namespace p2sr::practice {
	void Practice::say( print_fn_t print, void* context, const char* line ) {
		if( print )
			print( context, line );
	}

	Practice::~Practice( ) {
		remove( );
	}

	bool Practice::install( const practice_sources_t& sources ) {
		// start over when the tools were installed already.
		remove( );

		const bool engine_there = sources.m_run && sources.m_cvar && sources.m_mode && sources.m_row;
		if( !sources.m_events || !sources.m_config || !sources.m_state || !engine_there )
			return false;

		m_sources = sources;

		// follow the run mode and the map.
		Events&    events    = *m_sources.m_events;
		const bool listening = events.add_listener< mode_changed_event_t >( member_callback< &Practice::on_mode >,
		                                                                    this ) &&
		                       events.add_listener< map_loaded_event_t >( member_callback< &Practice::on_map >, this );

		const bool added = add_settings( *m_sources.m_config );
		m_installed      = true;

		return listening && added;
	}

	void Practice::remove( ) {
		if( !m_installed )
			return;

		// an sv_cheats that still waits runs now.
		release_cheats( );
		m_sources.m_events->remove_listeners( this );
		m_listening_frame = false;

		// forget what the player saved.
		m_loop.stop( );
		m_bookmarks.clear( );
		m_host_load_slot = 0;
		m_installed      = false;
	}

	bool Practice::allowed( feature_t row, const char* tool, print_fn_t print, void* context, bool on_guest ) const {
		char line[ 160 ];

		// is the tool there at all?
		if( !m_installed || !m_sources.m_row( m_sources.m_context, row ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s is switched off or couldn't start in this game session",
			               tool );
			say( print, context, line );

			return false;
		}

		// only in practice mode; require_practice tells the player itself.
		if( !run_mode::require_practice( m_sources.m_mode( m_sources.m_context ), tool ) )
			return false;

		// a guest's game doesn't run the server.
		if( !on_guest && m_sources.m_state->m_coop_role == coop_role_t::guest ) {
			std::snprintf( line, sizeof( line ),
			               "[p2sr] %s is unavailable on a coop guest: the host's game runs the server", tool );
			say( print, context, line );

			return false;
		}

		// there has to be a map.
		if( !m_sources.m_state->m_map[ 0 ] || m_sources.m_state->m_loading ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s works in a map", tool );
			say( print, context, line );

			return false;
		}

		return true;
	}

	bool Practice::cheats_on( print_fn_t print, void* context ) {
		float cheats = 0.0f, timescale = 1.0f;
		if( !m_sources.m_cvar( m_sources.m_context, "sv_cheats", cheats ) ||
		    !m_sources.m_cvar( m_sources.m_context, "host_timescale", timescale ) ) {
			say( print, context,
			     "[p2sr] sv_cheats or host_timescale isn't there, so it couldn't be put back later; nothing changed" );

			return false;
		}

		// keep the values from before, then turn cheats on.
		m_restore.remember( static_cast< std::int32_t >( cheats ), timescale );
		return cheats != 0.0f || m_sources.m_run( m_sources.m_context, "sv_cheats 1" );
	}

	// ---- bookmarks ----------------------------------------------------------------

	bool Practice::host_takes_bookmarks( print_fn_t print, void* context ) const {
		if( m_sources.m_state->m_coop_role != coop_role_t::guest )
			return true;

		// can the host load one now?
		const char* problem = "the coop link isn't running, and only the host's game can move a player";
		if( m_sources.m_ask_host && m_sources.m_host_problem )
			problem = m_sources.m_host_problem( m_sources.m_context );

		if( !problem )
			return true;

		// no: say why.
		char line[ 256 ];
		std::snprintf( line, sizeof( line ), "[p2sr] bookmarks are unavailable on a coop guest: %s", problem );
		say( print, context, line );

		return false;
	}

	bool Practice::save_bookmark( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::teleports, "bookmarks", print, context, true ) ||
		    !host_takes_bookmarks( print, context ) )
			return false;

		if( !m_bookmarks.save( slot, m_sources.m_state->m_map, m_sources.m_state->m_player ) ) {
			say( print, context, "[p2sr] bookmark: that slot doesn't exist (1 to 9)" );
			return false;
		}

		char line[ 96 ];
		std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u saved", static_cast< unsigned >( slot ) );
		say( print, context, line );

		return true;
	}

	bool Practice::load_bookmark( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::teleports, "bookmarks", print, context, true ) ||
		    !host_takes_bookmarks( print, context ) )
			return false;

		// was that slot saved here?
		const bookmark_t* bookmark = m_bookmarks.find( slot, m_sources.m_state->m_map );
		char              line[ 96 ];

		if( !bookmark ) {
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u isn't saved on this map",
			               static_cast< unsigned >( slot ) );
			say( print, context, line );

			return false;
		}

		// a guest's goes to its host; the answer says how it went.
		if( m_sources.m_state->m_coop_role == coop_role_t::guest ) {
			if( !m_sources.m_ask_host( m_sources.m_context, *bookmark ) ) {
				say( print, context, "[p2sr] bookmark: the load couldn't be sent to your host" );
				return false;
			}

			m_host_load_slot = slot;
			return true;
		}

		// anyone else's moves the player right here.
		if( !m_sources.m_teleport ) {
			say( print, context,
			     "[p2sr] bookmarks can't load: the engine's teleport isn't available in this game session" );

			return false;
		}

		if( !m_sources.m_teleport( m_sources.m_context, &bookmark->m_position, &bookmark->m_angles,
		                           &bookmark->m_velocity ) ) {
			say( print, context, "[p2sr] bookmark: the teleport failed (no player on the server)" );
			return false;
		}

		std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u loaded", static_cast< unsigned >( slot ) );
		say( print, context, line );

		return true;
	}

	coop_teleport_answer_t Practice::guest_load( const vector_t& position, const vector_t& angles,
	                                             const vector_t& velocity ) {
		const game_state_t& state = *m_sources.m_state;

		// are bookmarks on here?
		if( !m_installed || !m_sources.m_teleport_guest ||
		    !m_sources.m_row( m_sources.m_context, feature_t::teleports ) )
			return coop_teleport_answer_t::off;

		// does this host let its guest load them now?
		if( m_sources.m_mode( m_sources.m_context ) != run_mode_t::practice )
			return coop_teleport_answer_t::run_mode;

		if( !m_sources.m_config->toggle( m_guest_bookmarks_setting ) )
			return coop_teleport_answer_t::refused;

		// is there a map to move in?
		if( !state.m_map[ 0 ] || state.m_loading )
			return coop_teleport_answer_t::busy;

		// move the guest's player.
		if( state.m_coop_role != coop_role_t::host ||
		    !m_sources.m_teleport_guest( m_sources.m_context, &position, &angles, &velocity ) )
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
			why = "your host refuses guest bookmarks (its Guest bookmarks setting, under Practice)";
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

	// ---- savestates ---------------------------------------------------------------------

	void Practice::instant_done( void* context, const instant_done_t& done ) {
		if( done.m_slot >= 1 && done.m_slot <= bookmark_slots )
			static_cast< Practice* >( context )->savestate_finished( done );
	}

	void Practice::savestate_finished( const instant_done_t& done ) {
		const unsigned  slot = static_cast< unsigned >( done.m_slot );
		instant_slot_t& kept = m_instant_slots[ done.m_slot - 1 ];
		char            line[ 256 ];

		if( !done.m_ok ) {
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u couldn't %s: %s", slot,
			               done.m_load ? "load" : "be saved", done.m_error );
		}
		else if( done.m_load ) {
			bring_back( kept );
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u loaded in %.0f ms", slot, done.m_ms );
		}
		else {
			keep_with_savestate( kept );
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u saved (%u MB)", slot,
			               static_cast< unsigned >( done.m_bytes >> 20 ) );
		}

		say( m_instant_print, m_instant_print_context, line );
	}

	// the attempt, the split triggers and the place on the route line as they are at the copy.
	void Practice::keep_with_savestate( instant_slot_t& kept ) {
		copy_text( kept.m_map, m_sources.m_state->m_map );

		kept.m_timer = timer::timer_snapshot_t{ };
		if( m_sources.m_timer )
			m_sources.m_timer->save_state( kept.m_timer );

		kept.m_triggers = triggers::Matcher::progress_t{ };
		if( m_sources.m_triggers )
			m_sources.m_triggers->save_progress( kept.m_triggers );

		kept.m_route_place = route_line::place_t{ };
		if( m_sources.m_route_line )
			kept.m_route_place = m_sources.m_route_line->save_place( );
	}

	void Practice::bring_back( const instant_slot_t& kept ) {
		if( m_sources.m_timer )
			m_sources.m_timer->restore_state( kept.m_timer );

		if( m_sources.m_triggers )
			m_sources.m_triggers->restore_progress( kept.m_triggers );

		if( m_sources.m_route_line )
			m_sources.m_route_line->restore_place( kept.m_route_place );
	}

	bool Practice::request_instant( bool load, std::size_t slot, print_fn_t print, void* context ) {
		// online, the partner's game goes on and doesn't know of a load yet.
		// split screen has both players in this game.
		const bool splitscreen = m_sources.m_splitscreen && m_sources.m_splitscreen( m_sources.m_context );
		const bool tested      = m_sources.m_instant_online_test && m_sources.m_state->m_coop_role == coop_role_t::host;
		if( m_sources.m_state->m_coop_role != coop_role_t::none && !splitscreen && !tested ) {
			say( print, context, "[p2sr] savestates don't work in online coop, only in split screen" );
			return false;
		}

		// ask for it; it runs at the start of a later frame.
		if( !m_sources.m_instant( m_sources.m_context, load, slot ) ) {
			say( print, context, "[p2sr] savestate: one is being saved or loaded already" );
			return false;
		}

		// where to say how it went.
		m_instant_print         = print;
		m_instant_print_context = context;

		return true;
	}

	// savestates are instant ones or none: without them a save or
	// load only says what they need.
	bool Practice::savestate_ready( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::savestates, "savestates", print, context ) )
			return false;

		// the slot is an index, and may come from another player's client.
		if( slot < 1 || slot > bookmark_slots )
			return false;

		// do instant savestates work in this session?
		const char* problem = nullptr;
		if( !m_sources.m_instant )
			problem = "savestates aren't in this game";
		else if( m_sources.m_instant_problem )
			problem = m_sources.m_instant_problem( m_sources.m_context );

		if( !problem )
			return true;

		// no: say what they need.
		char line[ 256 ];
		std::snprintf( line, sizeof( line ), "[p2sr] %s", problem );
		say( print, context, line );

		return false;
	}

	bool Practice::save_savestate( std::size_t slot, print_fn_t print, void* context ) {
		return savestate_ready( slot, print, context ) && request_instant( false, slot, print, context );
	}

	bool Practice::load_savestate( std::size_t slot, print_fn_t print, void* context ) {
		if( !savestate_ready( slot, print, context ) )
			return false;

		// one taken on another map went when that map was left.
		if( std::strcmp( m_instant_slots[ slot - 1 ].m_map, m_sources.m_state->m_map ) != 0 ) {
			char line[ 64 ];
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u isn't saved on this map",
			               static_cast< unsigned >( slot ) );
			say( print, context, line );

			return false;
		}

		return request_instant( true, slot, print, context );
	}

	void Practice::savestate( int count, const char* const* arguments, print_fn_t print, void* context ) {
		// save or load, and which slot?
		const char* verb = count > 1 ? arguments[ 1 ] : "";
		std::size_t slot = 1;
		if( count > 2 && !parse_slot( arguments[ 2 ], slot ) ) {
			say( print, context, "[p2sr] savestate: the slot is a number from 1 to 9" );
			return;
		}

		// do it.
		if( equal_without_case( verb, "save" ) )
			save_savestate( slot, print, context );
		else if( equal_without_case( verb, "load" ) )
			load_savestate( slot, print, context );
		else
			say( print, context, "[p2sr] usage: p2sr_savestate save|load [1-9]" );
	}

	// ---- noclip and timescale -------------------------------------------------------

	void Practice::noclip( int count, const char* const* arguments, print_fn_t print, void* context ) {
		if( !allowed( feature_t::noclip, "noclip", print, context, true ) )
			return;

		// on or off as asked, or the other way round.
		const bool on = count > 1 ? arguments[ 1 ][ 0 ] != '0' : !m_restore.noclip( );

		// it needs sv_cheats.
		if( m_sources.m_state->m_coop_role == coop_role_t::guest ) {
			// the host's sv_cheats, which the game copies to its guest.
			float cheats = 0.0f;
			if( on && ( !m_sources.m_cvar( m_sources.m_context, "sv_cheats", cheats ) || cheats == 0.0f ) ) {
				say( print, context, "[p2sr] noclip needs sv_cheats on in the host's game" );
				return;
			}
		}
		else if( !cheats_on( print, context ) ) {
			return;
		}

		// switch it.
		if( !m_sources.m_run( m_sources.m_context, on ? "noclip 1" : "noclip 0" ) ) {
			say( print, context, "[p2sr] noclip: the console command couldn't run" );
			return;
		}

		m_restore.set_noclip( on );
	}

	void Practice::timescale( int count, const char* const* arguments, print_fn_t print, void* context ) {
		// a speed the game can run at?
		float value = 1.0f;
		if( count < 2 || !parse_timescale( arguments[ 1 ], value ) ) {
			say( print, context, "[p2sr] usage: p2sr_timescale <0.1 to 10>" );
			return;
		}

		if( !allowed( feature_t::timescale, "timescale", print, context ) || !cheats_on( print, context ) )
			return;

		// set it.
		char text[ 24 ], command[ 48 ];
		format_fixed( text, sizeof( text ), value, 3 );
		std::snprintf( command, sizeof( command ), "host_timescale %s", text );

		if( !m_sources.m_run( m_sources.m_context, command ) )
			say( print, context, "[p2sr] timescale: the console command couldn't run" );
	}

	void Practice::restore( ) {
		// the commands that put everything back.
		char              commands[ Restore::max_commands ][ Restore::command_length ];
		const std::size_t count = m_restore.take_commands( commands );
		const bool        keep  = m_sources.m_keep_cheats && m_sources.m_keep_cheats( m_sources.m_context );
		const bool        hold  = m_sources.m_guest_follows && m_sources.m_guest_follows( m_sources.m_context );

		for( std::size_t index = 0; index < count; ++index ) {
			const bool cheats = std::strncmp( commands[ index ], "sv_cheats", 9 ) == 0;

			// the run's category keeps cheats on.
			if( cheats && keep )
				continue;

			// a guest that follows this host needs them a moment longer.
			if( cheats && hold && hold_cheats( commands[ index ] ) )
				continue;

			m_sources.m_run( m_sources.m_context, commands[ index ] );
		}
	}

	bool Practice::hold_cheats( const char* command ) {
		if( !m_sources.m_events->add_listener< frame_event_t >( member_callback< &Practice::on_cheats_hold >, this ) )
			return false;

		copy_text( m_held_cheats, command );
		m_cheats_hold = cheats_hold_seconds;

		return true;
	}

	void Practice::release_cheats( ) {
		if( !m_held_cheats[ 0 ] )
			return;

		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &Practice::on_cheats_hold >, this );
		m_sources.m_run( m_sources.m_context, m_held_cheats );
		m_held_cheats[ 0 ] = '\0';
	}

	void Practice::on_cheats_hold( const frame_event_t& event ) {
		m_cheats_hold -= event.m_frame_time;

		if( m_cheats_hold <= 0.0f )
			release_cheats( );
	}

	const char* Practice::cheats_problem( ) const {
		if( !m_installed || m_sources.m_mode( m_sources.m_context ) != run_mode_t::practice )
			return nullptr;

		if( m_sources.m_state->m_coop_role == coop_role_t::guest )
			return "the host's game decides sv_cheats, so a coop guest can't turn it on";

		return m_cheats_failed ? "sv_cheats or host_timescale wasn't found" : nullptr;
	}

	// ---- events -------------------------------------------------------------------------

	void Practice::on_mode( const mode_changed_event_t& event ) {
		// run mode: nothing of the tools may stay.
		if( event.m_mode == run_mode_t::run ) {
			stop_segment( );
			restore( );

			return;
		}

		// an sv_cheats still held from the last switch to run goes first, so
		// the value from before is the one remembered.
		release_cheats( );

		// practice mode has cheats on from the start, not only once a tool is used.
		// a coop guest's game can't change the host's.
		if( event.m_mode == run_mode_t::practice && m_sources.m_state->m_coop_role != coop_role_t::guest )
			m_cheats_failed = !cheats_on( nullptr, nullptr );

		refresh_zones( m_sources.m_state->m_map );
	}

	void Practice::on_map( const map_loaded_event_t& event ) {
		stop_segment( );

		// another map drops the instant savestates; a reload of this one keeps them.
		const char* map = event.m_map ? event.m_map : "";
		for( instant_slot_t& slot : m_instant_slots ) {
			if( std::strcmp( slot.m_map, map ) != 0 )
				slot.m_map[ 0 ] = '\0';
		}

		// the zone choices follow the map, in practice mode only: run mode reads nothing.
		if( m_sources.m_mode( m_sources.m_context ) == run_mode_t::practice )
			refresh_zones( event.m_map );
		else
			m_zones.clear( );
	}
}
