#include "practice.h"

#include "console.h"
#include "run_mode/run_mode.h"
#include "text.h"
#include "timer/timer.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <system_error>

namespace p2sr::practice {
	namespace {
		void say( print_fn_t print, void* context, const char* line ) {
			if( print )
				print( context, line );
		}

		// what a toast shows of a line: without the console's "[p2sr] ".
		const char* shown( const char* line ) noexcept {
			constexpr char prefix[]{ "[p2sr] " };
			return std::strncmp( line, prefix, sizeof( prefix ) - 1 ) == 0 ? line + sizeof( prefix ) - 1 : line;
		}
	}

	void Practice::action_say( void* context, const char* line ) {
		console_print_line( nullptr, line );
		const auto& practice = *static_cast< const Practice* >( context );
		if( practice.m_sources.m_toast )
			practice.m_sources.m_toast( practice.m_sources.m_context, shown( line ) );
	}

	setting_id_t Practice::find_or_add( const setting_info_t& info ) {
		Config&            config  = *m_sources.m_config;
		const setting_id_t setting = config.find( info.m_name );
		return setting != invalid_setting ? setting : config.add( info );
	}

	std::size_t Practice::bookmark_slot( ) const noexcept {
		const std::int32_t slot = m_slot_setting != invalid_setting ? m_sources.m_config->integer( m_slot_setting ) : 1;
		return slot >= 1 && slot <= static_cast< std::int32_t >( bookmark_slots ) ? static_cast< std::size_t >( slot ) : 1;
	}

	std::size_t Practice::savestate_slot( ) const noexcept {
		const std::int32_t slot = m_savestate_slot_setting != invalid_setting ? m_sources.m_config->integer( m_savestate_slot_setting ) : 1;
		return slot >= 1 && slot <= static_cast< std::int32_t >( bookmark_slots ) ? static_cast< std::size_t >( slot ) : 1;
	}

	Practice::~Practice( ) {
		remove( );
	}

	bool Practice::install( const practice_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_config || !sources.m_state || !sources.m_run || !sources.m_cvar || !sources.m_mode || !sources.m_row )
			return false;

