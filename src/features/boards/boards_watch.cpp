#include "boards.h"

#include "cm_maps.h"
#include "demo_files/demo_runner.h"
#include "display_format.h"
#include "robot.h"
#include "text.h"
#include "ticks.h"

#include <cstring>
#include <string>
#include <utility>

// Watch on a board run: its demo downloaded and played, the coop partner's
// side of it, and its video page.
namespace p2sr::boards {
	namespace {
		// "Blue: hero", or only the name while it isn't known who was which;
		// empty in single player.
		std::string side_label( robot_t robot, const char* name ) {
			return robot == robot_t::none ? name : std::string{ robot_label( robot ) } + ": " + name;
		}
	}

	bool Boards::watch( const char* map, std::int32_t row, std::int32_t runner ) {
		map_board_t* board = enabled_board( map );
		if( !board || !board->m_known )
			return false;

		if( row < 0 || runner < 0 || runner > 1 )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		return start_watch( board_index( *board ), row, static_cast< std::size_t >( runner ), false );
	}

	// a friend's entry may be outside the panel, and the board may have been
	// refreshed since, so the run is found again by its demo.
	bool Boards::watch_demo( const char* map, std::int64_t demo ) {
		map_board_t* board = enabled_board( map );
		if( !board || !board->m_known || demo <= 0 )
			return false;

		const std::size_t                 index = board_index( *board );
		const leaderboard::board_entry_t* entry = demo_entry( index, demo );
		if( !entry )
			return false;

		const auto        row    = static_cast< std::int32_t >( entry - board->m_entries.data( ) );
		const std::size_t runner = entry->m_runners[ 0 ].m_demo_id == demo ? 0 : 1;

		return start_watch( index, row, runner, false );
	}

	bool Boards::watch_own( const char* map, std::int32_t local_ticks ) {
		map_board_t* board = enabled_board( map );
		if( !board || !board->m_known )
			return false;

		// is the player on this board?
		const std::int32_t you = find_entry( board->m_entries.data( ), board->m_entries.size( ), m_profile );
		if( you < 0 )
			return false;

		const leaderboard::board_entry_t& entry = board->m_entries[ static_cast< std::size_t >( you ) ];

		// the local demo is as fast: that one is played.
		const std::int32_t board_ticks = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
		if( local_ticks != no_time && board_ticks >= local_ticks )
			return false;

		const std::size_t side = std::strcmp( entry.m_runners[ 0 ].m_profile, m_profile ) == 0 ? 0 : 1;
		return start_watch( board_index( *board ), you, side, true );
	}

	bool Boards::start_watch( std::size_t index, std::int32_t which, std::size_t side, bool own ) {
		if( downloading( ) || !m_sources.m_leaderboard )
			return false;

		forget_tries( );

		const map_board_t&                board  = m_boards[ index ];
		const leaderboard::board_entry_t& entry  = board.m_entries[ static_cast< std::size_t >( which ) ];
		const board_row_t                 picked = entry_row( entry, which );

		// the run's segments, which only the new boards have. they are asked for
		// first, so the leaderboard's one worker answers them before the demo.
		const leaderboard::runner_t* timed        = demo_runner( entry );
		const bool                   has_segments = board.m_source == leaderboard::source_t::new_boards && timed &&
		                          timed->m_changelog_id > 0;
		const board_request_id_t segments =
		    has_segments ? m_sources.m_leaderboard->request_segments( timed->m_changelog_id ) : invalid_board_request;

		// the demo itself.
		const board_request_id_t request = m_sources.m_leaderboard->request_demo( entry.m_runners[ side ].m_demo_id,
		                                                                          board.m_source );
		if( request == invalid_board_request ) {
			m_sources.m_leaderboard->cancel( segments );
			return false;
		}

		// the segments of the run watched before aren't wanted any more.
		m_sources.m_leaderboard->cancel( m_watched_fetch );
		m_watched_fetch = segments;
		m_watched_segments.clear( );

		// nor is its partner's demo.
		m_sources.m_leaderboard->cancel( m_partner_download );
		m_partner_download  = invalid_board_request;
		m_partner_wanted    = false;
		m_partner_note[ 0 ] = '\0';

		// this is the download the panel shows.
		m_download           = request;
		m_download_map       = static_cast< std::int32_t >( index );
		m_download_percent   = 0;
		m_download_note[ 0 ] = '\0';
		m_download_own       = own;

		// what the playback controls and the demo info say about the run.
		m_watched_side   = side;
		m_watched_source = board.m_source;
		m_watched_ticks  = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );

		const char* who = own ? "your PB on the boards" : picked.m_name;
		m_watched_run   = std::string{ cm_maps[ index ].m_name } + display::middle_dot + who + display::middle_dot + picked.m_time +
		                " (" + picked.m_rank + ")";

