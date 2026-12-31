#include "board_import.h"

#include "clock.h"
#include "board_maps.h"
#include "board_runs.h"
#include "boards.h"
#include "checkpoints.h"
#include "challenge_mode/cm_model.h"
#include "display_format.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <system_error>

namespace p2sr::boards {
	void import_pbs( const std::vector< leaderboard::score_t >& scores, std::vector< board_pb_t >& out ) {
		out.clear( );

		for( const leaderboard::score_t& score : scores ) {
			// only the maps the client knows, with a time.
			const std::int32_t index = board_map_index( score.m_map );
			if( index < 0 || score.m_score < 0 )
				continue;

			const char*        map   = cm_maps[ static_cast< std::size_t >( index ) ].m_file;
			const std::int32_t ticks = ticks_from_centiseconds( score.m_score, default_interval_per_tick );

			// a map the boards list twice keeps its best time.
			const auto known = std::find_if(
			    out.begin( ), out.end( ), [ & ]( const board_pb_t& pb ) { return std::strcmp( pb.m_map, map ) == 0; } );
			if( known != out.end( ) ) {
				known->m_ticks = std::min( known->m_ticks, ticks );
				continue;
			}

			// the first time on this map.
			board_pb_t pb{ };
			copy_text( pb.m_map, map );
			pb.m_ticks  = ticks;
			pb.m_set_at = parse_utc( score.m_timestamp );
			out.push_back( pb );
		}
	}

	void import_history( const char* map, const std::vector< leaderboard::change_t >& changes,
	                     std::vector< pb_t >& out ) {
		const char* id = map ? board_map_id( map ) : nullptr;
		if( !id )
			return;

		// the chamber's own runs, newest first.
		std::vector< const leaderboard::change_t* > runs;

		for( const leaderboard::change_t& change : changes ) {
			if( std::strcmp( change.m_map, id ) == 0 && change.m_score >= 0 )
				runs.push_back( &change );
		}

		// each run replaced the one after it; the oldest replaced none the boards know of.
		for( std::size_t index = 0; index < runs.size( ); ++index ) {
			pb_t pb{ };
			copy_text( pb.m_map, map );
			copy_text( pb.m_category, timer::cm_category );
			pb.m_ticks          = ticks_from_centiseconds( runs[ index ]->m_score, default_interval_per_tick );
			pb.m_previous_ticks = index + 1 < runs.size( )
			                          ? ticks_from_centiseconds( runs[ index + 1 ]->m_score, default_interval_per_tick )
			                          : no_time;
			pb.m_set_at         = parse_utc( runs[ index ]->m_timestamp );
			pb.m_board          = true;
			out.push_back( pb );
		}
	}

	void import_golds( const triggers::trigger_set_t& set, const char* map, const leaderboard::segment_t* segments,
	                   std::size_t count, std::vector< board_gold_t >& golds ) {
		if( !map || !segments || count == 0 )
			return;

		// the splits of the run that this chamber's rules name.
		std::vector< split_t > splits( max_store_splits );

		const std::size_t matched = match_segments( set, segments, count, splits.data( ), splits.size( ) );
		if( matched == 0 )
			return;

		// the finish is at the end of every segment.
		std::int64_t total{ };

		for( std::size_t index = 0; index < count; ++index )
			total += segments[ index ].m_ticks;

		split_t finish{ };
		copy_text( finish.m_name, triggers::finish_name( set ) );
		finish.m_ticks = static_cast< std::int32_t >( total );

		// turn the split times into segment times, as the store counts golds for a run played here.
		std::vector< split_t > bests( max_run_segments );

		const std::size_t best_count = run_segments( splits.data( ), matched, finish, bests.data( ), bests.size( ) );

		for( std::size_t index = 0; index < best_count; ++index ) {
			const split_t& split = bests[ index ];
			const auto     gold  = std::find_if( golds.begin( ), golds.end( ), [ & ]( const board_gold_t& known ) {
                return std::strcmp( known.m_map, map ) == 0 && std::strcmp( known.m_segment.m_name, split.m_name ) == 0;
            } );

			// a gold that is known already keeps the faster time.
			if( gold != golds.end( ) ) {
				gold->m_segment.m_ticks = std::min( gold->m_segment.m_ticks, split.m_ticks );
				continue;
			}

			board_gold_t added{ };
			copy_text( added.m_map, map );
			added.m_segment = split;
			golds.push_back( added );
		}
	}

