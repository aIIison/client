#include "cm_model.h"

#include "display_format.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

// what the challenge mode browser and its panel show: chamber names and places,
// the table, the PB history and one chamber's numbers.
namespace p2sr::cm {
	namespace {
		// the mockup's bars: the PB a short 22dp, the others from 28dp at
		// the PB's time up to 94dp for the slowest shown.
		constexpr std::int32_t pb_bar_height = 22;
		constexpr std::int32_t bar_base      = 28;
		constexpr float        bar_range     = 66.0f;

		// what the boards know of a map; nothing known is no time and no rank.
		board_entry_t lookup( const board_source_t& board, const char* map ) {
			board_entry_t entry{ no_time, 0 };
			if( !board.m_lookup || !board.m_lookup( board.m_context, map, entry ) )
				entry = { no_time, 0 };

			return entry;
		}

		// the chamber's stats; m_pb_ticks is the PB, the store folds the board's in.
		chamber_stats_t read_stats( const Store& store, const char* map ) {
			chamber_stats_t stats{ };
			store.chamber( map, timer::cm_category, stats );

			return stats;
		}

		const char* source_text( const pb_record_t& record ) noexcept {
			if( record.m_board && record.m_local )
				return "Board, client";

			return record.m_board ? "Board" : "Client";
		}

		const char* chapter_kind( cm_mode_t mode ) noexcept {
			return mode == cm_mode_t::coop ? "Coop course" : "Chapter";
		}

		// a search looks at every chamber's name; without one the chapter's are listed.
		bool listed( const cm_map_t& map, std::size_t chapter, const char* search ) noexcept {
			if( search && search[ 0 ] )
				return contains_without_case( map.m_name, search );

			return in_chapter( map, chapter );
		}
	}

	std::uint32_t chamber_number( std::size_t index ) noexcept {
		if( index >= cm_map_count )
			return 0;

		// count the chambers of its chapter up to it.
		std::uint32_t number{ };

		for( std::size_t other = 0; other <= index; ++other ) {
			if( cm_maps[ other ].m_mode == cm_maps[ index ].m_mode &&
			    cm_maps[ other ].m_chapter == cm_maps[ index ].m_chapter )
				++number;
		}

		return number;
	}

	void format_eyebrow( std::int32_t index, char* buffer, std::size_t size ) noexcept {
		if( index < 0 || static_cast< std::size_t >( index ) >= cm_map_count ) {
			copy_text( buffer, size, "" );
			return;
		}

		const cm_map_t& map = cm_maps[ index ];
		char            number[ 8 ];
		display::format_chamber_number( chamber_number( static_cast< std::size_t >( index ) ), number, sizeof( number ) );
		std::snprintf( buffer, size, "Chamber %s \xC2\xB7 %s %u", number, chapter_kind( map.m_mode ),
		               static_cast< unsigned >( map.m_chapter ) );
	}

	bool in_chapter( const cm_map_t& map, std::size_t chapter ) noexcept {
		return chapter < chapter_count && map.m_mode == cm_chapters[ chapter ].m_mode &&
		       map.m_chapter == cm_chapters[ chapter ].m_number;
	}

	timer::comparison_t next_raced( timer::comparison_t from, std::int32_t direction ) noexcept {
		// in the order the screens show them.
		constexpr timer::comparison_t raced[]{ timer::comparison_t::personal_best, timer::comparison_t::world_record,
		                                       timer::comparison_t::best_segments };
		constexpr auto                count = static_cast< std::int32_t >( std::size( raced ) );

		std::int32_t at = direction > 0 ? -1 : count;
		for( std::int32_t index = 0; index < count; ++index ) {
			if( raced[ index ] == from )
				at = index;
		}

		return raced[ ( at + direction + count ) % count ];
	}

	void format_subtitle( std::size_t chapter, const char* search, std::size_t matches, char* buffer,
	                      std::size_t size ) noexcept {
		// a search says how many it found.
		if( search && search[ 0 ] ) {
			copy_text( buffer, size,
			           display::count_text( matches, "chamber", "chambers" ) + " match \xE2\x80\x9C" + search +
			               "\xE2\x80\x9D" );

			return;
		}

		if( chapter >= chapter_count ) {
			copy_text( buffer, size, "" );
			return;
		}

		const cm_chapter_t& entry = cm_chapters[ chapter ];
		std::snprintf( buffer, size, "%s %u \xC2\xB7 %s", chapter_kind( entry.m_mode ),
		               static_cast< unsigned >( entry.m_number ), entry.m_name );
	}

	std::size_t chapter_of( const char* map ) noexcept {
		const cm_map_t* chamber = find_cm_map( map );
		if( !chamber )
			return 0;

		for( std::size_t chapter = 0; chapter < chapter_count; ++chapter ) {
			if( in_chapter( *chamber, chapter ) )
				return chapter;
		}

		return 0;
	}

