#include "boards.h"

#include "board_runs.h"
#include "board_maps.h"
#include "checkpoints.h"
#include "cm_maps.h"
#include "demo_files/demo_runner.h"
#include "display_format.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

// the board run the timer or the panel compares against: which one it is, its
// segments or demo fetched, and its splits and robots read by RunReader.
namespace p2sr::boards {
	namespace {
		// a board entry's run: the demo Watch would play of it, or none, and
		// that runner's changelog id.
		run_key_t entry_key( std::size_t index, const leaderboard::board_entry_t& entry,
		                     leaderboard::source_t source ) noexcept {
			const leaderboard::runner_t* runner = demo_runner( entry );
			return { static_cast< std::int32_t >( index ), runner ? runner->m_demo_id : 0, source,
			         runner ? runner->m_changelog_id : 0 };
		}

		bool holds_demo( const leaderboard::board_entry_t& entry, std::int64_t demo ) noexcept {
			return demo > 0 && ( entry.m_runners[ 0 ].m_demo_id == demo || entry.m_runners[ 1 ].m_demo_id == demo );
		}

		bool holds_changelog( const leaderboard::board_entry_t& entry, std::int64_t changelog ) noexcept {
			return changelog > 0 &&
			       ( entry.m_runners[ 0 ].m_changelog_id == changelog || entry.m_runners[ 1 ].m_changelog_id == changelog );
		}

		// a run's ids as the config keeps them: "new 502 7002" for demo 502 and changelog 7002 of the new boards.
		std::string ids_text( const run_key_t& key ) {
			const char* board = key.m_source == leaderboard::source_t::old_boards ? "old " : "new ";
			return board + std::to_string( key.m_demo ) + " " + std::to_string( key.m_changelog );
		}

		// the ids such a text names; none for any other text, which a damaged file may hold.
		run_key_t read_ids( const std::string& text ) {
			constexpr std::size_t prefix{ 4 };  // "new " or "old "
			run_key_t             key{ };
			if( text.size( ) < prefix )
				return key;

			char* rest{ };
			key.m_source    = starts_with( text, "old " ) ? leaderboard::source_t::old_boards
			                                              : leaderboard::source_t::new_boards;
			key.m_demo      = std::strtoll( text.c_str( ) + prefix, &rest, 10 );
			key.m_changelog = std::strtoll( rest, nullptr, 10 );

			// written again, it has to be the same text.
			return ids_text( key ) == text ? key : run_key_t{ };
		}

		// runs without a demo share their key, so their row tells them apart.
		bool same_row( const run_key_t& key, const board_row_t& row, const run_key_t& other,
		               const board_row_t& other_row ) noexcept {
			if( !same_run( key, other ) )
				return false;

			return key.m_demo != 0 || ( std::strcmp( row.m_name, other_row.m_name ) == 0 &&
			                            std::strcmp( row.m_time, other_row.m_time ) == 0 );
		}

		// how far a run's splits got, in words; run is null before it was asked for.
		void run_note( const cached_run_t* run, char* buffer, std::size_t size ) noexcept {
			if( run )
				format_run_status( run->m_status, run->m_splits.size( ), run->m_from_board, buffer, size );
			else
				format_run_status( run_status_t::unknown, 0, false, buffer, size );
		}
	}

	bool Boards::compared_run( std::size_t index, timer::comparison_t comparison, picked_run_t& run ) const {
		if( comparison == timer::comparison_t::board_run && chosen_run( index, run ) )
			return true;

		// "Board run" with no run picked on this chamber, or one its board
		// doesn't have now, measures against the WR, and says so.
		if( comparison != timer::comparison_t::world_record && comparison != timer::comparison_t::board_run )
			return false;

		const map_board_t& board = m_boards[ index ];
		if( !board.m_known || board.m_entries.empty( ) )
			return false;

		run                = run_at( index, 0 );
		run.m_world_record = true;

		return true;
	}

	// the run picked on the chamber, as its board has it now.
	bool Boards::chosen_run( std::size_t index, picked_run_t& run ) const {
		const picked_run_t& chosen = m_chosen[ index ];
		if( chosen.m_session_only ) {
			run = chosen;
			return true;
		}

		const std::int32_t place = find_place( index, chosen.m_key );
		if( place < 0 )
			return false;

		run = run_at( index, place );
		return true;
	}