	void format_import_summary( std::size_t pbs, std::size_t golds, std::size_t history, char* buffer,
	                            std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		copy_text( buffer, size,
		           "Imported from the boards: " + display::count_text( pbs, "PB", "PBs" ) + ", " +
		               display::count_text( golds, "gold", "golds" ) + " and " +
		               display::count_text( history, "PB history entry", "PB history entries" ) );
	}

	BoardImport::~BoardImport( ) {
		stop_loader( );
	}

	void BoardImport::start( const char* profile, const char* user_data, std::int64_t interval_ms,
	                         std::int64_t begun ) {
		stop_loader( );

		// remember who to import, and how fast to ask.
		m_profile     = profile ? profile : "";
		m_user_data   = user_data ? user_data : "";
		m_interval_ms = interval_ms;
		m_begun       = begun;

		// begin with their scores, right away.
		m_state      = import_state_t::running;
		m_phase      = phase_t::scores;
		m_next_at_ms = 0;
		m_request    = invalid_board_request;

		// forget what an earlier import collected.
		m_maps.clear( );
		m_map_cursor = 0;
		m_changes.clear( );
		m_change_cursor = 0;
		m_pbs.clear( );
		m_history.clear( );
		m_golds.clear( );

		for( triggers::trigger_set_t& set : m_sets )
			set = { };

		// without a folder there are no trigger sets, and so no golds.
		m_sets_ready.store( m_user_data.empty( ), std::memory_order_release );

		if( m_user_data.empty( ) )
			return;

		// read the trigger sets while the first requests are out; without a thread there are none.
		try {
			m_loader = std::thread{ [ this ] { load_sets( ); } };
		} catch( const std::system_error& ) {
			m_sets_ready.store( true, std::memory_order_release );
		}
	}

	// on the loader's thread: every chamber's trigger set.
	void BoardImport::load_sets( ) {
		std::string error;

		for( std::size_t index = 0; index < cm_map_count; ++index ) {
			if( !triggers::load_for_map( m_user_data.c_str( ), cm_maps[ index ].m_file, m_sets[ index ], error ) )
				m_sets[ index ] = { };
		}

		// from here on the game thread may read them.
		m_sets_ready.store( true, std::memory_order_release );
	}

	void BoardImport::cancel( Leaderboard* leaderboard ) {
		if( leaderboard && m_request != invalid_board_request )
			leaderboard->cancel( m_request );

		m_request = invalid_board_request;

		if( running( ) )
			m_state = import_state_t::idle;

		stop_loader( );
	}

	float BoardImport::share( ) const noexcept {
		if( m_maps.empty( ) )
			return 0.0f;

		// the current chamber's part.
		const float runs    = static_cast< float >( m_changes.size( ) );
		const float chamber = m_changes.empty( ) ? 0.0f : static_cast< float >( m_change_cursor ) / runs;

		return ( 1.0f + static_cast< float >( m_map_cursor ) + chamber ) / static_cast< float >( 1 + m_maps.size( ) );
	}

	std::string BoardImport::progress_text( const char* what ) const {
		if( m_maps.empty( ) )
			return what;

		char done[ 24 ]{ };
		display::format_count( m_map_cursor, m_maps.size( ), done, sizeof( done ) );

		return std::string{ what } + display::middle_dot + done + " chambers";
	}

	void BoardImport::stop_loader( ) {
		if( m_loader.joinable( ) )
			m_loader.join( );
	}

	void BoardImport::fail( ) {
		m_state   = import_state_t::failed;
		m_request = invalid_board_request;
		stop_loader( );
	}

	void BoardImport::next_chamber( ) {
		++m_map_cursor;
		m_changes.clear( );
		m_change_cursor = 0;
		m_phase         = m_map_cursor < m_maps.size( ) ? phase_t::changelog : phase_t::write;
	}