		// both players' demos of it, in coop.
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

	// the watched demo is in, or it isn't coming.
	void Boards::finish_download( const board_result_t& result ) {
		m_download = invalid_board_request;
		++m_revision;

		if( result.m_status == board_status_t::cancelled )
			return;

		const boards_actions_t& actions = m_sources.m_actions;

		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) ) {
			const bool offline = result.m_status == board_status_t::offline;

			// the player's own PB: the demo on this computer stands in.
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

		watched_demo_t& watched = m_watched[ m_watched_side ];
		watched.m_path          = result.m_demo_path;

		// the demo knows who recorded it, where the board doesn't.
		if( watched.m_name[ 0 ] && watched.m_robot == robot_t::none ) {
			learn_robots( m_download_map, watched.m_demo, watched.m_path );
			watched.m_robot = demos::recorded_robot_file( watched.m_path );

			if( watched.m_robot != robot_t::none )
				m_watched[ 1 - m_watched_side ].m_robot = watched.m_robot == robot_t::blue ? robot_t::orange
				                                                                           : robot_t::blue;
		}

		// play it, and get the partner's side of the run meanwhile.
		if( !actions.m_play ||
		    !actions.m_play( actions.m_context, watched.m_path.c_str( ), watched_title( ).c_str( ) ) )
			copy_text( m_download_note, "The demo couldn't play" );
		else
			fetch_partner( );
	}

	std::string Boards::watched_title( ) const {
		const watched_demo_t& side = m_watched[ m_watched_side ];
		if( !side.m_name[ 0 ] )
			return m_watched_run;

		return m_watched_run + display::middle_dot + side_label( side.m_robot, side.m_name );
	}

	const Boards::watched_demo_t* Boards::watched_partner( const char* path ) const noexcept {
		// does the watched run's demo play?
		if( !path || !path[ 0 ] || m_watched[ m_watched_side ].m_path != path )
			return nullptr;

		const watched_demo_t& partner = m_watched[ 1 - m_watched_side ];
		return partner.m_demo > 0 ? &partner : nullptr;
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

		// not downloaded yet: switch once it is.
		if( partner->m_path.empty( ) ) {
			m_partner_wanted = true;
			forget_tries( );
			fetch_partner( );
			copy_text( m_partner_note, m_partner_download != invalid_board_request
			                               ? "Downloading the other side's demo"
			                               : "The other side's demo can't be downloaded" );

			return true;
		}

		// play on from the other side.
		m_partner_wanted    = false;
		m_partner_note[ 0 ] = '\0';
		m_watched_side      = 1 - m_watched_side;

		if( m_sources.m_actions.m_switch( m_sources.m_actions.m_context, partner->m_path.c_str( ),
		                                  watched_title( ).c_str( ) ) )
			return true;

		// it couldn't play, so the first side still does.
		m_watched_side = 1 - m_watched_side;
		copy_text( m_partner_note, "The other side's demo couldn't play" );

		return false;
	}

	void Boards::fetch_partner( ) {
		const watched_demo_t& partner = m_watched[ 1 - m_watched_side ];
		if( m_partner_download == invalid_board_request && partner.m_demo > 0 && partner.m_path.empty( ) )
			m_partner_download = m_sources.m_leaderboard->request_demo( partner.m_demo, m_watched_source );
	}

	// the partner's demo is in. when the player asked for it already and the run
	// still plays, it switches at once.
	void Boards::finish_partner( const board_result_t& result ) {
		m_partner_download = invalid_board_request;
		const bool wanted  = std::exchange( m_partner_wanted, false );

		if( result.m_status == board_status_t::cancelled )
			return;

		// the demo couldn't be had: say so only to a player who asked for it.
		++m_revision;

		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) ) {
			if( wanted )
				copy_text( m_partner_note, result.m_status == board_status_t::offline
				                               ? "The other side's demo couldn't be downloaded: offline"
				                               : "The board didn't send the other side's demo" );

			return;
		}

		// keep it as the other side's demo, and go there when the player waits for it.
		m_watched[ 1 - m_watched_side ].m_path = result.m_demo_path;

		if( wanted )
			switch_side( m_watched[ m_watched_side ].m_path.c_str( ) );
	}

	bool Boards::watch_video( const char* map, std::int32_t row, std::int32_t runner ) {
		map_board_t* board = enabled_board( map );
		if( !board || !board->m_known || !m_sources.m_actions.m_open_url )
			return false;

		if( row < 0 || runner < 0 )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		const leaderboard::board_entry_t& entry = board->m_entries[ static_cast< std::size_t >( row ) ];
		char                              url[ 160 ];

		if( !video_url( entry, static_cast< std::size_t >( runner ), url, sizeof( url ) ) )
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
}