	std::int32_t map_index( const char* map ) noexcept {
		const cm_map_t* chamber = find_cm_map( map );
		return chamber ? static_cast< std::int32_t >( chamber - cm_maps ) : -1;
	}

	std::size_t build_rows( const Store& store, std::size_t chapter, const char* search, const board_source_t& board,
	                        chamber_row_t* rows, std::size_t capacity ) {
		std::size_t count{ };

		for( std::size_t index = 0; index < cm_map_count && count < capacity; ++index ) {
			const cm_map_t& map = cm_maps[ index ];
			if( !listed( map, chapter, search ) )
				continue;

			// which chamber it is.
			chamber_row_t& row = rows[ count++ ];
			row                = { };
			row.m_index        = static_cast< std::int32_t >( index );
			display::format_chamber_number( chamber_number( index ), row.m_number, sizeof( row.m_number ) );
			copy_text( row.m_name, map.m_name );

			// its PB, against the WR.
			const board_entry_t   entry = lookup( board, map.m_file );
			const chamber_stats_t stats = read_stats( store, map.m_file );
			const std::int32_t    pb    = stats.m_pb_ticks;

			row.m_has_pb = pb != no_time;
			display::format_time( pb, row.m_pb, sizeof( row.m_pb ) );
			display::format_time( entry.m_world_record_ticks, row.m_world_record, sizeof( row.m_world_record ) );
			row.m_has_gap = display::format_gap( pb, entry.m_world_record_ticks, row.m_gap, sizeof( row.m_gap ),
			                                     row.m_gap_behind );

			if( entry.m_rank > 0 )
				display::format_rank( entry.m_rank, row.m_rank, sizeof( row.m_rank ) );
			else
				copy_text( row.m_rank, display::missing_text );
		}

		return count;
	}

	pb_source_t pb_source( const chamber_stats_t& stats ) noexcept {
		if( stats.m_pb_ticks == no_time )
			return pb_source_t::none;

		const bool local = stats.m_pb_ticks == stats.m_local_pb_ticks;
		const bool board = stats.m_pb_ticks == stats.m_board_pb_ticks;
		if( local && board )
			return pb_source_t::both;

		return local ? pb_source_t::local : pb_source_t::board;
	}

	namespace {
		// the merged history, one record per time: a PB can't be set twice at the
		// same time, so the same time from both sides is one run.
		struct history_t {
			std::array< pb_record_t, max_history_sources * 2 > m_records{ };
			std::size_t                                        m_count{ };

			void add( const pb_record_t& record ) noexcept {
				if( record.m_ticks == no_time )
					return;

				for( std::size_t index = 0; index < m_count; ++index ) {
					if( m_records[ index ].m_ticks == record.m_ticks ) {
						merge( record, m_records[ index ] );
						return;
					}
				}

				if( m_count < m_records.size( ) )
					m_records[ m_count++ ] = record;
			}

			// the same run from another side: it is dated when it was first seen.
			static void merge( const pb_record_t& record, pb_record_t& known ) noexcept {
				known.m_board = known.m_board || record.m_board;
				known.m_local = known.m_local || record.m_local;

				if( record.m_set_at > 0 && ( known.m_set_at <= 0 || record.m_set_at < known.m_set_at ) )
					known.m_set_at = record.m_set_at;
			}
		};

		// was a local PB slower than a board run set before it? then it never was
		// the PB. the store's rows imported from the boards are board runs.
		bool beaten( const pb_t& pb, const pb_t* local, std::size_t local_count, const pb_record_t* board,
		             std::size_t board_count ) noexcept {
			for( std::size_t index = 0; index < board_count; ++index ) {
				const pb_record_t& run = board[ index ];
				if( run.m_set_at <= pb.m_set_at && timer::board_pb_wins( pb.m_ticks, run.m_ticks ) )
					return true;
			}

			for( std::size_t index = 0; index < local_count; ++index ) {
				const pb_t& run = local[ index ];
				if( run.m_board && run.m_set_at <= pb.m_set_at && timer::board_pb_wins( pb.m_ticks, run.m_ticks ) )
					return true;
			}

			return false;
		}

		bool newer( const pb_record_t& left, const pb_record_t& right ) noexcept {
			return left.m_set_at != right.m_set_at ? left.m_set_at > right.m_set_at : left.m_ticks < right.m_ticks;
		}
	}