	void BoardImport::take( board_result_t& result ) {
		m_request = invalid_board_request;

		// the boards weren't asked, so they need no pause.
		if( result.m_kept )
			m_next_at_ms = 0;

		// a cached answer is still the player's data; anything else stops the import.
		if( !holds_data( result.m_status ) ) {
			fail( );
			return;
		}

		switch( m_phase ) {
		case phase_t::scores:
			take_scores( result );
			break;
		case phase_t::changelog:
			m_changes = std::move( result.m_changes );
			import_history( cm_maps[ m_maps[ m_map_cursor ] ].m_file, m_changes, m_history );
			m_change_cursor = 0;
			m_phase         = phase_t::segments;

			break;
		case phase_t::segments: {
			const std::size_t map = m_maps[ m_map_cursor ];
			import_golds( m_sets[ map ], cm_maps[ map ].m_file, result.m_segments.data( ), result.m_segments.size( ),
			              m_golds );

			// that was the chamber's last run.
			if( ++m_change_cursor >= m_changes.size( ) )
				next_chamber( );

			break;
		}
		default:
			break;
		}
	}

	// the scores say which chambers have a PB, and so a history to ask for.
	void BoardImport::take_scores( const board_result_t& result ) {
		import_pbs( result.m_scores, m_pbs );

		for( const board_pb_t& pb : m_pbs ) {
			const std::int32_t index = cm::map_index( pb.m_map );
			if( index >= 0 )
				m_maps.push_back( static_cast< std::size_t >( index ) );
		}

		std::sort( m_maps.begin( ), m_maps.end( ) );
		m_map_cursor = 0;
		m_phase      = m_maps.empty( ) ? phase_t::write : phase_t::changelog;
	}

	import_state_t BoardImport::step( Leaderboard& leaderboard, Store& store, std::int64_t now_ms ) {
		// nothing to do while an answer is still out.
		if( !running( ) || m_request != invalid_board_request )
			return m_state;

		// skip the chambers whose segments would match nothing: no split rules, or no runs.
		while( m_phase == phase_t::segments ) {
			if( !m_sets_ready.load( std::memory_order_acquire ) )
				return m_state;

			if( m_change_cursor < m_changes.size( ) && any_rule_splits( m_sets[ m_maps[ m_map_cursor ] ] ) )
				break;

			next_chamber( );
		}

		// every answer is in: write all of it at once.
		if( m_phase == phase_t::write ) {
			store.import_board( timer::cm_category, { m_pbs.data( ), m_pbs.size( ) },
			                    { m_history.data( ), m_history.size( ) }, { m_golds.data( ), m_golds.size( ) } );
			m_state = import_state_t::done;
			stop_loader( );

			return m_state;
		}

		// not too fast: the boards get a pause between two requests.
		if( now_ms < m_next_at_ms )
			return m_state;

		// ask for what comes next.
		switch( m_phase ) {
		case phase_t::scores:
			m_request = leaderboard.request_scores( m_profile.c_str( ) );
			break;
		case phase_t::changelog:
			m_request = leaderboard.request_changelog( m_profile.c_str( ),
			                                           board_map_id( cm_maps[ m_maps[ m_map_cursor ] ].m_file ) );
			break;
		default:
			m_request = leaderboard.request_segments( m_changes[ m_change_cursor ].m_id, m_begun );
			break;
		}

		if( m_request == invalid_board_request ) {
			fail( );
			return m_state;
		}

		m_next_at_ms = now_ms + m_interval_ms;
		return m_state;
	}

	// -- started and driven by Boards --

	// the player's data is imported once per Steam ID, as soon as the game told
	// who they are. one that wasn't finished goes on.
	void Boards::first_import( ) {
		if( !m_sources.m_first_import || m_import.running( ) )
			return;

		if( !m_sources.m_config || m_imported_setting == invalid_setting )
			return;

		if( !imported( ) || import_begun( ) != 0 )
			start_import( );
	}

	std::int64_t Boards::import_begun( ) const {
		const Config* config = m_sources.m_config;
		if( !config || m_begun_setting == invalid_setting || !m_profile[ 0 ] )
			return 0;

		// "76561198000000042 1798719258"; another player's isn't ours to go on with.
		const std::string text   = config->text( m_begun_setting );
		const std::string player = std::string{ m_profile } + " ";
		if( !starts_with( text, player ) )
			return 0;

		return std::strtoll( text.c_str( ) + player.size( ), nullptr, 10 );
	}

