#include "cm_model.h"

#include "display_format.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace p2sr::cm {
	namespace {
		// the mockup's bars: the PB a short 22dp, the others from 28dp at
		// the PB's time up to 94dp for the slowest shown.
		constexpr std::int32_t pb_bar_height = 22;
		constexpr std::int32_t bar_base      = 28;
		constexpr float        bar_range     = 66.0f;

		board_entry_t lookup( const board_source_t& board, const char* map ) {
			board_entry_t entry{ no_time, 0 };
			if( !board.m_lookup || !board.m_lookup( board.m_context, map, entry ) )
				entry = { no_time, 0 };

			return entry;
		}

		// the chamber's stats, its PB (the store folds the board's in) and
		// where the PB comes from.
		pb_source_t chamber_pb( const Store& store, const char* map, chamber_stats_t& stats, std::int32_t& ticks ) {
			store.chamber( map, timer::cm_category, stats );
			ticks = stats.m_pb_ticks;

			return pb_source( stats );
		}

		const char* source_text( const pb_record_t& record ) noexcept {
			if( record.m_board && record.m_local )
				return "Board, client";

			return record.m_board ? "Board" : "Client";
		}

		const char* chapter_kind( cm_mode_t mode ) noexcept {
			return mode == cm_mode_t::coop ? "Coop course" : "Chapter";
		}

	}

	std::uint32_t chamber_number( std::size_t index ) noexcept {
		std::uint32_t number{ };

		for( std::size_t other = 0; other <= index && index < cm_map_count; ++other ) {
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
		std::snprintf( buffer, size, "Chamber %02u \xC2\xB7 %s %u",
		               static_cast< unsigned >( chamber_number( static_cast< std::size_t >( index ) ) ),
		               chapter_kind( map.m_mode ), static_cast< unsigned >( map.m_chapter ) );
	}

	bool in_chapter( const cm_map_t& map, std::size_t chapter ) noexcept {
		return chapter < chapter_count && map.m_mode == cm_chapters[ chapter ].m_mode &&
		       map.m_chapter == cm_chapters[ chapter ].m_number;
	}

	void format_subtitle( std::size_t chapter, const char* search, std::size_t matches, char* buffer,
	                      std::size_t size ) noexcept {
		if( search && search[ 0 ] ) {
			std::snprintf( buffer, size, "%u chamber%s match \xE2\x80\x9C%s\xE2\x80\x9D",
			               static_cast< unsigned >( matches ), matches == 1 ? "" : "s", search );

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
		const bool  searching = search && search[ 0 ];
		std::size_t count{ };
		for( std::size_t index = 0; index < cm_map_count && count < capacity; ++index ) {
			const cm_map_t& map = cm_maps[ index ];
			if( searching ? !contains_without_case( map.m_name, search ) : !in_chapter( map, chapter ) )
				continue;

			chamber_row_t& row = rows[ count++ ];
			row                = { };
			row.m_index        = static_cast< std::int32_t >( index );
			display::format_chamber_number( chamber_number( index ), row.m_number, sizeof( row.m_number ) );
			copy_text( row.m_name, map.m_name );

			chamber_stats_t     stats{ };
			std::int32_t        pb{ };
			const board_entry_t entry = lookup( board, map.m_file );
			chamber_pb( store, map.m_file, stats, pb );
			row.m_has_pb   = pb != no_time;
			row.m_attempts = static_cast< std::int32_t >( stats.m_attempts );
			display::format_time( pb, row.m_pb, sizeof( row.m_pb ) );
			display::format_time( entry.m_world_record_ticks, row.m_world_record, sizeof( row.m_world_record ) );
			row.m_has_gap = display::format_gap( pb, entry.m_world_record_ticks, row.m_gap, sizeof( row.m_gap ),
			                                     row.m_gap_behind );
		}

		return count;
	}

	pb_source_t pb_source( const chamber_stats_t& stats ) noexcept {
		if( stats.m_pb_ticks == no_time )
			return pb_source_t::none;

		if( stats.m_pb_ticks == stats.m_local_pb_ticks && stats.m_pb_ticks == stats.m_board_pb_ticks )
			return pb_source_t::both;

		return stats.m_pb_ticks == stats.m_local_pb_ticks ? pb_source_t::local : pb_source_t::board;
	}

	std::size_t merge_history( const pb_t* local, std::size_t local_count, const pb_record_t* board,
	                           std::size_t board_count, pb_record_t* out, std::size_t capacity ) noexcept {
		std::array< pb_record_t, max_history_sources * 2 > all{ };
		std::size_t                                        count{ };

		// one record per time: a PB can't be set twice at the same time, so
		// the same time from both sides (or twice on the board) is one run.
		const auto add = [ & ]( const pb_record_t& record ) {
			if( record.m_ticks == no_time )
				return;

			for( std::size_t index = 0; index < count; ++index ) {
				pb_record_t& known = all[ index ];
				if( known.m_ticks != record.m_ticks )
					continue;

				known.m_board = known.m_board || record.m_board;
				known.m_local = known.m_local || record.m_local;

				if( record.m_set_at > 0 && ( known.m_set_at <= 0 || record.m_set_at < known.m_set_at ) )
					known.m_set_at = record.m_set_at;

				return;
			}

			if( count < all.size( ) )
				all[ count++ ] = record;
		};

		// a local PB was a PB only when it beat the player's board run of the
		// time: one slower than a board time set before it is left out.
		// the store's rows imported from the boards are board runs.
		const auto beaten = [ & ]( const pb_t& pb ) {
			for( std::size_t index = 0; board && index < board_count && index < max_history_sources; ++index ) {
				if( board[ index ].m_set_at <= pb.m_set_at &&
				    timer::board_pb_wins( pb.m_ticks, board[ index ].m_ticks ) )
					return true;
			}

			for( std::size_t index = 0; local && index < local_count && index < max_history_sources; ++index ) {
				if( local[ index ].m_board && local[ index ].m_set_at <= pb.m_set_at &&
				    timer::board_pb_wins( pb.m_ticks, local[ index ].m_ticks ) )
					return true;
			}

			return false;
		};

		for( std::size_t index = 0; local && index < local_count && index < max_history_sources; ++index ) {
			const pb_t& pb = local[ index ];
			if( pb.m_board )
				add( { pb.m_ticks, pb.m_set_at, true, false } );
			else if( !beaten( pb ) )
				add( { pb.m_ticks, pb.m_set_at, false, true } );
		}

		for( std::size_t index = 0; board && index < board_count && index < max_history_sources; ++index )
			add( { board[ index ].m_ticks, board[ index ].m_set_at, true, false } );

		std::sort( all.begin( ), all.begin( ) + static_cast< std::ptrdiff_t >( count ),
		           []( const pb_record_t& left, const pb_record_t& right ) {
			           return left.m_set_at != right.m_set_at ? left.m_set_at > right.m_set_at
			                                                  : left.m_ticks < right.m_ticks;
		           } );

		const std::size_t kept = count < capacity ? count : capacity;
		for( std::size_t index = 0; out && index < kept; ++index )
			out[ index ] = all[ index ];

		return out ? kept : 0;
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

		std::int64_t  sum{ };
		std::uint32_t chambers{ };
		std::uint32_t with_pb{ };

		for( const cm_map_t& map : cm_maps ) {
			if( !in_chapter( map, chapter ) )
				continue;

			++chambers;
			chamber_stats_t stats{ };

			std::int32_t pb{ };
			if( chamber_pb( store, map.m_file, stats, pb ) != pb_source_t::none ) {
				sum += pb;
				++with_pb;
			}
		}

		// a sum with a chamber missing would look like a time it isn't.
		display::format_time( chambers > 0 && with_pb == chambers ? static_cast< std::int32_t >( sum ) : no_time,
		                      summary.m_sum, sizeof( summary.m_sum ) );
		display::format_count( with_pb, chambers, summary.m_completed, sizeof( summary.m_completed ) );
	}

	void build_detail( const Store& store, const attempts::SessionStats* session, bool practice, std::int32_t index,
	                   const board_source_t& board, detail_t& detail ) {
		detail         = { };
		detail.m_index = -1;

		if( index < 0 || static_cast< std::size_t >( index ) >= cm_map_count )
			return;

		const cm_map_t& map = cm_maps[ index ];
		detail.m_index      = index;
		format_eyebrow( index, detail.m_eyebrow, sizeof( detail.m_eyebrow ) );
		copy_text( detail.m_name, map.m_name );

		// PB, where it comes from, and what the boards say.
		chamber_stats_t     stats{ };
		std::int32_t        pb{ };
		const board_entry_t entry = lookup( board, map.m_file );
		detail.m_pb_source        = chamber_pb( store, map.m_file, stats, pb );
		detail.m_has_pb           = pb != no_time;
		display::format_time( pb, detail.m_pb, sizeof( detail.m_pb ) );
		display::format_time( entry.m_world_record_ticks, detail.m_world_record, sizeof( detail.m_world_record ) );
		detail.m_has_gap = display::format_gap( pb, entry.m_world_record_ticks, detail.m_gap, sizeof( detail.m_gap ),
		                                        detail.m_gap_behind );
		display::format_rank( entry.m_rank, detail.m_rank, sizeof( detail.m_rank ) );

		switch( detail.m_pb_source ) {
		case pb_source_t::local:
			copy_text( detail.m_pb_note, "Set with the client" );
			break;
		case pb_source_t::board:
			copy_text( detail.m_pb_note, "From the boards" );
			break;
		case pb_source_t::both:
			copy_text( detail.m_pb_note, "Set with the client, on the boards" );
			break;
		case pb_source_t::none:
			break;
		}

		// the PB history: the board's and the local PBs, newest first.
		std::array< pb_t, max_history_sources >        local{ };
		std::array< pb_record_t, max_history_sources > from_board{ };
		std::array< pb_record_t, max_history_rows >    merged{ };
		const std::size_t local_count = store.pb_history( map.m_file, timer::cm_category, local.data( ),
		                                                  local.size( ) );
		const std::size_t board_count = board.m_history ? board.m_history( board.m_context, map.m_file,
		                                                                   from_board.data( ), from_board.size( ) )
		                                                : 0;

		detail.m_history_count = merge_history( local.data( ), local_count, from_board.data( ), board_count,
		                                        merged.data( ), merged.size( ) );
		for( std::size_t row = 0; row < detail.m_history_count; ++row ) {
			history_row_t& out = detail.m_history[ row ];
			timer::format_time( merged[ row ].m_ticks, out.m_time, sizeof( out.m_time ) );
			display::format_date( merged[ row ].m_set_at, out.m_date, sizeof( out.m_date ) );
			copy_text( out.m_source, source_text( merged[ row ] ) );
		}

		// the last finished attempts, scaled by the history graph. without
		// any, the empty graph says so on its own.
		attempts::history_graph_t graph;
		const bool                graphed = attempts::chamber_graph( store, map.m_file, timer::cm_category, graph );
		if( graphed ) {
			bool shows_pb{ };

			for( std::size_t bar = 0; bar < graph.m_count; ++bar ) {
				const attempts::graph_bar_t& from = graph.m_bars[ bar ];
				detail.m_bars[ bar ].m_pb         = from.m_pb;
				detail.m_bars[ bar ].m_height =
				    from.m_pb ? pb_bar_height
				              : bar_base + static_cast< std::int32_t >( std::lround( from.m_height * bar_range ) );
				shows_pb = shows_pb || from.m_pb;
			}

			detail.m_bar_count = graph.m_count;

			char median[ 16 ]{ };
			display::format_time( graph.m_median_ticks, median, sizeof( median ) );
			std::snprintf( detail.m_median, sizeof( detail.m_median ),
			               shows_pb ? "Median %s \xC2\xB7 highlighted bar is your PB" : "Median %s", median );
		}

		// this session in the current mode, and where its resets happened.
		// a chamber never finished has no session line either.
		const attempts::chamber_session_t* chamber = session ? session->chamber( map.m_file, practice ) : nullptr;
		if( !chamber || chamber->m_counts.m_attempts == 0 ) {
			copy_text( detail.m_session, graphed ? "No attempts this session" : "" );
			return;
		}

		char finished[ 32 ]{ };
		char best[ 16 ]{ };
		hud::format_finished( chamber->m_counts, finished, sizeof( finished ) );
		display::format_time( chamber->m_best_ticks, best, sizeof( best ) );
		std::snprintf( detail.m_session, sizeof( detail.m_session ), "This session %s \xC2\xB7 best %s", finished,
		               best );

		std::array< split_t, max_store_splits > splits{ };
		const std::size_t split_count = store.pb_splits( map.m_file, timer::cm_category, splits.data( ),
		                                                 splits.size( ) );
		detail.m_reset_count = hud::reset_rows( chamber->m_counts, splits.data( ), split_count, detail.m_resets.data( ),
		                                        detail.m_resets.size( ) );
	}

	bool coop_map( const char* map ) noexcept {
		return map && std::strncmp( map, "mp_coop_", 8 ) == 0;
	}

	bool coop_partner_ready( coop_role_t role, coop_partner_t partner ) noexcept {
		return role == coop_role_t::host && ( partner == coop_partner_t::stock || partner == coop_partner_t::p2sr ||
		                                      partner == coop_partner_t::splitscreen );
	}

	bool practice_solo_coop( const char* map, coop_role_t role ) noexcept {
		return coop_map( map ) && role == coop_role_t::none;
	}

	bool clears_cheat_mark( run_mode_t mode, const game_state_t& state, const char* map,
	                        std::int32_t sv_cheats ) noexcept {
		if( mode != run_mode_t::run || !map || sv_cheats != 0 )
			return false;

		if( coop_map( map ) )
			return state.m_coop_role == coop_role_t::host;

		return state.m_coop_role == coop_role_t::none && state.m_challenge_mode && !state.m_demo_playback;
	}
}