	std::size_t merge_history( const pb_t* local, std::size_t local_count, const pb_record_t* board,
	                           std::size_t board_count, pb_record_t* out, std::size_t capacity ) noexcept {
		if( !out )
			return 0;

		local_count = local ? std::min( local_count, max_history_sources ) : 0;
		board_count = board ? std::min( board_count, max_history_sources ) : 0;

		// the store's PBs, then the board's.
		history_t history;

		for( std::size_t index = 0; index < local_count; ++index ) {
			const pb_t& pb = local[ index ];
			if( pb.m_board )
				history.add( { pb.m_ticks, pb.m_set_at, true, false } );
			else if( !beaten( pb, local, local_count, board, board_count ) )
				history.add( { pb.m_ticks, pb.m_set_at, false, true } );
		}

		for( std::size_t index = 0; index < board_count; ++index )
			history.add( { board[ index ].m_ticks, board[ index ].m_set_at, true, false } );

		// the newest that fit.
		const auto first = history.m_records.begin( );
		std::sort( first, first + static_cast< std::ptrdiff_t >( history.m_count ), newer );

		const std::size_t kept = std::min( history.m_count, capacity );
		std::copy_n( first, kept, out );

		return kept;
	}

	void build_tabs( std::array< chapter_tab_t, chapter_count >& tabs ) noexcept {
		for( std::size_t chapter = 0; chapter < chapter_count; ++chapter ) {
			tabs[ chapter ].m_index = static_cast< std::int32_t >( chapter );
			std::snprintf( tabs[ chapter ].m_label, sizeof( tabs[ chapter ].m_label ), "%u",
			               static_cast< unsigned >( cm_chapters[ chapter ].m_number ) );
		}
	}

	void build_summary( const Store& store, std::size_t chapter, summary_t& summary ) {
		summary = { };

		if( chapter >= chapter_count ) {
			copy_text( summary.m_sum, display::missing_text );
			copy_text( summary.m_completed, display::missing_text );

			return;
		}

		// add up the chapter's PBs.
		std::int64_t  sum{ };
		std::uint32_t chambers{ };
		std::uint32_t with_pb{ };

		for( const cm_map_t& map : cm_maps ) {
			if( !in_chapter( map, chapter ) )
				continue;

			++chambers;

			const std::int32_t pb = read_stats( store, map.m_file ).m_pb_ticks;
			if( pb != no_time ) {
				sum += pb;
				++with_pb;
			}
		}

		// a sum with a chamber missing would look like a time it isn't.
		const bool complete = chambers > 0 && with_pb == chambers;
		display::format_time( complete ? static_cast< std::int32_t >( sum ) : no_time, summary.m_sum,
		                      sizeof( summary.m_sum ) );
		display::format_count( with_pb, chambers, summary.m_completed, sizeof( summary.m_completed ) );
	}

	namespace {
		const char* pb_note( pb_source_t source ) noexcept {
			switch( source ) {
			case pb_source_t::local:
				return "Set with the client";
			case pb_source_t::board:
				return "From the boards";
			case pb_source_t::both:
				return "Set with the client, on the boards";
			default:
				return "";
			}
		}

		// the PB, where it comes from, and what the boards say.
		void detail_times( const Store& store, const char* map, const board_source_t& board, detail_t& detail ) {
			const board_entry_t   entry = lookup( board, map );
			const chamber_stats_t stats = read_stats( store, map );
			const std::int32_t    pb    = stats.m_pb_ticks;

			detail.m_pb_source = pb_source( stats );
			detail.m_has_pb    = pb != no_time;
			copy_text( detail.m_pb_note, pb_note( detail.m_pb_source ) );
			display::format_time( pb, detail.m_pb, sizeof( detail.m_pb ) );

			display::format_time( entry.m_world_record_ticks, detail.m_world_record, sizeof( detail.m_world_record ) );
			detail.m_has_gap = display::format_gap( pb, entry.m_world_record_ticks, detail.m_gap,
			                                        sizeof( detail.m_gap ), detail.m_gap_behind );
			display::format_rank( entry.m_rank, detail.m_rank, sizeof( detail.m_rank ) );
		}

		// the PB history: the board's and the local PBs, newest first.
		void detail_history( const Store& store, const char* map, const board_source_t& board, detail_t& detail ) {
			std::array< pb_t, max_history_sources >        local{ };
			std::array< pb_record_t, max_history_sources > from_board{ };
			std::array< pb_record_t, max_history_rows >    merged{ };

			// what the store has, and what the boards have.
			const std::size_t local_count = store.pb_history( map, timer::cm_category, local.data( ), local.size( ) );
			std::size_t       board_count{ };

			if( board.m_history )
				board_count = board.m_history( board.m_context, map, from_board.data( ), from_board.size( ) );

			// one list of both.
			detail.m_history_count = merge_history( local.data( ), local_count, from_board.data( ), board_count,
			                                        merged.data( ), merged.size( ) );

			// its rows.
			for( std::size_t row = 0; row < detail.m_history_count; ++row ) {
				history_row_t& out = detail.m_history[ row ];
				display::format_time( merged[ row ].m_ticks, out.m_time, sizeof( out.m_time ) );
				display::format_date( merged[ row ].m_set_at, out.m_date, sizeof( out.m_date ) );
				copy_text( out.m_source, source_text( merged[ row ] ) );

				// what became of a run of this client's on its way to the boards.
				const bool  asked     = merged[ row ].m_local && board.m_submitted;
				const char* submitted = asked ? board.m_submitted( board.m_context, map, merged[ row ].m_ticks ) : nullptr;
				if( submitted )
					std::snprintf( out.m_source, sizeof( out.m_source ), "%s, %s", source_text( merged[ row ] ), submitted );
			}
		}

