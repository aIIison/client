#include "boards.h"

#include "board_maps.h"
#include "clock.h"
#include "text.h"
#include "ticks.h"
#include "timer/timer.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>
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
				m_steam_id_setting  = config->add( info );
			}
			if( m_steam_id_setting != invalid_setting && profile_text( config->text( m_steam_id_setting ) ) )
				copy_text( m_profile, config->text( m_steam_id_setting ) );
		}

		// answers are picked up once per frame, and only while some are out.
		if( Events* events = m_sources.m_events ) {
			if( !events->add_listener< frame_event_t >( &on_frame, this ) )
				return false;
		}

		m_installed = true;
		return true;
	}

	void Boards::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		cancel_download( );
		for( map_board_t& board : m_boards ) {
			if( m_sources.m_leaderboard && board.m_request != invalid_board_request )
				m_sources.m_leaderboard->cancel( board.m_request );
			board = { };
		}
		m_pending          = 0;
		m_installed        = false;
		m_steam_id_setting = invalid_setting;
		m_profile[ 0 ]     = '\0';
		m_sources          = { };
	}

	void Boards::set_enabled( bool enabled ) {
		if( enabled == m_enabled )
			return;

		m_enabled = enabled;
		if( !enabled )
			cancel_download( );
		++m_revision;
	}

	void Boards::set_steam_id( std::uint64_t steam_id ) {
		char text[ leaderboard::max_profile ];
		std::snprintf( text, sizeof( text ), "%" PRIu64, steam_id );
		if( steam_id == 0 || std::strcmp( text, m_profile ) == 0 )
			return;

		copy_text( m_profile, text );
		++m_revision;
		if( Config* config = m_sources.m_config ) {
			if( m_steam_id_setting != invalid_setting && config->set_text( m_steam_id_setting, text ) )
				config->save( );
		}
	}

	Boards::map_board_t* Boards::find_board( const char* map ) noexcept {
		const std::size_t index = map_slot( map );
		return index < cm_map_count ? &m_boards[ index ] : nullptr;
	}

	std::int64_t Boards::now( ) const {
		return m_sources.m_clock ? m_sources.m_clock( ) : unix_time( );
	}

	// one request per chamber at a time; the network at most once per
	// board_ttl (the leaderboard also answers from its cache within it).
	void Boards::ask( std::size_t index, bool cache_only ) {
		map_board_t& board  = m_boards[ index ];
		Leaderboard* source = m_sources.m_leaderboard;
		if( !m_installed || !m_enabled || !source || board.m_request != invalid_board_request )
			return;
		if( cache_only ? board.m_cache_read || board.m_known : board.m_asked_at != 0 && now( ) - board.m_asked_at < Leaderboard::board_ttl )
			return;

		const char* id  = board_map_id( cm_maps[ index ].m_file );
		board.m_request = cache_only ? source->request_cached_board( id, coop_map( index ) ) : coop_map( index ) ? source->request_coop_board( id )
		                                                                                                         : source->request_sp_board( id );
		if( board.m_request == invalid_board_request )
			return;

		++m_pending;
		if( cache_only )
			board.m_cache_read = true;
		else
			board.m_asked_at = now( );
	}

	bool Boards::fill_entry( const map_board_t& board, cm::board_entry_t& entry ) const {
		if( !board.m_known || board.m_entries.empty( ) )
			return false;

		const std::int32_t you     = find_entry( board.m_entries.data( ), board.m_entries.size( ), m_profile );
		entry.m_world_record_ticks = ticks_from_centiseconds( board.m_entries.front( ).m_score, timer::default_interval_per_tick );
		entry.m_rank               = you >= 0 ? board.m_entries[ static_cast< std::size_t >( you ) ].m_rank : 0;
		return true;
	}

	bool Boards::lookup( const char* map, cm::board_entry_t& entry ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board )
			return false;

		ask( static_cast< std::size_t >( board - m_boards.data( ) ), false );
		return fill_entry( *board, entry );
	}

	bool Boards::peek( const char* map, cm::board_entry_t& entry ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board )
			return false;

		ask( static_cast< std::size_t >( board - m_boards.data( ) ), true );
		return fill_entry( *board, entry );
	}

	void Boards::panel( const char* map, board_panel_t& panel ) {
		panel              = { };
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board ) {
			copy_text( panel.m_note, m_enabled ? "This chamber has no board" : "The boards are switched off (Settings, leaderboards)" );
			return;
		}

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		ask( index, false );

		// the download of a run of this chamber, or why the last one failed.
		if( m_download_map == static_cast< std::int32_t >( index ) ) {
			panel.m_downloading      = downloading( );
			panel.m_download_percent = m_download_percent;
			if( panel.m_downloading )
				std::snprintf( panel.m_download, sizeof( panel.m_download ), m_download_percent > 0 ? "Downloading the demo \xC2\xB7 %d%%" : "Downloading the demo", static_cast< int >( m_download_percent ) );
			else
				copy_text( panel.m_download, m_download_note );
		}

		if( !board->m_known ) {
			panel.m_loading = true;
			copy_text( panel.m_note, "Loading the board" );
			copy_text( panel.m_rank, "" );
			return;
		}

		const leaderboard::board_entry_t* entries = board->m_entries.data( );
		const std::size_t                 count   = board->m_entries.size( );
		panel.m_count                             = build_rows( entries, count, m_profile, panel.m_rows.data( ), panel.m_rows.size( ) );
		const std::int32_t you                    = find_entry( entries, count, m_profile );
		format_rank( you >= 0 ? entries[ static_cast< std::size_t >( you ) ].m_rank : 0, count, m_profile[ 0 ] != '\0', panel.m_rank, sizeof( panel.m_rank ) );
		format_note( board->m_status, board->m_source, count > 0, now( ) - board->m_fetched_at, panel.m_note, sizeof( panel.m_note ) );
		if( count == 0 && board->m_status == board_status_t::ok )
			copy_text( panel.m_note, "No runs on this board yet" );
	}

	bool Boards::watch( const char* map, std::int32_t row ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || downloading( ) || row < 0 || !m_sources.m_leaderboard )
			return false;

		std::array< board_row_t, max_panel_rows > rows{ };
		const std::size_t                         count = build_rows( board->m_entries.data( ), board->m_entries.size( ), m_profile, rows.data( ), rows.size( ) );
		if( static_cast< std::size_t >( row ) >= count )
			return false;

		const board_row_t&                picked = rows[ static_cast< std::size_t >( row ) ];
		const leaderboard::board_entry_t& entry  = board->m_entries[ static_cast< std::size_t >( picked.m_entry ) ];
		const leaderboard::runner_t*      runner = demo_runner( entry );
		if( !runner )
			return false;

		const board_request_id_t request = m_sources.m_leaderboard->request_demo( demo_id( *runner, board->m_source ), board->m_source );
		if( request == invalid_board_request )
			return false;

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		m_download              = request;
		m_download_map          = static_cast< std::int32_t >( index );
		m_download_percent      = 0;
		m_download_note[ 0 ]    = '\0';
		std::snprintf( m_download_title, sizeof( m_download_title ), "%s \xC2\xB7 %s \xC2\xB7 %s (#%s)", cm_maps[ index ].m_name, picked.m_name, picked.m_time, picked.m_rank );
		++m_revision;
		return true;
	}

	bool Boards::watch_video( const char* map, std::int32_t row ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || row < 0 || !m_sources.m_actions.m_open_url )
			return false;

		std::array< board_row_t, max_panel_rows > rows{ };
		const std::size_t                         count = build_rows( board->m_entries.data( ), board->m_entries.size( ), m_profile, rows.data( ), rows.size( ) );
		if( static_cast< std::size_t >( row ) >= count )
			return false;

		char url[ 160 ];
		if( !video_url( board->m_entries[ static_cast< std::size_t >( rows[ static_cast< std::size_t >( row ) ].m_entry ) ], url, sizeof( url ) ) )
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

	void Boards::take( board_result_t& result ) {
		for( map_board_t& board : m_boards ) {
			if( board.m_request != result.m_id )
				continue;

			board.m_request = invalid_board_request;
			if( m_pending > 0 )
				--m_pending;
			if( result.m_status == board_status_t::cancelled )
				return;

			// a failure keeps an earlier answer's places and says so; a
			// cache-only read that found nothing changes nothing.
			const bool have_places = result.m_status == board_status_t::ok || result.m_status == board_status_t::stale;
			if( !have_places && ( board.m_known || board.m_asked_at == 0 ) ) {
				if( board.m_known )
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
			return;
		}
	}

	void Boards::finish_download( const board_result_t& result ) {
		m_download = invalid_board_request;
		++m_revision;
		if( result.m_status == board_status_t::cancelled )
			return;
		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) ) {
			copy_text( m_download_note, result.m_status == board_status_t::offline ? "The demo couldn't be downloaded: the boards are offline" : "The board didn't send a playable demo" );
			return;
		}

		const boards_actions_t& actions = m_sources.m_actions;
		if( !actions.m_play || !actions.m_play( actions.m_context, result.m_demo_path.c_str( ), m_download_title ) )
			copy_text( m_download_note, "The demo couldn't play" );
	}

	void Boards::poll( ) {
		Leaderboard* source = m_sources.m_leaderboard;
		if( !source || ( m_pending == 0 && !downloading( ) ) )
			return;

		board_result_t result;
		while( source->take_result( result ) ) {
			if( result.m_request == board_request_t::demo ) {
				if( result.m_id == m_download )
					finish_download( result );
				continue;
			}
			take( result );
		}

		// the bar moves in whole percents.
		if( downloading( ) ) {
			std::uint64_t received{ };
			std::uint64_t total{ };
			source->download_progress( received, total );
			const std::int32_t percent = total > 0 ? static_cast< std::int32_t >( received * 100 / total ) : 0;
			if( percent != m_download_percent ) {
				m_download_percent = percent > 100 ? 100 : percent;
				++m_revision;
			}
		}
	}

	void Boards::set_board( const char* map, std::vector< leaderboard::board_entry_t > entries, board_status_t status, leaderboard::source_t source, std::int64_t fetched_at ) {
		map_board_t* board = find_board( map );
		if( !board )
			return;

		board->m_entries    = std::move( entries );
		board->m_status     = status;
		board->m_source     = source;
		board->m_fetched_at = fetched_at;
		board->m_asked_at   = now( );
		board->m_known      = true;
		++m_revision;
	}

	void Boards::on_frame( void* context, const frame_event_t& ) {
		static_cast< Boards* >( context )->poll( );
	}
}