	std::int64_t Boards::begin_import( ) {
		const std::int64_t begun = import_begun( );
		if( begun != 0 && now( ) - begun < import_goes_on_seconds )
			return begun;

		const std::int64_t today = now( );
		const std::string  text  = std::string{ m_profile } + " " + std::to_string( today );
		if( m_sources.m_config && m_begun_setting != invalid_setting )
			m_sources.m_config->set_text( m_begun_setting, text.c_str( ) );

		return today;
	}

	bool Boards::imported( ) const noexcept {
		const Config* config = m_sources.m_config;
		if( !config || m_imported_setting == invalid_setting || !m_profile[ 0 ] )
			return false;

		return std::strcmp( config->text( m_imported_setting ), m_profile ) == 0;
	}

	bool Boards::import_again( ) {
		// one runs already, and shows how far it is.
		if( m_import.running( ) )
			return true;

		forget_tries( );

		if( start_import( ) )
			return true;

		// say why it can't start.
		if( !on( ) || !m_installed || !m_sources.m_leaderboard )
			toast( "Switch the leaderboards on to import your times", toast_t::warning );
		else if( !m_profile[ 0 ] )
			toast( "Your times can be imported once the game knows your Steam ID", toast_t::warning );
		else
			toast( "Your times can't be imported: the run history isn't available", toast_t::warning );

		return false;
	}

	bool Boards::start_import( ) {
		Store*     store      = m_sources.m_store;
		const bool boards_on  = m_installed && on( ) && m_sources.m_leaderboard;
		const bool store_open = store && store->opened( );
		if( !boards_on || !store_open || !m_profile[ 0 ] )
			return false;

		const std::int64_t interval_ms = m_sources.m_import_interval_ms > 0 ? m_sources.m_import_interval_ms
		                                                                    : BoardImport::request_interval_ms;
		cancel_import( );
		m_import.start( m_profile, m_sources.m_user_data, interval_ms, begin_import( ) );
		tell_import( );
		++m_revision;

		return true;
	}

	void Boards::cancel_import( ) {
		if( m_import.running( ) )
			++m_revision;

		m_import.cancel( m_sources.m_leaderboard );
		tell_import( );
	}

	void Boards::tell_import( ) {
		const float share = m_import.running( ) ? m_import.share( ) : import_over;
		if( share == m_import_share )
			return;

		m_import_share = share;
		if( !m_sources.m_progress )
			return;

		const bool        over = share == import_over;
		const std::string text = over ? "" : m_import.progress_text( "Importing your times" );
		m_sources.m_progress( m_sources.m_toast_context, text.c_str( ), over ? 0.0f : share );
	}

	// the import's next request, once its interval passed; its end.
	void Boards::step_import( Leaderboard& source ) {
		if( !m_import.running( ) || !m_sources.m_store )
			return;

		const std::int64_t now_ms = std::chrono::duration_cast< std::chrono::milliseconds >(
		                                std::chrono::steady_clock::now( ).time_since_epoch( ) )
		                                .count( );

		const import_state_t state = m_import.step( source, *m_sources.m_store, now_ms );
		if( state == import_state_t::running )
			tell_import( );
		else
			finish_import( state );
	}

	// done: remembered for this Steam ID, so the next start doesn't import
	// again. failed: nothing was written, and the next start tries again.
	void Boards::finish_import( import_state_t state ) {
		++m_revision;
		tell_import( );

		if( state == import_state_t::failed ) {
			toast( "Your times couldn't be imported: the boards can't be reached. The next start tries again",
			       toast_t::warning );

			return;
		}

		Config* config = m_sources.m_config;
		if( config && m_imported_setting != invalid_setting )
			config->set_text( m_imported_setting, m_import.profile( ) );

		if( config && m_begun_setting != invalid_setting )
			config->set_text( m_begun_setting, "" );

		// say what came in.
		char text[ 128 ];
		format_import_summary( m_import.pb_count( ), m_import.gold_count( ), m_import.history_count( ), text,
		                       sizeof( text ) );
		toast( text, toast_t::success );
	}
}