		// the last finished attempts, scaled by the history graph; false
		// without any, and the empty graph says so on its own.
		bool detail_graph( const Store& store, const char* map, detail_t& detail ) {
			attempts::history_graph_t graph;
			if( !attempts::chamber_graph( store, map, timer::cm_category, graph ) )
				return false;

			detail.m_bar_count = graph.m_count;

			for( std::size_t bar = 0; bar < graph.m_count; ++bar ) {
				const attempts::graph_bar_t& from = graph.m_bars[ bar ];

				const auto scaled = static_cast< std::int32_t >( std::lround( from.m_height * bar_range ) );

				detail.m_bars[ bar ].m_pb     = from.m_pb;
				detail.m_bars[ bar ].m_height = from.m_pb ? pb_bar_height : bar_base + scaled;
				detail.m_shows_pb             = detail.m_shows_pb || from.m_pb;
			}

			return true;
		}

		// this session's attempts, and where its resets happened.
		void detail_session( const Store& store, const char* map, const attempts::chamber_session_t& chamber,
		                     detail_t& detail ) {
			char finished[ 32 ]{ };
			char best[ 16 ]{ };
			hud::format_finished( chamber.m_counts, finished, sizeof( finished ) );
			display::format_time( chamber.m_best_ticks, best, sizeof( best ) );
			std::snprintf( detail.m_session, sizeof( detail.m_session ), "This session %s \xC2\xB7 best %s", finished,
			               best );

			std::array< split_t, max_store_splits > splits{ };

			const std::size_t split_count = store.pb_splits( map, timer::cm_category, splits.data( ), splits.size( ) );
			detail.m_reset_count          = hud::reset_rows( chamber.m_counts, splits.data( ), split_count,
			                                                 detail.m_resets.data( ), detail.m_resets.size( ) );
		}
	}

	void build_detail( const Store& store, const attempts::SessionStats* session, bool practice, std::int32_t index,
	                   const board_source_t& board, detail_t& detail ) {
		detail         = { };
		detail.m_index = -1;

		if( index < 0 || static_cast< std::size_t >( index ) >= cm_map_count )
			return;

		// which chamber it is.
		const cm_map_t& map = cm_maps[ index ];
		detail.m_index      = index;
		copy_text( detail.m_name, map.m_name );

		detail_times( store, map.m_file, board, detail );
		detail_history( store, map.m_file, board, detail );
		const bool graphed = detail_graph( store, map.m_file, detail );

		// this session in the current mode. a chamber never finished has no session line either.
		const attempts::chamber_session_t* chamber = session ? session->chamber( map.m_file, practice ) : nullptr;
		if( chamber && chamber->m_counts.m_attempts > 0 )
			detail_session( store, map.m_file, *chamber, detail );
		else if( graphed )
			copy_text( detail.m_session, "No attempts this session" );
	}

	bool coop_map( const char* map ) noexcept {
		return map && starts_with( map, "mp_coop_" );
	}

	bool coop_partner_ready( coop_role_t role, coop_partner_t partner ) noexcept {
		const bool there = partner == coop_partner_t::stock || partner == coop_partner_t::p2sr ||
		                   partner == coop_partner_t::splitscreen;
		return there && role == coop_role_t::host;
	}

	bool practice_solo_coop( const char* map, coop_role_t role ) noexcept {
		return coop_map( map ) && role == coop_role_t::none;
	}

	bool clears_cheat_mark( run_mode_t mode, const game_state_t& state, const char* map,
	                        std::int32_t sv_cheats ) noexcept {
		if( mode != run_mode_t::run || !map || sv_cheats != 0 )
			return false;

		// a coop guest doesn't run the server the mark counts for.
		if( coop_map( map ) )
			return state.m_coop_role == coop_role_t::host;

		// nor does a demo, and only challenge mode sends a result.
		return state.m_coop_role == coop_role_t::none && state.m_challenge_mode && !state.m_demo_playback;
	}
}
