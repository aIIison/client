#include "boards.h"

#include "board_maps.h"
#include "clock.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::boards {
	namespace {
		std::size_t map_slot( const char* map ) noexcept {
			const std::int32_t index = cm::map_index( map );
			return index < 0 ? cm_map_count : static_cast< std::size_t >( index );
		}

		bool coop_map( std::size_t index ) noexcept {
			return cm_maps[ index ].m_mode == cm_mode_t::coop;
		}

		// a Steam ID as the boards write it: digits only.
		bool profile_text( const char* text ) noexcept {
			if( !text || !text[ 0 ] || std::strlen( text ) >= leaderboard::max_profile )
				return false;
			for( ; *text; ++text ) {
				if( *text < '0' || *text > '9' )
					return false;
			}

			return true;
		}
	}

	Boards::~Boards( ) {
		remove( );
	}

	bool Boards::install( const boards_sources_t& sources ) {
		remove( );
		m_sources = sources;
		if( !m_sources.m_clock )
			m_sources.m_clock = &unix_time;

		if( Config* config = m_sources.m_config ) {
			m_steam_id_setting = config->find( steam_id_setting );
			if( m_steam_id_setting == invalid_setting ) {
				setting_info_t info{ };
				info.m_name         = steam_id_setting;
				info.m_owner        = "client";
				info.m_section      = "Leaderboards";
				info.m_label        = "Your Steam ID";
				info.m_description  = "The account whose rank and place the boards show; filled in when a map loads.";
				info.m_type         = setting_type_t::text;
				info.m_default_text = "";
				info.m_store        = setting_store_t::state;
				m_steam_id_setting  = config->add( info );
			}
			if( m_steam_id_setting != invalid_setting && profile_text( config->text( m_steam_id_setting ) ) )
				copy_text( m_profile, config->text( m_steam_id_setting ) );

			m_imported_setting = config->find( imported_setting );
			if( m_imported_setting == invalid_setting ) {
				setting_info_t info{ };
				info.m_name         = imported_setting;
				info.m_owner        = "client";
				info.m_section      = "Leaderboards";
				info.m_label        = "Imported Steam ID";
				info.m_description  = "The account whose times, golds and PB history were imported from the boards.";
				info.m_type         = setting_type_t::text;
				info.m_default_text = "";
				info.m_store        = setting_store_t::state;
				m_imported_setting  = config->add( info );
			}
		}

		// board runs' demos are read on a worker that starts with the first.
		if( m_sources.m_user_data && !m_reader.start( m_sources.m_user_data ) )
			m_sources.m_user_data = nullptr;

		// answers are picked up once per frame, and only while some are out.
		if( Events* events = m_sources.m_events ) {
			if( !events->add_listener< frame_event_t >( &on_frame, this ) )
				return false;
		}

		m_installed = true;
		ask_scores( );
		return true;
	}

	void Boards::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		cancel_import( );
		cancel_download( );
		if( Leaderboard* source = m_sources.m_leaderboard ) {
			source->cancel( m_partner_download );
			source->cancel( m_watched_fetch );
			m_watched_fetch = invalid_board_request;
			for( const map_board_t& board : m_boards ) {
				source->cancel( board.m_request );
				source->cancel( board.m_changes_request );
			}
			source->cancel( m_scores_request );
		}
		cancel_runs( );
		m_reader.stop( );
		m_runs.clear( );
		m_chosen     = { };
		m_ghost_demo = { };
		m_role_demo  = { };
		for( demo_slot_t& slot : m_partner_demo )
			slot = { };
		for( map_board_t& board : m_boards )
			board = { };
		m_partner_download = invalid_board_request;
		m_scores_request   = invalid_board_request;
		m_hold             = false;
		m_held.clear( );
		forget_player( );
		m_pending          = 0;
		m_installed        = false;
		m_steam_id_setting = invalid_setting;
		m_imported_setting = invalid_setting;
		m_profile[ 0 ]     = '\0';
		m_sources          = { };
	}

	void Boards::set_enabled( bool enabled ) {
		if( enabled == m_enabled )
			return;

		m_enabled = enabled;
		if( !enabled ) {
			cancel_import( );
			cancel_download( );
			// board runs' splits and demos too; they are asked for again when wanted.
			cancel_runs( );
		}
		push_pbs( );
		ask_scores( );
		++m_revision;
	}

	void Boards::set_steam_id( std::uint64_t steam_id ) {
		if( steam_id == 0 )
			return;

		char text[ leaderboard::max_profile ];
		std::snprintf( text, sizeof( text ), "%" PRIu64, steam_id );
		if( std::strcmp( text, m_profile ) != 0 ) {
			// another player's import stops; theirs starts below.
			cancel_import( );
			copy_text( m_profile, text );
			forget_player( );
			ask_scores( );
			++m_revision;
			if( Config* config = m_sources.m_config ) {
				if( m_steam_id_setting != invalid_setting )
					config->set_text( m_steam_id_setting, text );
			}
		}

		first_import( );
	}

	// once the game told who the player is, their data is imported
	// unless it was for this Steam ID already, or one runs.
	void Boards::first_import( ) {
		Config* config = m_sources.m_config;
		if( !m_sources.m_first_import || m_import.running( ) || !config || m_imported_setting == invalid_setting ||
		    std::strcmp( config->text( m_imported_setting ), m_profile ) == 0 )
			return;

		start_import( );
	}

	bool Boards::start_import( ) {
		Store* store = m_sources.m_store;
		if( !m_installed || !m_enabled || !m_sources.m_leaderboard || !store || !store->opened( ) || !m_profile[ 0 ] )
			return false;

		cancel_import( );
		m_import.start( m_profile, m_sources.m_user_data,
		                m_sources.m_import_interval_ms > 0 ? m_sources.m_import_interval_ms
		                                                   : BoardImport::request_interval_ms );
		toast( "Importing your times from the boards", toast_t::info );
		++m_revision;
		return true;
	}

	bool Boards::import_again( ) {
		if( m_import.running( ) ) {
			char text[ 96 ];
			if( m_import.chamber_count( ) > 0 )
				std::snprintf( text, sizeof( text ), "Importing your times from the boards: %u / %u chambers",
				               static_cast< unsigned >( m_import.chambers_done( ) ),
				               static_cast< unsigned >( m_import.chamber_count( ) ) );
			else
				copy_text( text, "Importing your times from the boards" );
			toast( text, toast_t::info );
			return true;
		}

		if( start_import( ) )
			return true;

		if( !m_enabled || !m_installed || !m_sources.m_leaderboard )
			toast( "Switch the leaderboards on to import your times", toast_t::warning );
		else if( !m_profile[ 0 ] )
			toast( "Your times can be imported once the game knows your Steam ID", toast_t::warning );
		else
			toast( "Your times can't be imported: the run history isn't available", toast_t::warning );
		return false;
	}

	void Boards::cancel_import( ) {
		if( m_import.running( ) )
			++m_revision;
		m_import.cancel( m_sources.m_leaderboard );
	}

	// done: remembered for this Steam ID, so the next start doesn't import
	// again. failed: nothing was written, and the next start tries again.
	void Boards::finish_import( import_state_t state ) {
		++m_revision;
		if( state == import_state_t::failed ) {
			toast( "Your times couldn't be imported: the boards can't be reached. The next start tries again",
			       toast_t::warning );
			return;
		}

		Config* config = m_sources.m_config;
		if( config && m_imported_setting != invalid_setting )
			config->set_text( m_imported_setting, m_import.profile( ) );

		char text[ 128 ];
		format_import_summary( m_import.pb_count( ), m_import.gold_count( ), m_import.history_count( ), text,
		                       sizeof( text ) );
		toast( text, toast_t::success );
	}

	void Boards::toast( const char* text, toast_t kind ) const {
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_toast_context, text, kind );
	}

	Boards::map_board_t* Boards::find_board( const char* map ) noexcept {
		const std::size_t index = map_slot( map );
		return index < cm_map_count ? &m_boards[ index ] : nullptr;
	}

	std::int64_t Boards::now( ) const {
		return m_sources.m_clock ? m_sources.m_clock( ) : unix_time( );
	}

	// one request per chamber at a time; the network at most once per
	// board_ttl (the leaderboard also answers from its cache within it). the
	// first time the cache is read before, whatever its age, so there is
	// something to show when the network is slow or away.
	void Boards::ask( std::size_t index, bool cache_only ) {
		map_board_t& board  = m_boards[ index ];
		Leaderboard* source = m_sources.m_leaderboard;
		if( !m_installed || !m_enabled || !source )
			return;
		if( cache_only ? board.m_cache_read || board.m_known
		               : board.m_asked_at != 0 && now( ) - board.m_asked_at < Leaderboard::board_ttl )
			return;

		if( !board.m_known && board.m_first_ask == 0 )
			board.m_first_ask = m_last_first_ask = now( );
		board.m_wanted = board.m_wanted || !cache_only;
		if( board.m_request != invalid_board_request )
			return;

		const char* id         = board_map_id( cm_maps[ index ].m_file );
		const bool  read_cache = !board.m_known && !board.m_cache_read;
		board.m_request        = read_cache          ? source->request_cached_board( id, coop_map( index ) )
		                         : coop_map( index ) ? source->request_coop_board( id )
		                                             : source->request_sp_board( id );
		if( board.m_request == invalid_board_request ) {
			board.m_wanted    = false;
			board.m_first_ask = 0;
			return;
		}

		++m_pending;
		if( read_cache ) {
			board.m_cache_read = true;
		} else {
			board.m_asked_at = now( );
			board.m_wanted   = false;
		}
	}

	// the worker answers one request after another, so a chapter takes as long
	// as it takes; a board that can't be reached holds nothing up for long.
	bool Boards::waiting_since( std::int64_t first_ask ) const {
		return first_ask != 0 &&
		       now( ) - ( first_ask > m_last_answer ? first_ask : m_last_answer ) < first_answer_limit;
	}

	bool Boards::pending( const char* map, bool changes ) const {
		const std::size_t index = map_slot( map );
		if( !m_enabled || index >= cm_map_count )
			return false;

		const map_board_t& board = m_boards[ index ];
		return waiting_since( board.m_first_ask ) || waiting_since( m_scores_first_ask ) ||
		       ( changes && board.m_changes_request != invalid_board_request &&
		         waiting_since( board.m_changes_asked_at ) );
	}

	void Boards::hold( bool hold ) {
		m_hold = hold;
		if( hold || m_held.empty( ) )
			return;

		std::vector< board_result_t > held;
		held.swap( m_held );
		for( board_result_t& result : held )
			answer( result );
	}

	// the player's times on every map, the same way: once per profile_ttl,
	// answered from the cache within it and when offline. they are the
	// store's board PBs every screen shows (the main menu's Continue card
	// and Recent PBs too), so they are asked for as soon as the player
	// is known, not only when a board screen opens.
	void Boards::ask_scores( ) {
		Leaderboard* source = m_sources.m_leaderboard;
		if( !m_installed || !m_enabled || !source || !m_profile[ 0 ] || m_scores_request != invalid_board_request )
			return;
		if( m_scores_asked_at != 0 && now( ) - m_scores_asked_at < Leaderboard::profile_ttl )
			return;

		m_scores_request = source->request_scores( m_profile );
		if( m_scores_request == invalid_board_request )
			return;

		++m_pending;
		m_scores_asked_at = now( );
		if( !m_scores_known )
			m_scores_first_ask = m_last_first_ask = m_scores_asked_at;
	}

	void Boards::ask_changes( std::size_t index ) {
		map_board_t& board  = m_boards[ index ];
		Leaderboard* source = m_sources.m_leaderboard;
		if( !m_installed || !m_enabled || !source || !m_profile[ 0 ] ||
		    board.m_changes_request != invalid_board_request )
			return;
		if( board.m_changes_asked_at != 0 && now( ) - board.m_changes_asked_at < Leaderboard::profile_ttl )
			return;

		board.m_changes_request = source->request_changelog( m_profile, board_map_id( cm_maps[ index ].m_file ) );
		if( board.m_changes_request == invalid_board_request )
			return;

		++m_pending;
		board.m_changes_asked_at = m_last_first_ask = now( );
	}

	// another player (or none): the last one's times and changelogs go, and
	// answers still out for them are dropped when they arrive.
	void Boards::forget_player( ) {
		m_scores_asked_at  = 0;
		m_scores_first_ask = 0;
		m_scores_known     = false;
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
		Store* store = m_sources.m_store;
		if( !store )
			return;

		std::vector< board_pb_t > pbs;
		for( std::size_t index = 0; m_enabled && index < cm_map_count; ++index ) {
			const map_board_t& board = m_boards[ index ];
			if( board.m_pb_ticks == no_time )
				continue;

			board_pb_t pb{ };
			copy_text( pb.m_map, cm_maps[ index ].m_file );
			pb.m_ticks  = board.m_pb_ticks;
			pb.m_set_at = board.m_pb_set_at;
			pbs.push_back( pb );
		}
		store->set_board_pbs( timer::cm_category, pbs.data( ), pbs.size( ) );
	}

	bool Boards::fill_entry( const map_board_t& board, cm::board_entry_t& entry ) const {
		entry = { no_time, 0 };
		if( !board.m_known || board.m_entries.empty( ) )
			return false;

		const std::int32_t you     = find_entry( board.m_entries.data( ), board.m_entries.size( ), m_profile );
		entry.m_world_record_ticks = ticks_from_centiseconds( board.m_entries.front( ).m_score,
		                                                      default_interval_per_tick );
		entry.m_rank               = you >= 0 ? board.m_entries[ static_cast< std::size_t >( you ) ].m_rank : 0;
		return true;
	}

	bool Boards::lookup( const char* map, cm::board_entry_t& entry ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board )
			return false;

		ask_scores( );
		ask( static_cast< std::size_t >( board - m_boards.data( ) ), false );
		return fill_entry( *board, entry );
	}

	std::size_t Boards::history( const char* map, cm::pb_record_t* records, std::size_t capacity ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !records )
			return 0;

		ask_scores( );
		ask_changes( static_cast< std::size_t >( board - m_boards.data( ) ) );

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
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board )
			return false;

		ask( static_cast< std::size_t >( board - m_boards.data( ) ), true );
		return fill_entry( *board, entry );
	}

	void Boards::panel( const char* map, board_panel_t& panel, timer::comparison_t comparison ) {
		const std::int32_t first = panel.m_first;
		panel                    = { };
		panel.m_first            = first;
		panel.m_own              = -1;
		map_board_t* board       = m_enabled ? find_board( map ) : nullptr;
		if( !board ) {
			copy_text( panel.m_note, m_enabled ? "This chamber has no board"
			                                   : "The boards are switched off (Settings, leaderboards)" );
			return;
		}

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		ask( index, false );

		// the download of a run of this chamber, or why the last one failed.
		if( m_download_map == static_cast< std::int32_t >( index ) ) {
			panel.m_downloading      = downloading( );
			panel.m_download_percent = m_download_percent;
			if( panel.m_downloading )
				std::snprintf( panel.m_download, sizeof( panel.m_download ),
				               m_download_percent > 0 ? "Downloading the demo \xC2\xB7 %d%%" : "Downloading the demo",
				               static_cast< int >( m_download_percent ) );
			else
				copy_text( panel.m_download, m_download_note );
		}

		if( !board->m_known ) {
			panel.m_loading = true;
			copy_text( panel.m_note, "Loading the board" );
			copy_text( panel.m_rank, "" );
			compare_panel( index, comparison, panel );
			return;
		}

		const leaderboard::board_entry_t* entries = board->m_entries.data( );
		const std::size_t                 count   = board->m_entries.size( );
		panel.m_count          = build_window( entries, count, m_profile, panel.m_first, panel.m_rows.data( ),
		                                       panel.m_rows.size( ) );
		panel.m_total          = static_cast< std::int32_t >( count );
		const std::int32_t you = find_entry( entries, count, m_profile );
		panel.m_own            = you;
		format_rank( you >= 0 ? entries[ static_cast< std::size_t >( you ) ].m_rank : 0, count, m_profile[ 0 ] != '\0',
		             panel.m_rank, sizeof( panel.m_rank ) );
		format_note( board->m_status, board->m_source, count > 0, now( ) - board->m_fetched_at, panel.m_note,
		             sizeof( panel.m_note ) );
		if( count == 0 && board->m_status == board_status_t::ok )
			copy_text( panel.m_note, "No runs on this board yet" );
		compare_panel( index, comparison, panel );
	}

	bool Boards::watch( const char* map, std::int32_t row, std::int32_t runner ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || row < 0 || runner < 0 || runner > 1 )
			return false;

		return static_cast< std::size_t >( row ) < board->m_entries.size( ) &&
		       start_watch( static_cast< std::size_t >( board - m_boards.data( ) ), row,
		                    static_cast< std::size_t >( runner ), false );
	}

	const std::vector< leaderboard::board_entry_t >* Boards::entries( const char* map ) {
		const map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		return board && board->m_known ? &board->m_entries : nullptr;
	}

	// A friend's entry may be outside the browser panel, and the board may
	// have refreshed while leaving the chamber. Resolve the demo again by id.
	bool Boards::watch_demo( const char* map, std::int64_t demo ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || demo <= 0 )
			return false;

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		const auto*       entry = demo_entry( index, demo );
		return entry && start_watch( index, static_cast< std::int32_t >( entry - board->m_entries.data( ) ),
		                             entry->m_runners[ 0 ].m_demo_id == demo ? 0 : 1, false );
	}

	bool Boards::watch_own( const char* map, std::int32_t local_ticks ) {
		map_board_t*       board = m_enabled ? find_board( map ) : nullptr;
		const std::int32_t you =
		    board && board->m_known ? find_entry( board->m_entries.data( ), board->m_entries.size( ), m_profile ) : -1;
		if( you < 0 )
			return false;

		const leaderboard::board_entry_t& entry = board->m_entries[ static_cast< std::size_t >( you ) ];
		if( local_ticks != no_time &&
		    ticks_from_centiseconds( entry.m_score, default_interval_per_tick ) >= local_ticks )
			return false;

		const std::size_t side = std::strcmp( entry.m_runners[ 0 ].m_profile, m_profile ) == 0 ? 0 : 1;
		return start_watch( static_cast< std::size_t >( board - m_boards.data( ) ), you, side, true );
	}

	bool Boards::start_watch( std::size_t index, std::int32_t which, std::size_t side, bool own ) {
		if( downloading( ) || !m_sources.m_leaderboard )
			return false;

		const map_board_t&                board  = m_boards[ index ];
		const leaderboard::board_entry_t& entry  = board.m_entries[ static_cast< std::size_t >( which ) ];
		const board_row_t                 picked = entry_row( entry, which );
		// the run's segments, new boards only: asked for first, so the
		// leaderboard's one worker answers them before the demo.
		const leaderboard::runner_t* timed    = demo_runner( entry );
		const board_request_id_t     segments = board.m_source == leaderboard::source_t::new_boards && timed &&
                                                    timed->m_changelog_id > 0
		                                            ? m_sources.m_leaderboard->request_segments( timed->m_changelog_id )
		                                            : invalid_board_request;
		const board_request_id_t     request = m_sources.m_leaderboard->request_demo( entry.m_runners[ side ].m_demo_id,
		                                                                              board.m_source );
		if( request == invalid_board_request ) {
			m_sources.m_leaderboard->cancel( segments );
			return false;
		}
		m_sources.m_leaderboard->cancel( m_watched_fetch );
		m_watched_fetch = segments;
		m_watched_segments.clear( );

		// the partner's demo of the run watched before isn't needed any more.
		m_sources.m_leaderboard->cancel( m_partner_download );
		m_partner_download  = invalid_board_request;
		m_partner_wanted    = false;
		m_partner_note[ 0 ] = '\0';

		m_download           = request;
		m_download_map       = static_cast< std::int32_t >( index );
		m_download_percent   = 0;
		m_download_note[ 0 ] = '\0';
		m_download_own       = own;

		m_watched_side   = side;
		m_watched_source = board.m_source;
		m_watched_ticks  = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
		m_watched_run    = std::string{ cm_maps[ index ].m_name } + " \xC2\xB7 " +
		                ( own ? "your PB on the boards" : picked.m_name ) + " \xC2\xB7 " + picked.m_time + " (" +
		                picked.m_rank + ")";
		for( std::size_t player = 0; player < m_watched.size( ); ++player ) {
			m_watched[ player ]         = { };
			m_watched[ player ].m_demo  = entry.m_runners[ player ].m_demo_id;
			m_watched[ player ].m_robot = runner_robot( entry, player );
			if( picked.m_coop )
				copy_text( m_watched[ player ].m_name, entry.m_runners[ player ].m_name );
		}
		++m_revision;
		return true;
	}

	namespace {
		// "Blue: hero", or only the name while it isn't known who was which;
		// empty in single player.
		std::string side_label( robot_t robot, const char* name ) {
			return robot == robot_t::none ? name : std::string{ robot_label( robot ) } + ": " + name;
		}
	}

	std::string Boards::watched_title( ) const {
		const watched_demo_t& side = m_watched[ m_watched_side ];
		return side.m_name[ 0 ] ? m_watched_run + " \xC2\xB7 " + side_label( side.m_robot, side.m_name )
		                        : m_watched_run;
	}

	const Boards::watched_demo_t* Boards::watched_partner( const char* path ) const noexcept {
		const watched_demo_t& partner = m_watched[ 1 - m_watched_side ];
		return path && path[ 0 ] && m_watched[ m_watched_side ].m_path == path && partner.m_demo > 0 ? &partner
		                                                                                             : nullptr;
	}

	bool Boards::other_side( const char* path, char* label, std::size_t label_size, char* note,
	                         std::size_t note_size ) const {
		const watched_demo_t* partner = watched_partner( path );
		copy_text( label, label_size, partner ? side_label( partner->m_robot, partner->m_name ).c_str( ) : "" );
		copy_text( note, note_size, partner ? m_partner_note : "" );
		return partner != nullptr;
	}

	std::int32_t Boards::watched_run( const char* path, std::vector< leaderboard::segment_t >& segments ) const {
		segments.clear( );
		if( !path || !path[ 0 ] || m_watched[ m_watched_side ].m_path != path )
			return no_time;

		segments = m_watched_segments;
		return m_watched_ticks;
	}

	bool Boards::switch_side( const char* path ) {
		const watched_demo_t* partner = watched_partner( path );
		if( !partner || !m_sources.m_actions.m_switch )
			return false;

		++m_revision;
		if( partner->m_path.empty( ) ) {
			m_partner_wanted = true;
			fetch_partner( );
			copy_text( m_partner_note, m_partner_download != invalid_board_request
			                               ? "Downloading the other side's demo"
			                               : "The other side's demo can't be downloaded" );
			return true;
		}

		m_partner_wanted    = false;
		m_partner_note[ 0 ] = '\0';
		m_watched_side      = 1 - m_watched_side;
		if( m_sources.m_actions.m_switch( m_sources.m_actions.m_context, partner->m_path.c_str( ),
		                                  watched_title( ).c_str( ) ) )
			return true;

		m_watched_side = 1 - m_watched_side;
		copy_text( m_partner_note, "The other side's demo couldn't play" );
		return false;
	}

	void Boards::fetch_partner( ) {
		const watched_demo_t& partner = m_watched[ 1 - m_watched_side ];
		if( m_partner_download == invalid_board_request && partner.m_demo > 0 && partner.m_path.empty( ) )
			m_partner_download = m_sources.m_leaderboard->request_demo( partner.m_demo, m_watched_source );
	}

	// switched to at once when the player already asked for it, if the run
	// still plays.
	void Boards::finish_partner( const board_result_t& result ) {
		m_partner_download = invalid_board_request;
		const bool wanted  = std::exchange( m_partner_wanted, false );
		if( result.m_status == board_status_t::cancelled )
			return;

		++m_revision;
		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) ) {
			if( wanted )
				copy_text( m_partner_note, result.m_status == board_status_t::offline
				                               ? "The other side's demo couldn't be downloaded: offline"
				                               : "The board didn't send the other side's demo" );
			return;
		}

		m_watched[ 1 - m_watched_side ].m_path = result.m_demo_path;
		if( wanted )
			switch_side( m_watched[ m_watched_side ].m_path.c_str( ) );
	}

	bool Boards::watch_video( const char* map, std::int32_t row, std::int32_t runner ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || row < 0 || runner < 0 || !m_sources.m_actions.m_open_url )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		char url[ 160 ];
		if( !video_url( board->m_entries[ static_cast< std::size_t >( row ) ], static_cast< std::size_t >( runner ),
		                url, sizeof( url ) ) )
			return false;

		return m_sources.m_actions.m_open_url( m_sources.m_actions.m_context, url );
	}

	void Boards::cancel_download( ) {
		if( !downloading( ) )
			return;

		// the leaderboard still answers it, as cancelled; poll drops that.
		if( m_sources.m_leaderboard )
			m_sources.m_leaderboard->cancel( m_download );
		m_download           = invalid_board_request;
		m_download_note[ 0 ] = '\0';
		++m_revision;
	}

	// a board's answer arrived: the cache's is followed by the network's, and
	// while a screen holds the times it shows, it waits.
	void Boards::take( board_result_t& result ) {
		for( std::size_t index = 0; index < cm_map_count; ++index ) {
			map_board_t& board = m_boards[ index ];
			if( board.m_request != result.m_id )
				continue;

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
			const bool places     = result.m_status == board_status_t::ok || result.m_status == board_status_t::stale;
			if( board.m_wanted ) {
				ask( index, false );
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

			if( m_hold ) {
				m_held.push_back( std::move( result ) );
			} else {
				answer( result );
			}
			return;
		}
	}

	void Boards::answer( board_result_t& result ) {
		if( result.m_request == board_request_t::scores ) {
			if( result.m_key == m_profile )
				set_scores( result.m_scores );
			return;
		}

		for( map_board_t& board : m_boards ) {
			const char* id = board_map_id( cm_maps[ static_cast< std::size_t >( &board - m_boards.data( ) ) ].m_file );
			if( !id || result.m_key != id )
				continue;

			// a failure keeps an earlier answer's places and says so.
			const bool have_places = result.m_status == board_status_t::ok || result.m_status == board_status_t::stale;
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
		if( result.m_key != m_profile ||
		    ( result.m_status != board_status_t::ok && result.m_status != board_status_t::stale ) )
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

			const char*       map = cm_maps[ static_cast< std::size_t >( &board - m_boards.data( ) ) ].m_file;
			const std::string key = std::string{ m_profile } + "/" + board_map_id( map );
			if( result.m_key == key &&
			    ( result.m_status == board_status_t::ok || result.m_status == board_status_t::stale ) )
				set_changes( map, result.m_changes );
			else
				++m_revision;
			return;
		}
	}

	void Boards::finish_download( const board_result_t& result ) {
		m_download = invalid_board_request;
		++m_revision;
		if( result.m_status == board_status_t::cancelled )
			return;
		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) ) {
			const bool              offline = result.m_status == board_status_t::offline;
			const boards_actions_t& actions = m_sources.m_actions;
			if( m_download_own && actions.m_play_local_pb &&
			    actions.m_play_local_pb( actions.m_context, cm_maps[ m_download_map ].m_file ) )
				toast( offline ? "The boards are offline: playing your PB from this computer"
				               : "The boards didn't send your PB: playing the one from this computer",
				       toast_t::info );
			else
				copy_text( m_download_note, offline ? "The demo couldn't be downloaded: the boards are offline"
				                                    : "The board didn't send a playable demo" );
			return;
		}

		// the demo knows who recorded it, where the board doesn't.
		watched_demo_t& watched = m_watched[ m_watched_side ];
		watched.m_path          = result.m_demo_path;
		if( watched.m_name[ 0 ] && watched.m_robot == robot_t::none ) {
			learn_robots( m_download_map, watched.m_demo, watched.m_path );
			watched.m_robot = demos::recorded_robot_file( watched.m_path );
			if( watched.m_robot != robot_t::none )
				m_watched[ 1 - m_watched_side ].m_robot = watched.m_robot == robot_t::blue ? robot_t::orange
				                                                                           : robot_t::blue;
		}

		const boards_actions_t& actions = m_sources.m_actions;
		if( !actions.m_play ||
		    !actions.m_play( actions.m_context, watched.m_path.c_str( ), watched_title( ).c_str( ) ) )
			copy_text( m_download_note, "The demo couldn't play" );
		else
			fetch_partner( );
	}

	void Boards::poll( ) {
		Leaderboard* source = m_sources.m_leaderboard;
		if( !source || ( m_pending == 0 && !downloading( ) && m_partner_download == invalid_board_request &&
		                 !fetching_runs( ) && m_reader.pending( ) == 0 && !m_import.running( ) ) )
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

		board_result_t result;
		while( source->take_result( result ) ) {
			take_answer( result );
		}

		step_import( *source );
		show_progress( *source );
	}

	bool Boards::fetching_runs( ) const noexcept {
		return m_compare_fetch.m_request != invalid_board_request || m_own_fetch.m_request != invalid_board_request ||
		       m_view_fetch.m_request != invalid_board_request || m_ghost_demo.m_request != invalid_board_request ||
		       m_partner_demo[ 0 ].m_request != invalid_board_request ||
		       m_partner_demo[ 1 ].m_request != invalid_board_request ||
		       m_role_demo.m_request != invalid_board_request || m_watched_fetch != invalid_board_request;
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
		case board_request_t::changelog:
			take_changes( result );
			break;
		default:
			take( result );
			break;
		}
	}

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
		else if( result.m_id == m_role_demo.m_request ) {
			finish_slot_demo( m_role_demo, result );
			++m_revision;
		}
	}

	void Boards::take_segments( board_result_t& result ) {
		if( run_fetch_t* fetch = run_fetch( result.m_id ) )
			finish_run_segments( result, *fetch );
		else if( result.m_id == m_watched_fetch ) {
			m_watched_fetch = invalid_board_request;
			if( result.m_status == board_status_t::ok || result.m_status == board_status_t::stale )
				m_watched_segments.swap( result.m_segments );
		}
	}

	// the import's next request, once its interval passed; its end.
	void Boards::step_import( Leaderboard& source ) {
		if( !m_import.running( ) || !m_sources.m_store )
			return;

		const std::int64_t now_ms = std::chrono::duration_cast< std::chrono::milliseconds >(
		                                std::chrono::steady_clock::now( ).time_since_epoch( ) )
		                                .count( );
		const import_state_t state = m_import.step( source, *m_sources.m_store, now_ms );
		if( state != import_state_t::running )
			finish_import( state );
	}

	// the bar moves in whole percents.
	void Boards::show_progress( Leaderboard& source ) {
		if( !downloading( ) )
			return;

		std::uint64_t received{ };
		std::uint64_t total{ };
		source.download_progress( received, total );
		const std::int32_t percent = total > 0 ? static_cast< std::int32_t >( received * 100 / total ) : 0;
		if( percent != m_download_percent ) {
			m_download_percent = percent > 100 ? 100 : percent;
			++m_revision;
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
		for( const leaderboard::score_t& score : scores ) {
			const std::int32_t index = board_map_index( score.m_map );
			if( index < 0 )
				continue;

			map_board_t& board = m_boards[ static_cast< std::size_t >( index ) ];
			board.m_pb_ticks   = ticks_from_centiseconds( score.m_score, default_interval_per_tick );
			board.m_pb_set_at  = leaderboard::timestamp_seconds( score.m_timestamp );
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
			                              leaderboard::timestamp_seconds( change.m_timestamp ), true, false } );
		board->m_changes_asked_at = now( );
		++m_revision;
	}

	void Boards::on_frame( void* context, const frame_event_t& ) {
		static_cast< Boards* >( context )->poll( );
	}
}