	Boards::picked_run_t Boards::run_at( std::size_t index, std::int32_t place ) const {
		const map_board_t&                board = m_boards[ index ];
		const leaderboard::board_entry_t& entry = board.m_entries[ static_cast< std::size_t >( place ) ];

		picked_run_t run{ };
		run.m_key   = entry_key( index, entry, board.m_source );
		run.m_row   = entry_row( entry, place );
		run.m_ticks = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );

		return run;
	}

	// a demo's id counts on the board it came from, a run's changelog id on both. a coop board gives one changelog id
	// to every partner who sent nothing in, so one that several runs hold finds none of them.
	std::int32_t Boards::find_place( std::size_t index, const run_key_t& key ) const {
		const map_board_t& board = m_boards[ index ];
		std::int32_t       found{ -1 };
		bool               several{ };

		for( std::size_t at = 0; at < board.m_entries.size( ); ++at ) {
			const leaderboard::board_entry_t& entry = board.m_entries[ at ];
			const std::int32_t                place = static_cast< std::int32_t >( at );

			// either player's demo is the run's own.
			if( key.m_source == board.m_source && holds_demo( entry, key.m_demo ) )
				return place;

			if( !holds_changelog( entry, key.m_changelog ) )
				continue;

			several = found >= 0;
			found   = place;
		}

		return several ? -1 : found;
	}

	// the player's own entry on a known board: found by their Steam ID.
	bool Boards::own_run( std::size_t index, picked_run_t& run ) const {
		const map_board_t& board = m_boards[ index ];

		const std::int32_t you =
		    board.m_known ? find_entry( board.m_entries.data( ), board.m_entries.size( ), m_profile ) : -1;
		if( you < 0 )
			return false;

		run                = run_at( index, you );
		run.m_world_record = you == 0;

		return true;
	}

	// a run's splits as far as they got; the first ask starts on them.
	const cached_run_t* Boards::known_run( const run_key_t& key, run_fetch_t& fetch ) {
		// another run is shown from now on.
		if( !same_run( fetch.m_key, key ) ) {
			release_run( fetch );
			fetch.m_key = key;
			m_runs.use( key );
		}

		if( !m_runs.find( key ) )
			fetch_run( fetch );

		return m_runs.find( key );
	}

	// this part doesn't show its run any more: the request out for it goes to another part that shows the run, or ends.
	void Boards::release_run( run_fetch_t& fetch ) {
		const board_request_id_t request = std::exchange( fetch.m_request, invalid_board_request );
		if( request == invalid_board_request )
			return;

		for( run_fetch_t* other : run_fetches( ) ) {
			if( other != &fetch && same_run( other->m_key, fetch.m_key ) ) {
				other->m_request = request;
				return;
			}
		}

		// asked for again when it is shown again.
		if( m_sources.m_leaderboard )
			m_sources.m_leaderboard->cancel( request );

		m_runs.forget( fetch.m_key );
	}

	// the boards' segments first (new boards only), then the demo.
	void Boards::fetch_run( run_fetch_t& fetch ) {
		// the runs on show count as used, so one that nobody shows makes room.
		for( const run_fetch_t* shown : run_fetches( ) )
			m_runs.use( shown->m_key );

		++m_revision;
		++m_runs_revision;

		const bool has_segments = fetch.m_key.m_changelog > 0 &&
		                          fetch.m_key.m_source == leaderboard::source_t::new_boards;
		const bool can_match = m_sources.m_leaderboard && m_sources.m_user_data;
		request_run( fetch, has_segments && can_match );
	}

	void Boards::request_run( run_fetch_t& fetch, bool segments ) {
		const run_key_t& key    = fetch.m_key;
		run_status_t&    status = m_runs.take( key ).m_status;
		Leaderboard*     source = m_sources.m_leaderboard;

		// a run the board has no demo of.
		if( !segments && key.m_demo == 0 ) {
			status = run_status_t::no_demo;
			return;
		}

		if( !source || !m_sources.m_user_data ) {
			status = run_status_t::download_failed;
			return;
		}

		fetch.m_request = segments ? source->request_segments( key.m_changelog )
		                           : source->request_demo( key.m_demo, key.m_source );

		// no segments to be had: the demo is next.
		if( fetch.m_request != invalid_board_request )
			status = segments ? run_status_t::fetching : run_status_t::downloading;
		else if( segments )
			request_run( fetch, false );
		else
			status = run_status_t::download_failed;
	}

	void Boards::finish_run_segments( board_result_t& result, run_fetch_t& fetch ) {
		fetch.m_request = invalid_board_request;

		if( result.m_status == board_status_t::cancelled )
			return;

		++m_revision;
		++m_runs_revision;

		// the boards' segments go to the worker; without any (or offline), the demo.
		cached_run_t& run = m_runs.take( fetch.m_key );

		if( holds_data( result.m_status ) && m_reader.match( fetch.m_key, result.m_segments ) )
			run.m_status = run_status_t::matching;
		else
			request_run( fetch, false );
	}

	void Boards::finish_run_download( board_result_t& result, run_fetch_t& fetch ) {
		fetch.m_request = invalid_board_request;

		if( result.m_status == board_status_t::cancelled )
			return;

		++m_revision;
		++m_runs_revision;

		// the demo goes to the worker, which replays it.
		cached_run_t& run = m_runs.take( fetch.m_key );

		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) )
			run.m_status = result.m_status == board_status_t::offline ? run_status_t::offline
			                                                          : run_status_t::download_failed;
		else
			run.m_status = m_reader.read( fetch.m_key, result.m_demo_path, run_ticks( fetch.m_key ) )
			                   ? run_status_t::reading
			                   : run_status_t::unreadable;
	}

	// a job the worker finished: segments that named none of the split
	// rules send the run on to its demo.
	void Boards::finish_run_job( const run_key_t& key ) {
		++m_revision;
		++m_runs_revision;

		const cached_run_t* run = m_runs.find( key );
		if( !run || run->m_status != run_status_t::unmatched )
			return;

		for( run_fetch_t* fetch : run_fetches( ) ) {
			if( !same_run( fetch->m_key, key ) )
				continue;

			// one that was asked for again meanwhile goes on with that request.
			if( fetch->m_request == invalid_board_request )
				request_run( *fetch, false );

			return;
		}

		// nobody shows it any more: it starts over when someone does.
		m_runs.forget( key );
	}

	// every run fetch and the own run's demo stop; a run still out is
	// asked for again when wanted.
	void Boards::cancel_runs( ) {
		for( run_fetch_t* fetch : run_fetches( ) ) {
			release_run( *fetch );
			*fetch = { };
		}

		cancel_slot( m_ghost_demo );

		for( demo_slot_t& slot : m_partner_demo )
			cancel_slot( slot );
	}

	void Boards::cancel_slot( demo_slot_t& slot ) {
		if( slot.m_request != invalid_board_request && m_sources.m_leaderboard )
			m_sources.m_leaderboard->cancel( slot.m_request );

		slot.m_request = invalid_board_request;
	}

	leaderboard::board_entry_t* Boards::demo_entry( std::size_t index, std::int64_t demo ) {
		for( leaderboard::board_entry_t& entry : m_boards[ index ].m_entries ) {
			if( holds_demo( entry, demo ) )
				return &entry;
		}

		return nullptr;
	}

	std::int32_t Boards::run_ticks( const run_key_t& key ) {
		const leaderboard::board_entry_t* entry =
		    key.m_map >= 0 ? demo_entry( static_cast< std::size_t >( key.m_map ), key.m_demo ) : nullptr;

		return entry ? ticks_from_centiseconds( entry->m_score, default_interval_per_tick ) : no_time;
	}

	void Boards::learn_robots( std::int32_t map, std::int64_t demo, const std::string& path ) {
		leaderboard::board_entry_t* entry = map >= 0 ? demo_entry( static_cast< std::size_t >( map ), demo ) : nullptr;
		if( !entry || entry->m_runner_count < 2 || entry->m_roles )
			return;

		const robot_t robot = demos::recorded_robot_file( path );
		if( robot == robot_t::none )
			return;

		// blue comes first on the board.
		if( ( robot == robot_t::blue ) != ( entry->m_runners[ 0 ].m_demo_id == demo ) )
			std::swap( entry->m_runners[ 0 ], entry->m_runners[ 1 ] );

		entry->m_roles = true;
		++m_revision;
	}

	run_status_t Boards::run_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
	                               std::size_t size ) {
		return slot_demo( m_ghost_demo, { map, comparison, robot, path, size, nullptr } );
	}

	run_status_t Boards::partner_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
	                                   std::size_t size, std::int32_t* ticks ) {
		// with the boards off no demo ever comes, and a map without a board has none.
		if( !m_enabled )
			return run_status_t::offline;

		map_board_t* board = find_board( map );
		if( !board )
			return run_status_t::no_demo;

		// nothing else may have asked for this map's board yet (the
		// Practice screen doesn't); asking again within its age is free.
		ask( board_index( *board ), false );

		// the answer is in: is there a run to play?
		if( board->unreachable( ) )
			return run_status_t::offline;

		if( board->m_known && board->m_entries.empty( ) )
			return run_status_t::no_demo;

		demo_slot_t& slot = m_partner_demo[ robot == robot_t::blue ? 0 : 1 ];
		return slot_demo( slot, { map, comparison, robot, path, size, ticks } );
	}

	void Boards::retry_partner_demo( ) {
		bool failed{ };

		for( demo_slot_t& slot : m_partner_demo ) {
			failed         = failed || slot.m_failure != run_status_t::ready;
			slot.m_failure = run_status_t::ready;
		}

		// a board that couldn't be reached is asked for anew.
		for( map_board_t& board : m_boards ) {
			if( !board.unreachable( ) )
				continue;

			board.m_known    = false;
			board.m_asked_at = 0;
			failed           = true;
		}

		// the next frame asks for them again.
		if( failed ) {
			forget_tries( );
			++m_runs_revision;
		}
	}

	run_status_t Boards::slot_demo( demo_slot_t& slot, const wanted_demo_t& wanted ) {
		map_board_t* board = enabled_board( wanted.m_map );
		if( !board || !wanted.m_path || wanted.m_size == 0 )
			return run_status_t::unknown;

		// which run is compared against?
		const std::size_t index = board_index( *board );
		picked_run_t      run{ };
		const bool        own   = wanted.m_comparison == timer::comparison_t::personal_best;
		const bool        found = own ? own_run( index, run ) : compared_run( index, wanted.m_comparison, run );
		if( !found )
			return run_status_t::unknown;

		run_key_t& key = run.m_key;

		// the demo of the player who was the same robot. until a demo of the
		// run says who was which, either may be the one.
		const leaderboard::board_entry_t* coop = wanted.m_robot != robot_t::none ? demo_entry( index, key.m_demo ) : nullptr;
		if( coop && coop->m_runner_count < 2 )
			coop = nullptr;

		if( coop && coop->m_roles )
			key.m_demo = coop->m_runners[ wanted.m_robot == robot_t::blue ? 0 : 1 ].m_demo_id;

		if( key.m_demo == 0 )
			return run_status_t::no_demo;

		// another run (a new PB, another comparison or player): its demo is
		// asked for anew. a download the cache holds ends at once.
		if( !same_run( key, slot.m_key ) ) {
			cancel_slot( slot );
			slot       = { };
			slot.m_key = key;
		}

		// it is here.
		if( !slot.m_path.empty( ) ) {
			if( coop && !coop->m_roles )
				return run_status_t::no_demo;

			copy_text( wanted.m_path, wanted.m_size, slot.m_path.c_str( ) );

			if( wanted.m_ticks )
				*wanted.m_ticks = run.m_ticks;

			return run_status_t::ready;
		}

		// it failed, and isn't tried again by itself.
		if( slot.m_failure != run_status_t::ready )
			return slot.m_failure;

		// start the download, once.
		if( slot.m_request == invalid_board_request ) {
			slot.m_request = m_sources.m_leaderboard ? m_sources.m_leaderboard->request_demo( key.m_demo, key.m_source )
			                                         : invalid_board_request;
			if( slot.m_request == invalid_board_request ) {
				slot.m_failure = run_status_t::download_failed;
				return slot.m_failure;
			}
		}

		return run_status_t::downloading;
	}

	void Boards::finish_slot_demo( demo_slot_t& slot, const board_result_t& result ) {
		slot.m_request = invalid_board_request;

		if( result.m_status == board_status_t::cancelled )
			return;

		++m_runs_revision;

		// the demo also says who was which robot.
		if( result.m_status == board_status_t::ok && !result.m_demo_path.empty( ) )
			slot.m_path = result.m_demo_path;

		if( !slot.m_path.empty( ) )
			learn_robots( slot.m_key.m_map, slot.m_key.m_demo, slot.m_path );
		else
			slot.m_failure = result.m_status == board_status_t::offline ? run_status_t::offline
			                                                            : run_status_t::download_failed;
	}

	bool Boards::be_row( const char* map, std::int32_t row ) {
		map_board_t* board = enabled_board( map );
		if( !board || !board->m_known || row < 0 )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		const leaderboard::board_entry_t& entry = board->m_entries[ static_cast< std::size_t >( row ) ];
		copy_text( m_profile, entry.m_runners[ 0 ].m_profile );
		forget_player( );
		ask_scores( );
		++m_revision;
		++m_runs_revision;

		return true;
	}

	bool Boards::compare( const char* map, std::int32_t row ) {
		map_board_t* board = enabled_board( map );
		if( board && !board->m_known )
			ask( board_index( *board ), false );

		if( !board || !board->m_known || row < 0 )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		// this run is the chamber's pick from now on, for this session only when its ids don't lead back to it.
		const std::size_t index  = board_index( *board );
		picked_run_t&     chosen = m_chosen[ index ];

		chosen                = run_at( index, row );
		chosen.m_session_only = find_place( index, chosen.m_key ) != row;
		keep_chosen( index );

		// a download that failed is tried again when the run is picked again.
		const cached_run_t* known = m_runs.find( chosen.m_key );
		if( known && ( known->m_status == run_status_t::offline || known->m_status == run_status_t::download_failed ) )
			m_runs.forget( chosen.m_key );

		forget_tries( );
		known_run( chosen.m_key, m_panel_fetch );
		++m_revision;
		++m_runs_revision;

		return true;
	}

	// the chamber's pick for the next start replaces the one before; one for this session only leaves none.
	void Boards::keep_chosen( std::size_t index ) {
		Config* config = m_sources.m_config;
		if( !config || m_compared_setting == invalid_setting )
			return;

		const picked_run_t& chosen = m_chosen[ index ];
		const std::string   ids    = chosen.m_session_only ? std::string{ } : ids_text( chosen.m_key );
		const std::string   picks  = picks_set( config->text( m_compared_setting ), cm_maps[ index ].m_file, ids );
		config->set_text( m_compared_setting, picks.c_str( ) );
	}

	void Boards::load_chosen( ) {
		const Config* config = m_sources.m_config;
		if( !config || m_compared_setting == invalid_setting )
			return;

		const std::string picks = config->text( m_compared_setting );

		for( std::size_t index = 0; index < cm_map_count; ++index ) {
			run_key_t& key = m_chosen[ index ].m_key;
			key            = read_ids( picks_get( picks, cm_maps[ index ].m_file ) );
			key.m_map      = static_cast< std::int32_t >( index );
		}
	}

	bool Boards::board_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run ) {
		return find_run( map, comparison, run, m_own_fetch, m_compare_fetch );
	}

	bool Boards::record_stands_in( const char* map ) {
		const map_board_t* board = enabled_board( map );
		picked_run_t       run{ };

		return board && compared_run( board_index( *board ), timer::comparison_t::board_run, run ) && run.m_world_record;
	}

	std::int32_t Boards::compared_place( const char* map, timer::comparison_t comparison ) {
		const map_board_t* board = enabled_board( map );
		picked_run_t       run{ };

		if( !board || !compared_run( board_index( *board ), comparison, run ) )
			return -1;

		return stands_at( *board, run, run.m_row.m_entry ) ? run.m_row.m_entry : -1;
	}

	bool Boards::view_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run ) {
		return find_run( map, comparison, run, m_view_fetch, m_view_fetch );
	}

	std::array< Boards::run_fetch_t*, 4 > Boards::run_fetches( ) noexcept {
		return { &m_compare_fetch, &m_own_fetch, &m_view_fetch, &m_panel_fetch };
	}

	Boards::run_fetch_t* Boards::run_fetch( board_request_id_t request ) noexcept {
		if( request == invalid_board_request )
			return nullptr;

		for( run_fetch_t* fetch : run_fetches( ) ) {
			if( fetch->m_request == request )
				return fetch;
		}

		return nullptr;
	}

	bool Boards::find_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run, run_fetch_t& own,
	                       run_fetch_t& compared ) {
		run.m_ticks       = no_time;
		run.m_label[ 0 ]  = '\0';
		run.m_split_count = 0;
		run.m_path_count  = 0;

		map_board_t* board = enabled_board( map );
		if( !board )
			return false;

		const std::size_t index = board_index( *board );
		const bool        mine  = comparison == timer::comparison_t::personal_best;
		picked_run_t      picked{ };
		const bool        found = mine ? own_run( index, picked ) : compared_run( index, comparison, picked );

		// the board isn't known yet, or has no such run (the WR stands in for a chosen one): ask, so the next attempt
		// has it.
		const bool missing = !found || ( comparison == timer::comparison_t::board_run && picked.m_world_record );
		if( missing && comparison != timer::comparison_t::best_segments )
			ask( index, false );

		if( !found )
			return false;

		fill_run( picked, run, mine ? own : compared );
		return true;
	}

	// what the timer measures against for one run: its time and label, and its
	// splits or path once known.
	void Boards::fill_run( const picked_run_t& picked, timer::board_run_t& run, run_fetch_t& fetch ) {
		run.m_ticks = picked.m_ticks;
		std::snprintf( run.m_label, sizeof( run.m_label ), "%s (%s)", picked.m_row.m_name,
		               picked.m_world_record ? "WR" : picked.m_row.m_rank );

		// only the time is wanted: nothing is fetched for that.
		if( !run.m_splits && !run.m_path )
			return;

		const cached_run_t* cached = known_run( picked.m_key, fetch );
		if( !cached )
			return;

		if( cached->m_status == run_status_t::ready && run.m_splits ) {
			run.m_split_count = std::min( cached->m_splits.size( ), run.m_split_capacity );

			std::copy_n( cached->m_splits.begin( ), run.m_split_count, run.m_splits );
		}

		if( cached->m_status == run_status_t::path_only && run.m_path ) {
			run.m_path_count = cached->m_path.size( ) < run.m_path_capacity ? cached->m_path.size( )
			                                                                : run.m_path_capacity;
			if( run.m_path_count > 0 )
				std::memcpy( run.m_path, cached->m_path.data( ), run.m_path_count * sizeof( timer::path_point_t ) );
		}
	}

	bool Boards::board_run_status( const char* map, timer::comparison_t comparison, char* line, std::size_t size ) {
		map_board_t* board = enabled_board( map );
		if( !board || !line || size == 0 )
			return false;

		picked_run_t picked{ };
		if( !compared_run( board_index( *board ), comparison, picked ) )
			return false;

		// who it is, and how far the splits got.
		const cached_run_t* run = known_run( picked.m_key, m_compare_fetch );
		char                note[ 96 ];
		run_note( run, note, sizeof( note ) );
		std::snprintf( line, size, "%s %s (%s): %s", picked.m_row.m_name, picked.m_row.m_time, picked.m_row.m_rank,
		               note );

		// each split's time.
		for( std::size_t split = 0; run && run->m_status == run_status_t::ready && split < run->m_splits.size( ); ++split ) {
			char       time[ 16 ];
			const auto used = std::strlen( line );
			display::format_time( run->m_splits[ split ].m_ticks, time, sizeof( time ) );
			std::snprintf( line + used, size - used, "%s%s %s", split == 0 ? "; " : ", ", run->m_splits[ split ].m_name,
			               time );
		}

		// or how long the path is.
		if( run && run->m_status == run_status_t::path_only ) {
			const auto used = std::strlen( line );
			std::snprintf( line + used, size - used, "; path %u points",
			               static_cast< unsigned >( run->m_path.size( ) ) );
		}

		return true;
	}

	// the panel's compare line, and the compared row.
	void Boards::compare_panel( std::size_t index, timer::comparison_t comparison, board_panel_t& panel ) {
		picked_run_t picked{ };
		if( !compared_run( index, comparison, picked ) ) {
			copy_text( panel.m_compare, "Pick a run to race its splits." );
			return;
		}

		// who it is, and how far the splits got.
		panel.m_comparing = true;
		std::snprintf( panel.m_compare, sizeof( panel.m_compare ), "Your splits compare against %s \xC2\xB7 %s (%s)",
		               picked.m_row.m_name, picked.m_row.m_time, picked.m_row.m_rank );
		run_note( known_run( picked.m_key, m_panel_fetch ), panel.m_compare_note, sizeof( panel.m_compare_note ) );

		// mark its row.
		for( std::size_t shown = 0; shown < panel.m_count; ++shown ) {
			board_row_t& candidate = panel.m_rows[ shown ];
			candidate.m_compared   = stands_at( m_boards[ index ], picked, candidate.m_entry );
		}
	}

	bool Boards::stands_at( const map_board_t& board, const picked_run_t& run, std::int32_t place ) const {
		if( place < 0 || static_cast< std::size_t >( place ) >= board.m_entries.size( ) )
			return false;

		const picked_run_t held = run_at( board_index( board ), place );
		return same_row( run.m_key, run.m_row, held.m_key, held.m_row );
	}
}
