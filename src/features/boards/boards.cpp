#include "boards.h"

#include "board_maps.h"
#include "callback.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "clock.h"
#include "display_format.h"
#include "find_or_add.h"
#include "leaderboard.h"
#include "settings/button_row.h"
#include "settings/open_settings.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::boards {
	namespace {
		constexpr const char* import_row{ "tool_board_import" };

		std::size_t map_slot( const char* map ) noexcept {
			const std::int32_t index = cm::map_index( map );
			return index < 0 ? cm_map_count : static_cast< std::size_t >( index );
		}

		bool coop_map( std::size_t index ) noexcept {
			return cm_maps[ index ].m_mode == cm_mode_t::coop;
		}

		// a Steam ID as the boards write it: digits only.
		bool profile_text( const char* text ) noexcept {
			return text && std::strlen( text ) < leaderboard::max_profile && all_digits( text );
		}
	}

	// -- installing it --

	Boards::Boards( )
	    : Feature{ "leaderboards", "show the challenge mode boards and download runs to watch" } {
		goes_in( stage_t::menus );
		needs< Leaderboard >( );
		row( "Leaderboards", "Leaderboards", "Shows the challenge mode boards, and downloads runs to watch." );
	}

	// they ask nothing until a screen wants a board.
	void Boards::install( ) {
		add_settings( );
		load_chosen( );

		// board runs' demos are read on a worker that starts with the first.
		m_reads_runs = m_reader.start( client( ).user_data( ).c_str( ) );

		// answers are picked up once per frame, and only while some are out. what comes in late is dropped there, so it
		// runs while the boards are off too.
		if( !events( ).add_listener< frame_event_t >( member_callback< &Boards::on_frame >, this ) ) {
			fail( "no room for their frame listener" );
			return;
		}

		// the player may be known already: ask for their times.
		m_installed = true;
		ask_scores( );

		// find out who "you" are, at the main menu or at the first level start; also while the boards are off.
		const bool asks_steam =
		    events( ).add_listener< frame_event_t >( member_callback< &Boards::ask_steam_id >, this );

		client( ).require( asks_steam,
		                   "the boards learn your Steam ID only once a map loads: no room for their frame listener" );

		const bool hears_levels =
		    events( ).add_listener< level_start_event_t >( member_callback< &Boards::take_level_steam_id >, this );

		client( ).require( hears_levels, "level starts go unheard: the boards don't know your Steam ID" );
		client( ).require( add_import_row( ), "the leaderboards' import row couldn't be added" );
	}

	void Boards::add_settings( ) {
		m_steam_id_setting =
		    find_or_add( config( ), { steam_id_setting, "client", "Leaderboards", "Your Steam ID",
		                              "The account whose rank and place the boards show; filled in when a map loads.",
		                              setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		// know the player from the last start, before any map loaded.
		if( m_steam_id_setting != invalid_setting && profile_text( config( ).text( m_steam_id_setting ) ) )
			copy_text( m_profile, config( ).text( m_steam_id_setting ) );

		m_imported_setting =
		    find_or_add( config( ), { imported_setting, "client", "Leaderboards", "Imported Steam ID",
		                              "The account whose times, golds and PB history were imported from the boards.",
		                              setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		m_begun_setting =
		    find_or_add( config( ), { begun_setting, "client", "Leaderboards", "Unfinished import",
		                              "The account whose import from the boards isn't finished, and when it began.",
		                              setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		m_compared_setting =
		    find_or_add( config( ), { compared_setting, "client", "Leaderboards", "Compared runs",
		                              "The run picked with Compare on each chamber's board.", setting_type_t::text, 0.0,
		                              0.0, 0.0, "", nullptr, 0, setting_store_t::state } );
	}

	// Import has a row that brings the player's own data over from the boards again.
	bool Boards::add_import_row( ) {
		const setting_info_t row =
		    settings::button_row( import_row, "Import times", "Leaderboards", "Your PBs, their history and golds." );

		settings::row_tool_t tool{ };
		tool.m_setting     = import_row;
		tool.m_labels[ 0 ] = "Import…";
		tool.m_act         = member_callback< &Boards::press_import >;
		tool.m_context     = this;

		return find_or_add( config( ), row ) != invalid_setting &&
		       get< settings::OpenSettings >( ).screen( ).set_row_tool( tool );
	}

	void Boards::press_import( std::int32_t ) {
		import_again( );
	}

	void Boards::remove( ) {
		events( ).remove_listeners( this );

		// nothing may answer into this object any more.
		cancel_import( );
		cancel_download( );

		Leaderboard& leaderboard = get< Leaderboard >( );
		leaderboard.cancel( m_partner_download );
		leaderboard.cancel( m_watched_fetch );
		m_watched_fetch = invalid_board_request;

		for( const map_board_t& board : m_boards ) {
			leaderboard.cancel( board.m_request );
			leaderboard.cancel( board.m_changes_request );
		}

		leaderboard.cancel( m_scores_request );
		leaderboard.cancel( m_standing_request );
		leaderboard.cancel( m_peak_request );

		cancel_runs( );
		m_reader.stop( );
		m_runs.clear( );

		// back to how it started.
		m_chosen     = { };
		m_ghost_demo = { };

		for( demo_slot_t& slot : m_partner_demo )
			slot = { };

		for( map_board_t& board : m_boards )
			board = { };

		m_partner_download = invalid_board_request;
		m_scores_request   = invalid_board_request;
		m_standing_request = invalid_board_request;
		m_peak_request     = invalid_board_request;
		m_hold             = false;
		m_held.clear( );
		forget_player( );
		m_pending          = 0;
		m_installed        = false;
		m_steam_id_setting = invalid_setting;
		m_imported_setting = invalid_setting;
		m_begun_setting    = invalid_setting;
		m_compared_setting = invalid_setting;
		m_profile[ 0 ]     = '\0';
	}

	void Boards::set_enabled( bool enabled ) {
		if( !enabled ) {
			cancel_import( );
			cancel_download( );

			// board runs' splits and demos too; they are asked for again when wanted.
			cancel_runs( );
		}
		else
			forget_tries( );

		// the store's board PBs come and go with the boards.
		push_pbs( );
		ask_scores( );
		++m_revision;
	}

	void Boards::set_steam_id( std::uint64_t steam_id ) {
		if( steam_id == 0 )
			return;

		// the boards know players by their Steam ID as text.
		char text[ leaderboard::max_profile ];
		std::snprintf( text, sizeof( text ), "%" PRIu64, steam_id );

		// another player's import stops; theirs starts below.
		if( std::strcmp( text, m_profile ) != 0 ) {
			cancel_import( );
			copy_text( m_profile, text );
			forget_player( );
			ask_scores( );
			++m_revision;

			// remember them for the next start.
			if( m_steam_id_setting != invalid_setting )
				config( ).set_text( m_steam_id_setting, text );
		}

		first_import( );
	}

	// "you" on the boards is the account the game runs as, which it knows in the main menu.
	void Boards::ask_steam_id( const frame_event_t& event ) {
		// does the game know its account yet?
		const std::uint64_t steam_id = game( ).steam_account_id( );

		if( steam_id )
			set_steam_id( steam_id );

		// stop asking once it answered, or a map loaded: the level start tells it then.
		const bool map_loaded = event.m_state->m_map[ 0 ] != '\0';

		if( steam_id || map_loaded )
			events( ).remove_listener< frame_event_t >( member_callback< &Boards::ask_steam_id >, this );
	}

	void Boards::take_level_steam_id( const level_start_event_t& ) {
		set_steam_id( game( ).local_steam_id( ) );
	}

	void Boards::forget_tries( ) const {
		get< Leaderboard >( ).forget_tries( );
	}

	bool Boards::can_ask( ) const {
		return m_installed && on( ) && get< Leaderboard >( ).installed( );
	}

	// -- the chambers' boards --

	Boards::map_board_t* Boards::find_board( const char* map ) noexcept {
		const std::size_t index = map_slot( map );
		return index < cm_map_count ? &m_boards[ index ] : nullptr;
	}

	Boards::map_board_t* Boards::enabled_board( const char* map ) noexcept {
		return on( ) ? find_board( map ) : nullptr;
	}

	std::size_t Boards::board_index( const map_board_t& board ) const noexcept {
		return static_cast< std::size_t >( &board - m_boards.data( ) );
	}

	std::int64_t Boards::now( ) const {
		return get< Leaderboard >( ).now( );
	}

	// -- asking the boards --

	// asks for a chamber's board, one request at a time and the network at most
	// once per board_ttl. the first time, the cache is read before the network,
	// whatever its age, so there is something to show while that is slow or away.
	void Boards::ask( std::size_t index, bool cache_only ) {
		map_board_t& board = m_boards[ index ];
		if( !can_ask( ) )
			return;

		// is what we have good enough?
		const bool cache_done = board.m_cache_read || board.m_known;
		const bool fresh      = board.m_asked_at != 0 && now( ) - board.m_asked_at < Leaderboard::board_ttl;
		if( cache_only ? cache_done : fresh )
			return;

		// screens wait a moment for the first answer.
		if( !board.m_known && board.m_first_ask == 0 )
			board.m_first_ask = m_last_first_ask = now( );

		board.m_wanted = board.m_wanted || !cache_only;

		// one is out already; its answer asks for what is still wanted.
		if( board.m_request != invalid_board_request )
			return;

		const char* id         = board_map_id( cm_maps[ index ].m_file );
		const bool  coop       = coop_map( index );
		const bool  read_cache = !cache_done;

		if( read_cache )
			board.m_request = get< Leaderboard >( ).request_cached_board( id, coop );
		else if( coop )
			board.m_request = get< Leaderboard >( ).request_coop_board( id );
		else
			board.m_request = get< Leaderboard >( ).request_sp_board( id );

		// the leaderboard took no request: nothing to wait for.
		if( board.m_request == invalid_board_request ) {
			board.m_wanted    = false;
			board.m_first_ask = 0;

			return;
		}

		++m_pending;

		if( read_cache )
			board.m_cache_read = true;
		else {
			board.m_asked_at = now( );
			board.m_wanted   = false;
		}
	}

	// whether a first answer may still come. the leaderboard answers one request
	// after another, so the wait counts from its last answer: a whole chapter may
	// take a while, but boards that can't be reached hold nothing up for long.
	bool Boards::waiting_since( std::int64_t first_ask ) const {
		if( first_ask == 0 )
			return false;

		const std::int64_t since = first_ask > m_last_answer ? first_ask : m_last_answer;
		return now( ) - since < first_answer_limit;
	}

	bool Boards::pending( const char* map, bool changes ) const {
		const std::size_t index = map_slot( map );
		if( !on( ) || index >= cm_map_count )
			return false;

		const map_board_t& board = m_boards[ index ];
		if( waiting_since( board.m_first_ask ) || waiting_since( m_scores_first_ask ) )
			return true;

		const bool changes_out = changes && board.m_changes_request != invalid_board_request;
		return changes_out && waiting_since( board.m_changes_asked_at );
	}

	void Boards::hold( bool hold ) {
		m_hold = hold;

		if( hold || m_held.empty( ) )
			return;

		// let in what came while the screen held still.
		std::vector< board_result_t > held;
		held.swap( m_held );

		for( board_result_t& result : held )
			answer( result );
	}

	// the player's times on every map: once per profile_ttl, answered from the
	// cache within it and when offline. every screen shows them (they are the
	// store's board PBs), so they are asked for as soon as the player is known.
	void Boards::ask_scores( ) {
		if( !can_ask( ) || !m_profile[ 0 ] || m_scores_request != invalid_board_request )
			return;

		// asked not long ago.
		if( m_scores_asked_at != 0 && now( ) - m_scores_asked_at < Leaderboard::profile_ttl )
			return;

		m_scores_request = get< Leaderboard >( ).request_scores( m_profile );
		if( m_scores_request == invalid_board_request )
			return;

		++m_pending;
		m_scores_asked_at = now( );

		if( !m_scores_known )
			m_scores_first_ask = m_last_first_ask = m_scores_asked_at;
	}

	// the player's changelog on one chamber, the same way.
	void Boards::ask_changes( std::size_t index ) {
		map_board_t& board = m_boards[ index ];
		if( !can_ask( ) )
			return;

		if( !m_profile[ 0 ] || board.m_changes_request != invalid_board_request )
			return;

		if( board.m_changes_asked_at != 0 && now( ) - board.m_changes_asked_at < Leaderboard::profile_ttl )
			return;

		board.m_changes_request = get< Leaderboard >( ).request_changelog( m_profile, board_map_id( cm_maps[ index ].m_file ) );
		if( board.m_changes_request == invalid_board_request )
			return;

		++m_pending;
		board.m_changes_asked_at = m_last_first_ask = now( );
	}

	// another player (or none): the last one's times and changelogs go, and
	// answers still out for them are dropped when they arrive.
	void Boards::forget_player( ) {
		m_scores_asked_at   = 0;
		m_scores_first_ask  = 0;
		m_scores_known      = false;
		m_standing_asked_at = 0;
		m_standing_known    = false;
		m_standing          = { };

		for( map_board_t& board : m_boards ) {
			board.m_changes.clear( );
			board.m_changes_asked_at = 0;
			board.m_pb_ticks         = no_time;
			board.m_pb_set_at        = 0;
		}

		push_pbs( );
	}

	// the player's board times are the store's board PBs, so the browser,
	// the menu and the timer use them too; none while the boards are off.
	void Boards::push_pbs( ) {
		// gather the times the boards gave.
		std::vector< board_pb_t > pbs;

		for( std::size_t index = 0; on( ) && index < cm_map_count; ++index ) {
			const map_board_t& board = m_boards[ index ];
			if( board.m_pb_ticks == no_time )
				continue;

			board_pb_t pb{ };
			copy_text( pb.m_map, cm_maps[ index ].m_file );
			pb.m_ticks  = board.m_pb_ticks;
			pb.m_set_at = board.m_pb_set_at;
			pbs.push_back( pb );
		}

		store( ).set_board_pbs( timer::cm_category, pbs.data( ), pbs.size( ) );
	}

	// -- what the screens read --

	bool Boards::fill_entry( const map_board_t& board, cm::board_entry_t& entry ) const {
		entry = { no_time, 0 };

		if( !board.m_known || board.m_entries.empty( ) )
			return false;

		// the best run leads the board; the player's rank is on their own entry.
		const std::int32_t you     = find_entry( board.m_entries.data( ), board.m_entries.size( ), m_profile );
		entry.m_world_record_ticks = ticks_from_centiseconds( board.m_entries.front( ).m_score,
		                                                      default_interval_per_tick );
		entry.m_rank               = you >= 0 ? board.m_entries[ static_cast< std::size_t >( you ) ].m_rank : 0;

		return true;
	}

	bool Boards::lookup( const char* map, cm::board_entry_t& entry ) {
		map_board_t* board = enabled_board( map );
		if( !board )
			return false;

		ask_scores( );
		ask( board_index( *board ), false );

		return fill_entry( *board, entry );
	}

	std::size_t Boards::history( const char* map, cm::pb_record_t* records, std::size_t capacity ) {
		map_board_t* board = enabled_board( map );
		if( !board || !records )
			return 0;

		ask_scores( );
		ask_changes( board_index( *board ) );

		// the changelog, then the current time in case the changelog isn't
		// in yet; the browser's merge keeps each time once.
		std::size_t count{ };

		for( const cm::pb_record_t& change : board->m_changes ) {
			if( count == capacity )
				break;

			records[ count++ ] = change;
		}

		if( board->m_pb_ticks != no_time && count < capacity )
			records[ count++ ] = { board->m_pb_ticks, board->m_pb_set_at, true, false };

		return count;
	}

	bool Boards::peek( const char* map, cm::board_entry_t& entry ) {
		map_board_t* board = enabled_board( map );
		if( !board )
			return false;

		ask( board_index( *board ), true );
		return fill_entry( *board, entry );
	}

	// the chapter can stop waiting before a chamber's first answer arrives. an
	// empty Board tab needs that answer now, even while the other rows stay put.
	void Boards::show_first_answer( const char* map ) {
		const char* id = board_map_id( map );
		if( !id )
			return;

		for( auto it = m_held.begin( ); it != m_held.end( ); ++it ) {
			if( it->m_request == board_request_t::scores || it->m_key != id )
				continue;

			answer( *it );
			m_held.erase( it );
			return;
		}
	}

	void Boards::panel( const char* map, board_panel_t& panel, timer::comparison_t comparison ) {
		// start empty, but keep where the panel is scrolled to.
		const std::int32_t first = panel.m_first;
		panel                    = { };
		panel.m_first            = first;
		panel.m_own              = -1;

		map_board_t* board = enabled_board( map );
		if( !board ) {
			copy_text( panel.m_note, on( ) ? "This chamber has no board"
			                               : "The boards are switched off (Settings > Demos & boards)" );

			return;
		}

		if( !board->m_known && !m_held.empty( ) )
			show_first_answer( map );

		const std::size_t index = board_index( *board );
		ask( index, false );

		// the download of a run of this chamber, or why the last one failed.
		if( m_download_map == static_cast< std::int32_t >( index ) ) {
			panel.m_downloading      = downloading( );
			panel.m_download_percent = m_download_percent;

			if( panel.m_downloading && m_download_percent > 0 ) {
				char share[ 8 ];
				display::format_share( static_cast< std::uint64_t >( m_download_percent ), 100, share, sizeof( share ) );
				std::snprintf( panel.m_download, sizeof( panel.m_download ), "Downloading the demo \xC2\xB7 %s", share );
			}
			else
				copy_text( panel.m_download, panel.m_downloading ? "Downloading the demo" : m_download_note );
		}

		// the first answer is still out.
		if( !board->m_known ) {
			panel.m_loading = true;
			copy_text( panel.m_note, "Loading the board\xE2\x80\xA6" );
			compare_panel( index, comparison, panel );

			return;
		}

		// the places in view, and the player's own.
		const leaderboard::board_entry_t* entries = board->m_entries.data( );
		const std::size_t                 count   = board->m_entries.size( );
		const std::int32_t                you     = find_entry( entries, count, m_profile );

		panel.m_count = build_window( entries, count, m_profile, panel.m_first, panel.m_rows.data( ),
		                              panel.m_rows.size( ) );
		panel.m_total = static_cast< std::int32_t >( count );
		panel.m_own   = you;

		// how fresh the board is.
		format_note( board->m_status, board->m_source, count > 0, now( ) - board->m_fetched_at, panel.m_note,
		             sizeof( panel.m_note ) );

		if( count == 0 && board->m_status == board_status_t::ok )
			copy_text( panel.m_note, "No runs on this board yet" );
		else if( !m_profile[ 0 ] && !panel.m_note[ 0 ] )
			copy_text( panel.m_note, "Load a map once to show your place" );

		compare_panel( index, comparison, panel );
	}

	const std::vector< leaderboard::board_entry_t >* Boards::entries( const char* map ) {
		const map_board_t* board = enabled_board( map );
		return board && board->m_known ? &board->m_entries : nullptr;
	}

	// -- the answers --

	// a board's answer arrived: the cache's is followed by the network's, and
	// while a screen holds the times it shows, it waits.
	void Boards::take( board_result_t& result ) {
		// whose is it?
		const auto asked = std::find_if( m_boards.begin( ), m_boards.end( ),
		                                 [ & ]( const map_board_t& known ) { return known.m_request == result.m_id; } );
		if( asked == m_boards.end( ) )
			return;

		map_board_t& board = *asked;

		board.m_request = invalid_board_request;

		if( m_pending > 0 )
			--m_pending;

		m_last_answer = now( );

		if( result.m_status == board_status_t::cancelled ) {
			board.m_wanted    = false;
			board.m_first_ask = 0;

			return;
		}

		const bool from_cache = board.m_asked_at == 0;
		const bool places     = holds_data( result.m_status );

		if( board.m_wanted ) {
			ask( board_index( board ), false );

			// the network follows, and says if it can't be reached.
			if( places && board.m_request != invalid_board_request )
				result.m_status = board_status_t::ok;
		}

		// the first answer is in: what waited for it hears it, held or not.
		if( board.m_first_ask != 0 && ( places || board.m_request == invalid_board_request ) ) {
			board.m_first_ask = 0;
			++m_revision;
		}

		// a cache that had nothing changes nothing.
		if( from_cache && !places )
			return;

		if( m_hold )
			m_held.push_back( std::move( result ) );
		else
			answer( result );
	}

	// an answer screens may see now: the player's times, or a chamber's board.
	void Boards::answer( board_result_t& result ) {
		if( result.m_request == board_request_t::scores ) {
			if( result.m_key == m_profile )
				set_scores( result.m_scores );

			return;
		}

		for( map_board_t& board : m_boards ) {
			const char* id = board_map_id( cm_maps[ board_index( board ) ].m_file );
			if( !id || result.m_key != id )
				continue;

			// a failure keeps an earlier answer's places and says so.
			const bool have_places = holds_data( result.m_status );
			if( !have_places && board.m_known ) {
				board.m_status = board.m_status == board_status_t::ok ? board_status_t::stale : board.m_status;
				++m_revision;

				return;
			}

			if( have_places ) {
				board.m_entries    = std::move( result.m_entries );
				board.m_source     = result.m_source;
				board.m_fetched_at = result.m_fetched_at;
			}

			board.m_status = result.m_status;
			board.m_known  = true;
			++m_revision;

			// a timer comparing against this board's WR or a run on it asks
			// again now that the board is known.
			++m_runs_revision;
			return;
		}
	}

	// the player's times, cached or fresh. a failure keeps what is known;
	// so does an answer for a player who is no longer "you".
	void Boards::take_scores( board_result_t& result ) {
		m_last_answer    = now( );
		m_scores_request = invalid_board_request;

		if( m_pending > 0 )
			--m_pending;

		m_scores_first_ask = 0;
		++m_revision;

		if( result.m_key != m_profile || !holds_data( result.m_status ) )
			return;

		if( m_hold )
			m_held.push_back( std::move( result ) );
		else
			set_scores( result.m_scores );
	}

	void Boards::take_changes( board_result_t& result ) {
		for( map_board_t& board : m_boards ) {
			if( board.m_changes_request != result.m_id )
				continue;

			board.m_changes_request = invalid_board_request;

			if( m_pending > 0 )
				--m_pending;

			// is it still about this player?
			const char*       map = cm_maps[ board_index( board ) ].m_file;
			const std::string key = std::string{ m_profile } + "/" + board_map_id( map );
			if( result.m_key == key && holds_data( result.m_status ) )
				set_changes( map, result.m_changes );
			else
				++m_revision;

			return;
		}
	}

	void Boards::poll( ) {
		// nothing is out: this is all a frame costs then.
		const bool downloads = downloading( ) || m_partner_download != invalid_board_request;
		const bool runs      = fetching_runs( ) || m_reader.pending( ) != 0;
		if( m_pending == 0 && !downloads && !runs && !m_import.running( ) )
			return;

		// a board run's splits the worker worked out.
		run_key_t finished{ };
		while( m_reader.take( m_runs, finished ) )
			finish_run_job( finished );

		// a first answer that is too late: what waits for it stops waiting.
		if( m_last_first_ask != 0 && !waiting_since( m_last_first_ask ) ) {
			m_last_first_ask = 0;
			++m_revision;
		}

		// what the leaderboard answered since the last frame.
		board_result_t result;
		Leaderboard&   leaderboard = get< Leaderboard >( );

		while( leaderboard.take_result( result ) )
			take_answer( result );

		step_import( leaderboard );
		show_progress( leaderboard );
	}

	bool Boards::fetching_runs( ) noexcept {
		// a run on show?
		for( const run_fetch_t* fetch : run_fetches( ) ) {
			if( fetch->m_request != invalid_board_request )
				return true;
		}

		// the demo of a ghost or a partner, or the watched run's segments?
		const board_request_id_t others[]{ m_ghost_demo.m_request, m_partner_demo[ 0 ].m_request,
		                                   m_partner_demo[ 1 ].m_request, m_watched_fetch };

		for( const board_request_id_t request : others ) {
			if( request != invalid_board_request )
				return true;
		}

		return false;
	}

	// an answer goes to what asked for it.
	void Boards::take_answer( board_result_t& result ) {
		if( m_import.owns( result.m_id ) ) {
			m_import.take( result );

			if( !m_import.running( ) )
				finish_import( m_import.state( ) );

			return;
		}

		switch( result.m_request ) {
		case board_request_t::demo:
			take_demo( result );
			break;
		case board_request_t::segments:
			take_segments( result );
			break;
		case board_request_t::scores:
			if( result.m_id == m_scores_request )
				take_scores( result );

			break;
		case board_request_t::standing:
			if( result.m_id == m_standing_request )
				take_standing( result );

			break;
		case board_request_t::peak:
			if( result.m_id == m_peak_request )
				take_peak( result );

			break;
		case board_request_t::changelog:
			take_changes( result );
			break;
		default:
			take( result );
			break;
		}
	}

	// a demo that was downloaded: Watch's, its partner's, a compared run's, or one
	// that says where a ghost or a partner went.
	void Boards::take_demo( board_result_t& result ) {
		if( result.m_id == m_download )
			finish_download( result );
		else if( result.m_id == m_partner_download )
			finish_partner( result );
		else if( run_fetch_t* fetch = run_fetch( result.m_id ) )
			finish_run_download( result, *fetch );
		else if( result.m_id == m_ghost_demo.m_request )
			finish_slot_demo( m_ghost_demo, result );
		else if( result.m_id == m_partner_demo[ 0 ].m_request )
			finish_slot_demo( m_partner_demo[ 0 ], result );
		else if( result.m_id == m_partner_demo[ 1 ].m_request )
			finish_slot_demo( m_partner_demo[ 1 ], result );
	}

	void Boards::take_segments( board_result_t& result ) {
		if( run_fetch_t* fetch = run_fetch( result.m_id ) )
			finish_run_segments( result, *fetch );
		else if( result.m_id == m_watched_fetch ) {
			m_watched_fetch = invalid_board_request;

			if( holds_data( result.m_status ) )
				m_watched_segments.swap( result.m_segments );
		}
	}

	void Boards::set_board( const char* map, std::vector< leaderboard::board_entry_t > entries, board_status_t status,
	                        leaderboard::source_t source, std::int64_t fetched_at ) {
		map_board_t* board = find_board( map );
		if( !board )
			return;

		board->m_entries    = std::move( entries );
		board->m_status     = status;
		board->m_source     = source;
		board->m_fetched_at = fetched_at;
		board->m_asked_at   = now( );
		board->m_known      = true;
		board->m_first_ask  = 0;
		++m_revision;
		++m_runs_revision;
	}

	void Boards::set_scores( const std::vector< leaderboard::score_t >& scores ) {
		for( map_board_t& board : m_boards ) {
			board.m_pb_ticks  = no_time;
			board.m_pb_set_at = 0;
		}

		// the time on every map the client knows.
		for( const leaderboard::score_t& score : scores ) {
			const std::int32_t index = board_map_index( score.m_map );
			if( index < 0 )
				continue;

			map_board_t& board = m_boards[ static_cast< std::size_t >( index ) ];
			board.m_pb_ticks   = ticks_from_centiseconds( score.m_score, default_interval_per_tick );
			board.m_pb_set_at  = parse_utc( score.m_timestamp );
		}

		m_scores_asked_at  = now( );
		m_scores_first_ask = 0;
		m_scores_known     = true;
		push_pbs( );
		++m_revision;
	}

	void Boards::set_changes( const char* map, const std::vector< leaderboard::change_t >& changes ) {
		map_board_t* board = find_board( map );
		if( !board )
			return;

		board->m_changes.clear( );

		for( const leaderboard::change_t& change : changes )
			board->m_changes.push_back( { ticks_from_centiseconds( change.m_score, default_interval_per_tick ),
			                              parse_utc( change.m_timestamp ), true, false } );

		board->m_changes_asked_at = now( );
		++m_revision;
	}

	void Boards::on_frame( const frame_event_t& ) {
		poll( );
	}
}