		m_sources = sources;
		bool ok   = m_sources.m_events->add_listener< mode_changed_event_t >( &on_mode, this ) && m_sources.m_events->add_listener< map_loaded_event_t >( &on_map, this ) &&
		          m_sources.m_events->add_listener< level_start_event_t >( &on_level_start, this );
		m_slot_setting           = find_or_add( { bookmark_slot_setting, "client", "Practice", "Bookmark slot", "The bookmark, 1 to 9, that Save bookmark and Load bookmark use.",
		                                          setting_type_t::integer, 1.0, 1.0, static_cast< double >( bookmark_slots ), nullptr } );
		m_savestate_slot_setting = find_or_add( { savestate_slot_setting, "client", "Practice", "Savestate slot", "The savestate, 1 to 9, that Save savestate and Load savestate use.",
		                                          setting_type_t::integer, 1.0, 1.0, static_cast< double >( bookmark_slots ), nullptr } );
		// #1102: the tools' rows, on the Session settings panel.
		m_tool_settings[ 0 ] = find_or_add( { noclip_row_setting, "client", "Practice", "Noclip", "Flies through walls and floors while on. The same as the Noclip bind.",
		                                      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		m_tool_settings[ 1 ] = find_or_add( { timescale_row_setting, "client", "Practice", "Timescale", "Plays at the Practice timescale while on. The same as the Timescale bind.",
		                                      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		m_timescale_setting  = find_or_add( { timescale_setting, "client", "Practice", "Practice timescale", "The game's speed while the Timescale bind has it switched on.",
		                                      setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr } );
		m_tool_settings[ 2 ] = find_or_add( { loop_row_setting, "client", "Practice", "Loop between splits",
		                                      "Plays the segment from the Loop start split to the Loop end split over and over while on. The same as the Loop between splits bind.",
		                                      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		m_tool_settings[ 3 ] = find_or_add( { bookmark_loop_row_setting, "client", "Practice", "Loop between bookmarks",
		                                      "Plays the segment from bookmark 1 to bookmark 2 on this map over and over while on. The same as the Loop between bookmarks bind.",
		                                      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		// #309: the loop between two split zones, picked from the map's
		// split set (the lists change with the map, see refresh_zones).
		setting_info_t zone{ split_loop_start_setting, "client", "Practice", "Loop start split", "The split zone Loop between splits starts in, from this map's splits.",
		                     setting_type_t::choice, 0.0, 0.0, 0.0, first_zone_choice };
		zone.m_choices       = m_zones.start_choices( );
		zone.m_choice_count  = SplitZones::choice_count;
		m_loop_start_setting = find_or_add( zone );
		zone.m_name          = split_loop_end_setting;
		zone.m_label         = "Loop end split";
		zone.m_description   = "The split zone that ends a pass of Loop between splits.";
		zone.m_default_text  = next_zone_choice;
		zone.m_choices       = m_zones.end_choices( );
		m_loop_end_setting   = find_or_add( zone );
		// #547: custom EHM's slot (one of the server's 8192) and serial (15
		// bits; 16384 is the one that misreads a handle).
		m_ehm_slot_setting   = find_or_add( { ehm_slot_setting, "client", "Practice", "EHM entity slot", "The entity slot, 0 to 8191, whose serial Set slot serial changes.",
		                                      setting_type_t::integer, 0.0, 0.0, 8191.0, nullptr } );
		m_ehm_serial_setting = find_or_add( { ehm_serial_setting, "client", "Practice", "EHM serial",
		                                      "The serial, 0 to 32767, Set slot serial gives the slot the next time its entity is removed. 16384 is the one that causes EHM.",
		                                      setting_type_t::integer, 16384.0, 0.0, 32767.0, nullptr } );
		// #1040: the host's say over its coop guest's bookmarks.
		m_guest_bookmarks_setting = find_or_add( { guest_bookmarks_setting, "client", "Practice", "Guest bookmarks",
		                                           "In Practice mode, lets your coop guest load its bookmarks, which moves its player in your game. Off refuses them.", setting_type_t::toggle,
		                                           1.0, 0.0, 1.0, nullptr } );
		const setting_id_t settings[]{ m_slot_setting, m_savestate_slot_setting, m_timescale_setting, m_loop_start_setting,
		                               m_loop_end_setting, m_ehm_slot_setting, m_ehm_serial_setting, m_guest_bookmarks_setting,
		                               m_tool_settings[ 0 ], m_tool_settings[ 1 ], m_tool_settings[ 2 ], m_tool_settings[ 3 ] };
		for( const setting_id_t setting : settings )
			ok = ok && setting != invalid_setting;
		m_installed = true;
		return ok;
	}

	bool Practice::action( const char* name ) {
		struct named_action_t {
			const char* m_name;
			void ( *m_run )( void* context );
		};

		static constexpr named_action_t actions[]{
		    { "save_bookmark", &save_bookmark_action },
		    { "load_bookmark", &load_bookmark_action },
		    { "save_savestate", &save_savestate_action },
		    { "load_savestate", &load_savestate_action },
		    { "noclip", &noclip_action },
		    { "timescale", &timescale_action },
		    { "restart_segment", &restart_segment_action },
		    { "loop_bookmarks", &loop_bookmarks_action },
		    { "loop_splits", &loop_splits_action },
		    { "slot_serial", &slot_serial_action },
		    { "retry_meeting", &retry_meeting_action },
		    { "loop_meetings", &loop_meetings_action },
		};
		for( const named_action_t& entry : actions ) {
			if( !name || std::strcmp( name, entry.m_name ) != 0 )
				continue;
			// a bind can run before the tools are installed, or after they failed to.
			if( m_installed )
				entry.m_run( this );
			else
				console_print_line( nullptr, "[p2sr] the practice tools are unavailable: p2sr_status says why" );
			return true;
		}
		return false;
	}

	void Practice::remove( ) {
		if( !m_installed )
			return;

		release_cheats( );
		m_sources.m_events->remove_listeners( this );
		m_listening_frame = false;
		m_loop.stop( );
		m_meet_loop = false;
		m_bookmarks.clear( );
		m_host_load_slot = 0;
		m_installed      = false;
	}

	bool Practice::allowed( feature_t row, const char* tool, print_fn_t print, void* context, bool on_guest ) const {
		char line[ 160 ];
		if( !m_installed || !m_sources.m_row( m_sources.m_context, row ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s is switched off or couldn't start in this game session", tool );
			say( print, context, line );
			return false;
		}
		if( !run_mode::require_practice( m_sources.m_mode( m_sources.m_context ), tool ) )
			return false;
		if( !on_guest && m_sources.m_state->m_coop_role == coop_role_t::guest ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s is unavailable on a coop guest: the host's game runs the server", tool );
			say( print, context, line );
			return false;
		}
		if( !m_sources.m_state->m_map[ 0 ] || m_sources.m_state->m_loading ) {
			std::snprintf( line, sizeof( line ), "[p2sr] %s works in a map", tool );
			say( print, context, line );
			return false;
		}
		return true;
	}

	bool Practice::cheats_on( print_fn_t print, void* context ) {
		float cheats = 0.0f, timescale = 1.0f;
		if( !m_sources.m_cvar( m_sources.m_context, "sv_cheats", cheats ) || !m_sources.m_cvar( m_sources.m_context, "host_timescale", timescale ) ) {
			say( print, context, "[p2sr] sv_cheats or host_timescale isn't there, so it couldn't be put back later; nothing changed" );
			return false;
		}
		m_restore.remember( static_cast< std::int32_t >( cheats ), timescale );
		return cheats != 0.0f || m_sources.m_run( m_sources.m_context, "sv_cheats 1" );
	}

	// ---- bookmarks ----------------------------------------------------------------

	bool Practice::host_takes_bookmarks( print_fn_t print, void* context ) const {
		if( m_sources.m_state->m_coop_role != coop_role_t::guest )
			return true;

		const char* problem = !m_sources.m_ask_host || !m_sources.m_host_problem ? "the coop link isn't running, and only the host's game can move a player"
		                                                                         : m_sources.m_host_problem( m_sources.m_context );
		if( !problem )
			return true;
		char line[ 256 ];
		std::snprintf( line, sizeof( line ), "[p2sr] bookmarks are unavailable on a coop guest: %s", problem );
		say( print, context, line );
		return false;
	}

	bool Practice::save_bookmark( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::teleports, "bookmarks", print, context, true ) || !host_takes_bookmarks( print, context ) )
			return false;

		char line[ 96 ];
		if( !m_bookmarks.save( slot, m_sources.m_state->m_map, m_sources.m_state->m_player ) ) {
			say( print, context, "[p2sr] bookmark: that slot doesn't exist (1 to 9)" );
			return false;
		}
		std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u saved", static_cast< unsigned >( slot ) );
		say( print, context, line );
		return true;
	}

	bool Practice::load_bookmark( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::teleports, "bookmarks", print, context, true ) || !host_takes_bookmarks( print, context ) )
			return false;

		const bookmark_t* bookmark = m_bookmarks.find( slot, m_sources.m_state->m_map );
		char              line[ 96 ];
		if( !bookmark ) {
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u isn't saved on this map", static_cast< unsigned >( slot ) );
			say( print, context, line );
			return false;
		}
		// a guest's goes to its host; the answer says how it went (#1040).
		if( m_sources.m_state->m_coop_role == coop_role_t::guest ) {
			if( !m_sources.m_ask_host( m_sources.m_context, *bookmark ) ) {
				say( print, context, "[p2sr] bookmark: the load couldn't be sent to your host" );
				return false;
			}
			m_host_load_slot = slot;
			return true;
		}
		if( !m_sources.m_teleport ) {
			say( print, context, "[p2sr] bookmarks can't load: the engine's teleport isn't available in this game session" );
			return false;
		}
		if( !m_sources.m_teleport( m_sources.m_context, &bookmark->m_position, &bookmark->m_angles, &bookmark->m_velocity ) ) {
			say( print, context, "[p2sr] bookmark: the teleport failed (no player on the server)" );
			return false;
		}
		std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u loaded", static_cast< unsigned >( slot ) );
		say( print, context, line );
		return true;
	}

	coop_teleport_answer_t Practice::guest_load( const vector_t& position, const vector_t& angles, const vector_t& velocity ) {
		const game_state_t& state = *m_sources.m_state;
		if( !m_installed || !m_sources.m_teleport_guest || !m_sources.m_row( m_sources.m_context, feature_t::teleports ) )
			return coop_teleport_answer_t::off;
		if( m_sources.m_mode( m_sources.m_context ) != run_mode_t::practice )
			return coop_teleport_answer_t::run_mode;
		if( !m_sources.m_config->toggle( m_guest_bookmarks_setting ) )
			return coop_teleport_answer_t::refused;
		if( !state.m_map[ 0 ] || state.m_loading )
			return coop_teleport_answer_t::busy;
		if( state.m_coop_role != coop_role_t::host || !m_sources.m_teleport_guest( m_sources.m_context, &position, &angles, &velocity ) )
			return coop_teleport_answer_t::failed;

		console_detail( "[p2sr] bookmarks: moved your coop guest to its bookmark\n" );
		return coop_teleport_answer_t::done;
	}

	void Practice::host_answered( coop_teleport_answer_t answer ) {
		const std::size_t slot = m_host_load_slot;
		if( !slot )
			return;

		m_host_load_slot = 0;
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
		char line[ 160 ];
		if( why )
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u didn't load: %s", static_cast< unsigned >( slot ), why );
		else
			std::snprintf( line, sizeof( line ), "[p2sr] bookmark %u loaded", static_cast< unsigned >( slot ) );
		action_say( this, line );
	}

	void Practice::bookmark( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const char* verb = count > 1 ? arguments[ 1 ] : "";
		std::size_t slot = 1;
		if( count > 2 && !parse_slot( arguments[ 2 ], slot ) ) {
			say( print, context, "[p2sr] bookmark: the slot is a number from 1 to 9" );
			return;
		}
		if( equal_without_case( verb, "save" ) )
			save_bookmark( slot, print, context );
		else if( equal_without_case( verb, "load" ) )
			load_bookmark( slot, print, context );
		else
			say( print, context, "[p2sr] usage: p2sr_bookmark save|load [1-9]" );
	}

	// ---- savestates ---------------------------------------------------------------------

	void Practice::instant_done( void* context, const instant_done_t& done ) {
		auto& practice = *static_cast< Practice* >( context );
		if( done.m_slot < 1 || done.m_slot > practice.m_instant_slots.size( ) )
			return;

		instant_slot_t& kept = practice.m_instant_slots[ done.m_slot - 1 ];
		char            line[ 256 ];
		if( !done.m_ok ) {
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u couldn't %s: %s", static_cast< unsigned >( done.m_slot ), done.m_load ? "load" : "be saved", done.m_error );
		} else if( !done.m_load ) {
			// the attempt and the split triggers as they are at the copy.
			std::snprintf( kept.m_map, sizeof( kept.m_map ), "%s", practice.m_sources.m_state->m_map );
			kept.m_timer = timer::timer_snapshot_t{ };
			if( practice.m_sources.m_timer )
				practice.m_sources.m_timer->save_state( kept.m_timer );
			kept.m_triggers = triggers::Matcher::progress_t{ };
			if( practice.m_sources.m_triggers )
				practice.m_sources.m_triggers->save_progress( kept.m_triggers );
			if( done.m_slot == meeting_slot )
				std::snprintf( line, sizeof( line ), "[p2sr] practice: the meeting point's savestate was taken (%u MB)", static_cast< unsigned >( done.m_bytes >> 20 ) );
			else
				std::snprintf( line, sizeof( line ), "[p2sr] savestate %u saved (%u MB)", static_cast< unsigned >( done.m_slot ), static_cast< unsigned >( done.m_bytes >> 20 ) );
		} else {
			if( practice.m_sources.m_timer )
				practice.m_sources.m_timer->restore_state( kept.m_timer );
			if( practice.m_sources.m_triggers )
				practice.m_sources.m_triggers->restore_progress( kept.m_triggers );
			if( done.m_slot == meeting_slot )
				copy_text( line, "[p2sr] back at the last meeting point" );
			else
				std::snprintf( line, sizeof( line ), "[p2sr] savestate %u loaded in %.0f ms", static_cast< unsigned >( done.m_slot ), done.m_ms );
		}
		// the automatic save at a meeting point is the test's line, never the player's.
		if( done.m_slot == meeting_slot && !done.m_load && done.m_ok )
			console_detail( "%s\n", line );
		else
			say( practice.m_instant_print, practice.m_instant_print_context, line );
	}

	bool Practice::request_instant( bool load, std::size_t slot, print_fn_t print, void* context ) {
		// online, the partner's game goes on: its connection wouldn't survive
		// a load. split screen has both players in this game (#771).
		const bool splitscreen = m_sources.m_splitscreen && m_sources.m_splitscreen( m_sources.m_context );
		if( m_sources.m_state->m_coop_role != coop_role_t::none && !splitscreen ) {
			say( print, context, "[p2sr] savestates don't work in online coop, only in split screen" );
			return false;
		}
		if( !m_sources.m_instant( m_sources.m_context, load, slot ) ) {
			say( print, context, "[p2sr] savestate: one is being saved or loaded already" );
			return false;
		}
		m_instant_print         = print;
		m_instant_print_context = context;
		return true;
	}

	// savestates are instant ones or none (#1019): without them a save or
	// load only says what they need.
	bool Practice::savestate_ready( std::size_t slot, print_fn_t print, void* context ) {
		if( !allowed( feature_t::savestates, "savestates", print, context ) || slot < 1 || slot > m_instant_slots.size( ) )
			return false;

		const char* problem = !m_sources.m_instant          ? "savestates aren't in this game"
		                      : m_sources.m_instant_problem ? m_sources.m_instant_problem( m_sources.m_context )
		                                                    : nullptr;
		if( !problem )
			return true;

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
			std::snprintf( line, sizeof( line ), "[p2sr] savestate %u isn't saved on this map", static_cast< unsigned >( slot ) );
			say( print, context, line );
			return false;
		}
		return request_instant( true, slot, print, context );
	}

	// RP8 (#1428): the last meeting point is meeting_slot's savestate on
	// this map; before one was met it is the level's start, which the
	// restart key's path goes back to.
	bool Practice::retry_meeting( print_fn_t print, void* context ) {
		if( !savestate_ready( meeting_slot, print, context ) )
			return false;
		if( std::strcmp( m_instant_slots[ meeting_slot - 1 ].m_map, m_sources.m_state->m_map ) == 0 )
			return request_instant( true, meeting_slot, print, context );
		if( !m_sources.m_restart || !m_sources.m_restart( m_sources.m_context ) ) {
			say( print, context, "[p2sr] Retry from meeting point: the level couldn't restart" );
			return false;
		}
		return true;
	}

	void Practice::meeting_met( bool exit, std::int32_t tick ) {
		if( !m_installed || m_sources.m_mode( m_sources.m_context ) != run_mode_t::practice )
			return;
		if( m_meet_loop ) {
			// shown, so formatting it here is fine: once per pass.
			char time[ 32 ], line[ 64 ];
			timer::format_time( tick - m_meet_tick, time, sizeof( time ), m_sources.m_state->m_interval_per_tick );
			std::snprintf( line, sizeof( line ), "Segment %s", time );
			if( m_sources.m_toast )
				m_sources.m_toast( m_sources.m_context, line );
			console_detail( "[p2sr] segment: %s, from meeting point to meeting point\n", time );
			m_meet_loop = retry_meeting( nullptr, nullptr );
			if( !m_meet_loop )
				action_say( this, "[p2sr] meeting point loop stopped: the last meeting point couldn't load" );
			return;
		}
		// past the exit there is nothing left to retry.
		if( !exit && savestate_ready( meeting_slot, nullptr, nullptr ) && request_instant( false, meeting_slot, nullptr, nullptr ) )
			m_meet_tick = tick;
	}

	void Practice::savestate( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const char* verb = count > 1 ? arguments[ 1 ] : "";
		std::size_t slot = 1;
		if( count > 2 && !parse_slot( arguments[ 2 ], slot ) ) {
			say( print, context, "[p2sr] savestate: the slot is a number from 1 to 9" );
			return;
		}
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

		bool on = !m_restore.noclip( );
		if( count > 1 )
			on = arguments[ 1 ][ 0 ] != '0';
		if( m_sources.m_state->m_coop_role == coop_role_t::guest ) {
			// the host's sv_cheats, which the game copies to its guest.
			float cheats = 0.0f;
			if( on && ( !m_sources.m_cvar( m_sources.m_context, "sv_cheats", cheats ) || cheats == 0.0f ) ) {
				say( print, context, "[p2sr] noclip needs sv_cheats on in the host's game" );
				return;
			}
		} else if( !cheats_on( print, context ) ) {
			return;
		}

		if( !m_sources.m_run( m_sources.m_context, on ? "noclip 1" : "noclip 0" ) ) {
			say( print, context, "[p2sr] noclip: the console command couldn't run" );
			return;
		}
		m_restore.set_noclip( on );
	}

	void Practice::timescale( int count, const char* const* arguments, print_fn_t print, void* context ) {
		float value = 1.0f;
		if( count < 2 || !parse_timescale( arguments[ 1 ], value ) ) {
			say( print, context, "[p2sr] usage: p2sr_timescale <0.1 to 10>" );
			return;
		}
		if( !allowed( feature_t::timescale, "timescale", print, context ) || !cheats_on( print, context ) )
			return;

		char text[ 24 ], command[ 48 ];
		format_fixed( text, sizeof( text ), value, 3 );
		std::snprintf( command, sizeof( command ), "host_timescale %s", text );
		if( !m_sources.m_run( m_sources.m_context, command ) )
			say( print, context, "[p2sr] timescale: the console command couldn't run" );
	}

	void Practice::restore( ) {
		char              commands[ Restore::max_commands ][ Restore::command_length ];
		const std::size_t count = m_restore.take_commands( commands );
		const bool        keep  = m_sources.m_keep_cheats && m_sources.m_keep_cheats( m_sources.m_context );
		const bool        hold  = m_sources.m_guest_follows && m_sources.m_guest_follows( m_sources.m_context );
		for( std::size_t index = 0; index < count; ++index ) {
			const bool cheats = std::strncmp( commands[ index ], "sv_cheats", 9 ) == 0;
			if( cheats && keep )
				continue;
			if( cheats && hold && m_sources.m_events->add_listener< frame_event_t >( &on_cheats_hold, this ) ) {
				copy_text( m_held_cheats, commands[ index ] );
				m_cheats_hold = cheats_hold_seconds;
				continue;
			}
			m_sources.m_run( m_sources.m_context, commands[ index ] );
		}
	}

	bool Practice::release_cheats( ) {
		if( !m_held_cheats[ 0 ] )
			return false;

		m_sources.m_events->remove_listener< frame_event_t >( &on_cheats_hold, this );
		m_sources.m_run( m_sources.m_context, m_held_cheats );
		m_held_cheats[ 0 ] = '\0';
		return true;
	}

	void Practice::on_cheats_hold( void* context, const frame_event_t& event ) {
		auto& practice = *static_cast< Practice* >( context );
		practice.m_cheats_hold -= event.m_frame_time;
		if( practice.m_cheats_hold <= 0.0f )
			practice.release_cheats( );
	}

	const char* Practice::cheats_problem( ) const {
		if( !m_installed || m_sources.m_mode( m_sources.m_context ) != run_mode_t::practice )
			return nullptr;
		if( m_sources.m_state->m_coop_role == coop_role_t::guest )
			return "the host's game decides sv_cheats, so a coop guest can't turn it on";

		return m_cheats_failed ? "sv_cheats or host_timescale wasn't found" : nullptr;
	}

	// ---- segment loops ----------------------------------------------------------------

	bool Practice::to_segment_start( ) {
		const segment_t& segment = m_loop.segment( );
		const vector_t   still{ };
		return m_sources.m_teleport && m_sources.m_teleport( m_sources.m_context, &segment.m_start, &segment.m_angles, &still );
	}

	bool Practice::start_segment( const segment_t& segment, const char* stop_control, print_fn_t print, void* context ) {
		if( !m_sources.m_teleport ) {
			say( print, context, "[p2sr] segment: the engine's teleport isn't available in this game session" );
			return false;
		}
		m_loop.start( segment, m_sources.m_state->m_tick );
		if( !to_segment_start( ) ) {
			m_loop.stop( );
			say( print, context, "[p2sr] segment: the teleport to its start failed" );
			return false;
		}
		if( !m_listening_frame )
			m_listening_frame = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		char line[ 160 ];
		std::snprintf( line, sizeof( line ), "[p2sr] segment loops: reach its end to see its time; Restart segment goes back, %s ends it", stop_control );
		say( print, context, line );
		return true;
	}

	void Practice::refresh_zones( const char* map ) {
		triggers::trigger_set_t set;
		std::string             error;
		if( m_sources.m_user_data && map && map[ 0 ] && triggers::load_for_map( m_sources.m_user_data, map, set, error ) )
			m_zones.set( set );
		else
			m_zones.clear( );
	}

	bool Practice::start_split_segment( const char* start, const char* end, print_fn_t print, void* context ) {
		// the map's split trigger set, read once here: a zone rule's box is
		// where the segment starts or ends. the choices follow what was read.
		const char*             map = m_sources.m_state->m_map;
		triggers::trigger_set_t set;
		std::string             error;
		if( !m_sources.m_user_data || !triggers::load_for_map( m_sources.m_user_data, map, set, error ) ) {
			m_zones.clear( );
			say( print, context, error.empty( ) ? "[p2sr] segment: this map has no split triggers" : ( "[p2sr] segment: " + error ).c_str( ) );
			return false;
		}
		m_zones.set( set );

		const triggers::rule_t *first = nullptr, *second = nullptr;
		if( !pick_split_zones( set, start, end, first, second ) ) {
			say( print, context, m_zones.count( ) < 2 ? "[p2sr] segment: this map's splits have fewer than two zones" : "[p2sr] segment: pick two different split zones of this map in Loop start split and Loop end split" );
			return false;
		}
		segment_t segment{ };
		segment.m_start       = zone_floor( first->m_zone );
		segment.m_angles      = m_sources.m_state->m_player.m_angles;
		segment.m_end_is_zone = true;
		segment.m_zone        = second->m_zone;
		return start_segment( segment, "Loop between splits", print, context );
	}

	void Practice::stop_segment( ) {
		m_loop.stop( );
		if( m_listening_frame )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_listening_frame = false;
	}

	void Practice::segment( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const char* verb = count > 1 ? arguments[ 1 ] : "";
		if( equal_without_case( verb, "stop" ) ) {
			stop_segment( );
			say( print, context, "[p2sr] segment loop stopped" );
			return;
		}
		if( !allowed( feature_t::segment_loops, "segment loops", print, context ) )
			return;

		if( equal_without_case( verb, "again" ) ) {
			if( !m_loop.running( ) )
				say( print, context, "[p2sr] no segment loop is running" );
			else if( to_segment_start( ) )
				m_loop.restart( m_sources.m_state->m_tick );
			return;
		}

		const char* map = m_sources.m_state->m_map;
		segment_t   segment{ };
		if( equal_without_case( verb, "bookmarks" ) && count > 3 ) {
			std::size_t first = 0, second = 0;
			if( !parse_slot( arguments[ 2 ], first ) || !parse_slot( arguments[ 3 ], second ) ) {
				say( print, context, "[p2sr] segment: bookmarks are numbers from 1 to 9" );
				return;
			}
			const bookmark_t* start = m_bookmarks.find( first, map );
			const bookmark_t* end   = m_bookmarks.find( second, map );
			if( !start || !end ) {
				say( print, context, "[p2sr] segment: save both bookmarks on this map first" );
				return;
			}
			segment.m_start  = start->m_position;
			segment.m_angles = start->m_angles;
			segment.m_end    = end->m_position;
			start_segment( segment, "Loop between bookmarks", print, context );
			return;
		}
		if( equal_without_case( verb, "splits" ) && count > 3 ) {
			start_split_segment( arguments[ 2 ], arguments[ 3 ], print, context );
			return;
		}
		say( print, context, "[p2sr] usage: p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop" );
	}

	// ---- events -------------------------------------------------------------------------

	void Practice::on_frame( void* context, const frame_event_t& ) {
		auto&               practice = *static_cast< Practice* >( context );
		const game_state_t& state    = *practice.m_sources.m_state;
		std::int32_t        ticks    = 0;
		if( state.m_loading || state.m_paused || !practice.m_loop.frame( state.m_player.m_position, state.m_tick, ticks ) )
			return;

		// shown, so formatting it here is fine: once per pass.
		char time[ 32 ], line[ 64 ];
		timer::format_time( ticks, time, sizeof( time ), state.m_interval_per_tick );
		std::snprintf( line, sizeof( line ), "Segment %s", time );
		if( practice.m_sources.m_toast )
			practice.m_sources.m_toast( practice.m_sources.m_context, line );
		console_detail( "[p2sr] segment: %s\n", time );
		if( practice.to_segment_start( ) )
			practice.m_loop.restart( state.m_tick );
		else
			practice.stop_segment( );
	}

	// the level's start is the first meeting point (#1428): a savestate of
	// an earlier one goes.
	void Practice::on_level_start( void* context, const level_start_event_t& event ) {
		auto& practice                                          = *static_cast< Practice* >( context );
		practice.m_meet_tick                                    = event.m_tick;
		practice.m_instant_slots[ meeting_slot - 1 ].m_map[ 0 ] = '\0';
	}

	void Practice::on_mode( void* context, const mode_changed_event_t& event ) {
		auto& practice = *static_cast< Practice* >( context );
		if( event.m_mode != run_mode_t::run ) {
			// practice mode has cheats on from the start, not only once a
			// tool is used; the value from before is put back on run mode.
			// a coop guest's game can't change the host's. an sv_cheats
			// still held from the last switch to run (#844) goes first, so
			// the value from before is the one remembered.
			practice.release_cheats( );
			if( event.m_mode == run_mode_t::practice && practice.m_sources.m_state->m_coop_role != coop_role_t::guest )
				practice.m_cheats_failed = !practice.cheats_on( nullptr, nullptr );
			practice.refresh_zones( practice.m_sources.m_state->m_map );
			return;
		}

		// run mode: nothing of the tools may stay.
		practice.stop_segment( );
		practice.m_meet_loop = false;
		practice.restore( );
	}

	// the zone choices follow the map, in practice mode only: run mode reads nothing.
	void Practice::on_map( void* context, const map_loaded_event_t& event ) {
		auto& practice = *static_cast< Practice* >( context );
		practice.stop_segment( );
		// a meeting point loop's start may be this level's start, which reloads it.
		if( std::strcmp( practice.m_sources.m_state->m_map, event.m_map ? event.m_map : "" ) != 0 )
			practice.m_meet_loop = false;
		// another map drops the instant savestates; a reload of this one keeps them.
		for( instant_slot_t& slot : practice.m_instant_slots )
			if( std::strcmp( slot.m_map, event.m_map ? event.m_map : "" ) != 0 )
				slot.m_map[ 0 ] = '\0';
		if( practice.m_sources.m_mode( practice.m_sources.m_context ) == run_mode_t::practice )
			practice.refresh_zones( event.m_map );
		else
			practice.m_zones.clear( );
	}

	void Practice::save_bookmark_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		practice.save_bookmark( practice.bookmark_slot( ), &action_say, context );
	}

	void Practice::load_bookmark_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		practice.load_bookmark( practice.bookmark_slot( ), &action_say, context );
	}

	void Practice::save_savestate_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		practice.save_savestate( practice.savestate_slot( ), &action_say, context );
	}

