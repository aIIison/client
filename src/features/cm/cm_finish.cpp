#include "cm_finish.h"

#include "display_format.h"
#include "run_mode/run_mode.h"
#include "text.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::cm {
	namespace {
		// one phrase per run mode reason, in its order.
		constexpr const char* reason_phrases[]{
		    "practice mode was on",
		    "cheats were on",
		    "the timescale was changed",
		    "sv_cheats and host_timescale couldn't be read",
		    "a server plugin was loaded",
		    "an unverified mod was loaded",
		    "unverified fixes were on",
		    "modpacks aren't verified yet",
		};
		static_assert( sizeof( reason_phrases ) / sizeof( reason_phrases[ 0 ] ) == static_cast< std::size_t >( run_mode::reason_t::count ), "every reason needs a phrase" );

		constexpr const char* test_phrase     = "test runs never go to the boards";
		constexpr const char* untimed_phrase  = "the client didn't time this run";
		constexpr const char* unblocked_text  = "The game's own upload couldn't be blocked, so it may still submit this run";
		constexpr const char* submitted_text  = "The game submits it to the boards";
		constexpr const char* kept_back_text  = "Not submitted to the boards";
		constexpr const char* test_kept_text  = "A test run: not submitted to the boards";
		constexpr const char* guest_text      = "Your host's time; the game submits it to the boards";
		constexpr const char* guest_kept_text = "Your host's time; not submitted to the boards";
	}

	const char* not_counted_reason( bool practice, std::uint32_t not_legal ) noexcept {
		if( practice )
			return reason_phrases[ static_cast< std::size_t >( run_mode::reason_t::practice ) ];
		for( std::size_t reason = 0; reason < static_cast< std::size_t >( run_mode::reason_t::count ); ++reason ) {
			if( not_legal >> reason & 1u )
				return reason_phrases[ reason ];
		}

		return nullptr;
	}

	bool may_upload( const upload_check_t& check, const char*& why ) noexcept {
		if( check.m_test_mode ) {
			why = test_phrase;
			return false;
		}
		if( !check.m_timed ) {
			why = untimed_phrase;
			return false;
		}
		if( const char* reason = not_counted_reason( check.m_practice, check.m_not_legal ) ) {
			why = reason;
			return false;
		}

		return true;
	}

	std::int32_t next_chamber( std::int32_t index ) noexcept {
		if( index < 0 || static_cast< std::size_t >( index ) >= cm_map_count )
			return -1;
		for( std::size_t next = static_cast< std::size_t >( index ) + 1; next < cm_map_count; ++next ) {
			if( cm_maps[ next ].m_mode == cm_maps[ index ].m_mode )
				return static_cast< std::int32_t >( next );
		}

		return -1;
	}

	void build_finish( const finish_input_t& input, finish_view_t& view ) {
		view              = { };
		view.m_index      = input.m_map ? map_index( input.m_map ) : -1;
		view.m_next       = next_chamber( view.m_index );
		view.m_coop_guest = input.m_coop_guest;
		if( view.m_index >= 0 ) {
			format_eyebrow( view.m_index, view.m_eyebrow, sizeof( view.m_eyebrow ) );
			copy_text( view.m_name, cm_maps[ view.m_index ].m_name );
		} else {
			copy_text( view.m_name, input.m_map ? input.m_map : "" );
		}
		if( view.m_next >= 0 )
			copy_text( view.m_next_name, cm_maps[ view.m_next ].m_name );

		// the time against the PB from before it. only an attempt that
		// counts can be a new PB; one that doesn't still shows its delta.
		const char* reason = not_counted_reason( input.m_check.m_practice, input.m_check.m_not_legal );
		const bool  counts = reason == nullptr;
		timer::format_time( input.m_ticks, view.m_time, sizeof( view.m_time ) );
		display::format_time( input.m_previous_pb, view.m_pb, sizeof( view.m_pb ) );
		view.m_has_delta = display::format_gap( input.m_ticks, input.m_previous_pb, view.m_delta, sizeof( view.m_delta ), view.m_behind );
		view.m_new_pb    = counts && input.m_saved && ( input.m_previous_pb == no_time || input.m_ticks < input.m_previous_pb );

		// golds: set only by an attempt that counts.
		std::size_t golds{ };
		for( std::size_t index = 0; input.m_splits && index < input.m_split_count; ++index )
			golds += input.m_splits[ index ].m_new_gold ? 1u : 0u;
		const char* plural = input.m_split_count == 1 ? "" : "s";
		if( input.m_split_count == 0 )
			copy_text( view.m_golds, "No splits" );
		else if( !counts || !input.m_saved )
			std::snprintf( view.m_golds, sizeof( view.m_golds ), "%zu split%s \xC2\xB7 no golds saved", input.m_split_count, plural );
		else if( golds == 0 )
			std::snprintf( view.m_golds, sizeof( view.m_golds ), "No new golds \xC2\xB7 %zu split%s", input.m_split_count, plural );
		else
			std::snprintf( view.m_golds, sizeof( view.m_golds ), "%zu new gold%s \xC2\xB7 %zu split%s", golds, golds == 1 ? "" : "s", input.m_split_count, plural );
		display::format_time( input.m_sum_of_best, view.m_sum_of_best, sizeof( view.m_sum_of_best ) );

		// each split with its possible time save; a gold one only marked as
		// such when the attempt counts, as only then is it kept.
		view.m_split_count = input.m_splits ? std::min( input.m_split_count, max_finish_splits ) : 0;
		for( std::size_t index = 0; index < view.m_split_count; ++index ) {
			const timer::live_split_t& live = input.m_splits[ index ];
			finish_split_t&            row  = view.m_splits[ index ];
			copy_text( row.m_name, live.m_split.m_name );
			timer::format_time( live.m_split.m_ticks, row.m_time, sizeof( row.m_time ) );
			display::format_time( timer::time_save( live.m_segment, live.m_gold ), row.m_save, sizeof( row.m_save ) );
			row.m_gold = live.m_new_gold && counts && input.m_saved;
		}

		// what the boards know: their WR and the player's place before this run.
		const board_entry_t board = input.m_board_known ? input.m_board : board_entry_t{ no_time, 0 };
		display::format_time( board.m_world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );
		display::format_rank( board.m_rank, view.m_rank, sizeof( view.m_rank ) );

		// saved, and what happens with the boards.
		view.m_saved = counts && input.m_saved;
		if( view.m_saved )
			copy_text( view.m_status, "Saved" );
		else if( reason )
			std::snprintf( view.m_status, sizeof( view.m_status ), "Not saved \xC2\xB7 %s", reason );
		else
			copy_text( view.m_status, "Not saved" );

		const char* why{ };
		if( may_upload( input.m_check, why ) )
			copy_text( view.m_boards, input.m_coop_guest ? guest_text : submitted_text );
		else if( !input.m_guarded ) {
			copy_text( view.m_boards, unblocked_text );
			view.m_boards_problem = true;
		} else if( input.m_check.m_test_mode )
			copy_text( view.m_boards, test_kept_text );
		else
			copy_text( view.m_boards, input.m_coop_guest ? guest_kept_text : kept_back_text );
	}
}