	void Practice::load_savestate_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		practice.load_savestate( practice.savestate_slot( ), &action_say, context );
	}

	void Practice::restart_segment_action( void* context ) {
		const char* arguments[ 2 ]{ "p2sr_segment", "again" };
		static_cast< Practice* >( context )->segment( 2, arguments, &action_say, context );
	}

	void Practice::noclip_action( void* context ) {
		const char* arguments[ 1 ]{ "p2sr_noclip" };
		static_cast< Practice* >( context )->noclip( 1, arguments, &action_say, context );
	}

	bool Practice::timescaled( ) const {
		float current = 1.0f;
		return m_installed && m_sources.m_cvar( m_sources.m_context, "host_timescale", current ) && !( current > 0.999f && current < 1.001f );
	}

	// normal speed when the game runs at another, else the practice timescale.
	void Practice::timescale_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		float current  = 1.0f;
		practice.m_sources.m_cvar( practice.m_sources.m_context, "host_timescale", current );
		const float wanted = practice.m_timescale_setting != invalid_setting ? practice.m_sources.m_config->decimal( practice.m_timescale_setting ) : 0.5f;
		char        text[ 24 ];
		format_fixed( text, sizeof( text ), current > 0.999f && current < 1.001f ? wanted : 1.0f, 3 );
		const char* arguments[ 2 ]{ "p2sr_timescale", text };
		practice.timescale( 2, arguments, &action_say, context );
	}

	// the segment from bookmark 1 to bookmark 2, or the end of the loop.
	void Practice::loop_bookmarks_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		if( practice.m_loop.running( ) ) {
			const char* arguments[ 2 ]{ "p2sr_segment", "stop" };
			practice.segment( 2, arguments, &action_say, context );
			return;
		}
		const char* arguments[ 4 ]{ "p2sr_segment", "bookmarks", "1", "2" };
		practice.segment( 4, arguments, &action_say, context );
	}

	// #309: the segment between the two split zones picked in Settings, or
	// the end of the loop.
	void Practice::loop_splits_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		if( practice.m_loop.running( ) ) {
			const char* arguments[ 2 ]{ "p2sr_segment", "stop" };
			practice.segment( 2, arguments, &action_say, context );
			return;
		}
		const Config& config = *practice.m_sources.m_config;
		const char*   arguments[ 4 ]{ "p2sr_segment", "splits", config.text( practice.m_loop_start_setting ), config.text( practice.m_loop_end_setting ) };
		practice.segment( 4, arguments, &action_say, context );
	}

	// #547: custom EHM. the fixes own the server's entity removal; the key
	// asks them through their command, which prints what it did, and the
	// player sees a toast.
	void Practice::slot_serial_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		if( !practice.allowed( feature_t::custom_ehm, "custom EHM", &action_say, context ) )
			return;

		const Config&      config = *practice.m_sources.m_config;
		const std::int32_t slot   = config.integer( practice.m_ehm_slot_setting );
		const std::int32_t serial = config.integer( practice.m_ehm_serial_setting );
		char               command[ 48 ], line[ 96 ];
		std::snprintf( command, sizeof( command ), "p2sr_slot_serial %d %d", static_cast< int >( slot ), static_cast< int >( serial ) );
		if( !practice.m_sources.m_run( practice.m_sources.m_context, command ) ) {
			action_say( context, "[p2sr] custom EHM: the console command couldn't run" );
			return;
		}
		std::snprintf( line, sizeof( line ), "Entity slot %d gets serial %d when its entity is removed", static_cast< int >( slot ), static_cast< int >( serial ) );
		if( practice.m_sources.m_toast )
			practice.m_sources.m_toast( practice.m_sources.m_context, line );
	}

	void Practice::retry_meeting_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		if( practice.allowed( feature_t::savestates, "Retry from meeting point", &action_say, context ) )
			practice.retry_meeting( &action_say, context );
	}

	// #1428: the segment from the last meeting point to the next, over and
	// over, or the end of that loop.
	void Practice::loop_meetings_action( void* context ) {
		auto& practice = *static_cast< Practice* >( context );
		if( practice.m_meet_loop ) {
			practice.m_meet_loop = false;
			action_say( context, "[p2sr] meeting point loop stopped" );
			return;
		}
		if( !practice.allowed( feature_t::segment_loops, "segment loops", &action_say, context ) ||
		    !practice.allowed( feature_t::savestates, "Retry from meeting point", &action_say, context ) )
			return;
		practice.stop_segment( );
		if( !practice.retry_meeting( &action_say, context ) )
			return;
		practice.m_meet_loop = true;
		action_say( context, "[p2sr] segment loops from the last meeting point to the next; Loop between meeting points ends it" );
	}
}
