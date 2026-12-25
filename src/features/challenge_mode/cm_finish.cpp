#include "cm_finish.h"

#include "display_format.h"
#include "run/run_mode.h"
#include "text.h"

#include <algorithm>
#include <cstdio>

// what the run-finished panel says about an attempt, and whether it goes to the
// boards.
namespace p2sr::cm {
	namespace {
		// one phrase per run mode reason, in its order.
		constexpr const char* reason_phrases[]{
		    "practice mode was on",
		    "cheats were on",
		    "the timescale was changed",
		    "cheats were on",
		    "the timescale was changed",
		    "practice mode was on",
		    "sv_cheats and host_timescale couldn't be read",
		    "a server plugin was loaded",
		    "an unverified mod was loaded",
		    "an unapproved content mod was loaded",
		    "unverified fixes were on",
		    "an unapproved modpack was loaded",
		    "the game was started for a test",
		    "a development command was used",
		    "a setting was outside the rules",
		    "this is a development build",
		    "the game was started with instant savestates",
		};
		static_assert( sizeof( reason_phrases ) / sizeof( reason_phrases[ 0 ] ) ==
		                   static_cast< std::size_t >( run_mode::reason_t::count ),
		               "every reason needs a phrase" );

		// what clears each reason, in the same order: the pre-run check
		// (the run badge) has a button for most of them.
		constexpr const char* fix_phrases[]{
		    "Switch to Run mode",
		    "Turn off sv_cheats",
		    "Set the timescale back to 1",
		    "Keep sv_cheats off for the whole attempt",
		    "Keep the timescale at 1 for the whole attempt",
		    "Stay in Run mode for the whole attempt",
		    "Restart the game",
		    "Start the game without server plugins",
		    "Turn off unverified mods",
		    "Turn off unapproved content mods",
		    "Turn off unverified fixes",
		    "Turn off modpacks",
		    "Start the game without -p2sr_test",
		    "Leave development commands to Practice mode",
		    "Set it back inside the rules",
		    "Use a release build",
		    "Restart for runs from the pre-run check",
		};
		static_assert( sizeof( fix_phrases ) / sizeof( fix_phrases[ 0 ] ) ==
		                   static_cast< std::size_t >( run_mode::reason_t::count ),
		               "every reason needs a fix" );

		constexpr std::size_t no_reason = static_cast< std::size_t >( run_mode::reason_t::count );

		// the first reason in run mode's order; no_reason when it counts.
		std::size_t first_reason( bool practice, std::uint32_t not_legal ) noexcept {
			if( practice )
				return static_cast< std::size_t >( run_mode::reason_t::practice );

			for( std::size_t reason = 0; reason < no_reason; ++reason ) {
				if( not_legal >> reason & 1u )
					return reason;
			}

			return no_reason;
		}

		constexpr const char* test_phrase    = "test runs never go to the boards";
		constexpr const char* untimed_phrase = "the client didn't time this run";
		constexpr const char* unblocked_text =
		    "The game's own upload couldn't be blocked, so it may still submit this run";
		constexpr const char* submitted_text = "The game submits it to the boards";
		constexpr const char* marked_text    = "Not submitted: the game still counts this session as cheated";
		constexpr const char* kept_back_text = "Not submitted to the boards";
		constexpr const char* test_kept_text = "A test run: not submitted to the boards";
	}

	const char* not_counted_reason( bool practice, std::uint32_t not_legal ) noexcept {
		const std::size_t reason = first_reason( practice, not_legal );
		return reason == no_reason ? nullptr : reason_phrases[ reason ];
	}

	const char* not_counted_fix( bool practice, std::uint32_t not_legal ) noexcept {
		const std::size_t reason = first_reason( practice, not_legal );
		return reason == no_reason ? nullptr : fix_phrases[ reason ];
	}

	bool may_upload( const upload_check_t& check, const char*& why ) noexcept {
		// a scripted check never goes to the boards.
		if( check.m_test_mode ) {
			why = test_phrase;
			return false;
		}

		// nor does a run nobody timed.
		if( !check.m_timed ) {
			why = untimed_phrase;
			return false;
		}

		// nor one that doesn't count.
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

	void partner_waits( const partner_sync::log_t& log, finish_view_t& view ) noexcept {
		view.m_wait_count = log.m_wait_count;
		for( std::size_t index = 0; index < log.m_wait_count; ++index ) {
			const partner_sync::wait_row_t& wait = log.m_waits[ index ];
			finish_wait_t&                  row  = view.m_waits[ index ];
			copy_text( row.m_name, partner_sync::wait_name( wait.m_wait ) );
			display::format_time( wait.m_at, row.m_time, sizeof( row.m_time ) );
			display::format_time( wait.m_ticks, row.m_waited, sizeof( row.m_waited ) );
		}
	}

	// -- the panel --

	namespace {
		// which chamber this was, and which one Next starts.
		void name_chambers( const char* map, finish_view_t& view ) {
			if( view.m_index >= 0 ) {
				format_eyebrow( view.m_index, view.m_eyebrow, sizeof( view.m_eyebrow ) );
				copy_text( view.m_name, cm_maps[ view.m_index ].m_name );
			}
			else {
				copy_text( view.m_name, map ? map : "" );
			}

			if( view.m_next >= 0 ) {
				copy_text( view.m_next_name, cm_maps[ view.m_next ].m_name );
				std::snprintf( view.m_next_label, sizeof( view.m_next_label ), "Next: %s", view.m_next_name );
			}
			else {
				copy_text( view.m_next_label, "Next chamber" );
			}
		}

		// the time against the PB from before it. only an attempt that
		// counts can be a new PB; one that doesn't still shows its delta.
		void compare_pb( const finish_input_t& input, finish_view_t& view ) {
			view.m_ticks       = input.m_ticks;
			view.m_previous_pb = input.m_previous_pb;
			timer::format_time( input.m_ticks, view.m_time, sizeof( view.m_time ) );
			display::format_time( input.m_previous_pb, view.m_pb, sizeof( view.m_pb ) );

			// how far from it?
			view.m_has_delta = display::format_gap( input.m_ticks, input.m_previous_pb, view.m_delta,
			                                        sizeof( view.m_delta ), view.m_behind );

			// is it a new PB? a first finish is one too.
			const bool faster = input.m_previous_pb == no_time || input.m_ticks < input.m_previous_pb;
			view.m_new_pb     = view.m_saved && faster;

			// the PB that still stands is just "PB"; a new one makes it the previous.
			copy_text( view.m_pb_label, view.m_new_pb ? "Previous PB" : "PB" );
		}

		// golds: set only by an attempt that counts. always the golds, then
		// the splits. a practice attempt shows none, nor the gold and time
		// save columns or the sum of best.
		void count_golds( const finish_input_t& input, finish_view_t& view ) {
			view.m_golds_shown = !input.m_check.m_practice;

			// how many were set?
			std::size_t golds{ };

			for( std::size_t index = 0; input.m_splits && index < input.m_split_count; ++index )
				golds += input.m_splits[ index ].m_new_gold ? 1u : 0u;

			const char* plural = input.m_split_count == 1 ? "" : "s";

			if( input.m_split_count == 0 )
				copy_text( view.m_golds, "No splits" );
			else if( !view.m_golds_shown )
				std::snprintf( view.m_golds, sizeof( view.m_golds ), "%zu split%s", input.m_split_count, plural );
			else if( !view.m_saved )
				std::snprintf( view.m_golds, sizeof( view.m_golds ), "No golds saved \xC2\xB7 %zu split%s",
				               input.m_split_count, plural );
			else if( golds == 0 )
				std::snprintf( view.m_golds, sizeof( view.m_golds ), "No new golds \xC2\xB7 %zu split%s",
				               input.m_split_count, plural );
			else
				std::snprintf( view.m_golds, sizeof( view.m_golds ), "%zu new gold%s \xC2\xB7 %zu split%s", golds,
				               golds == 1 ? "" : "s", input.m_split_count, plural );

			const std::int32_t sum_of_best = view.m_golds_shown ? input.m_sum_of_best : no_time;
			display::format_time( sum_of_best, view.m_sum_of_best, sizeof( view.m_sum_of_best ) );
		}

		// each split; a gold one only marked as such when the attempt counts,
		// as only then is it kept. the golds themselves are the Best
		// segments comparison.
		void list_splits( const finish_input_t& input, finish_view_t& view ) {
			view.m_split_count = input.m_splits ? std::min( input.m_split_count, max_finish_splits ) : 0;
			for( std::size_t index = 0; index < view.m_split_count; ++index ) {
				const timer::live_split_t& live = input.m_splits[ index ];
				finish_split_t&            row  = view.m_splits[ index ];

				// its name and time.
				copy_text( row.m_name, live.m_split.m_name );
				copy_text( row.m_split, live.m_split.m_name );
				row.m_ticks = live.m_split.m_ticks;
				timer::format_time( live.m_split.m_ticks, row.m_time, sizeof( row.m_time ) );

				const bool golds_count = view.m_golds_shown && view.m_saved;
				row.m_gold             = live.m_new_gold && golds_count;

				if( !input.m_players )
					continue;

				// the players' pills, named as the HUD names the row.
				const timer::row_players_t& players = input.m_players[ index ];
				copy_text( row.m_name, players.m_name );
				pill_view( players.m_players[ 0 ], row.m_blue );
				pill_view( players.m_players[ 1 ], row.m_orange );
				row.m_blue.m_gold   = row.m_blue.m_gold && golds_count;
				row.m_orange.m_gold = row.m_orange.m_gold && golds_count;
			}
		}

		// saved, and what happens with the boards.
		void tell_status( const finish_input_t& input, finish_view_t& view ) {
			const char* reason = not_counted_reason( input.m_check.m_practice, input.m_check.m_not_legal );

			// was it saved, and if not, what would make the next one count?
			if( view.m_saved )
				copy_text( view.m_status, "Saved" );
			else if( reason ) {
				std::snprintf( view.m_status, sizeof( view.m_status ), "Not saved \xC2\xB7 %s", reason );
				copy_text( view.m_fix, not_counted_fix( input.m_check.m_practice, input.m_check.m_not_legal ) );
			}
			else {
				copy_text( view.m_status, "Not saved" );
			}

			// does the game send it to the boards?
			const char* why{ };
			if( may_upload( input.m_check, why ) )
				copy_text( view.m_boards, input.m_cheat_session ? marked_text : submitted_text );
			else if( !input.m_guarded ) {
				copy_text( view.m_boards, unblocked_text );
				view.m_boards_problem = true;
			}
			else if( input.m_check.m_test_mode )
				copy_text( view.m_boards, test_kept_text );
			else
				copy_text( view.m_boards, kept_back_text );
		}
	}

	void build_finish( const finish_input_t& input, finish_view_t& view ) {
		// which chamber, and does the attempt count?
		view              = { };
		view.m_index      = input.m_map ? map_index( input.m_map ) : -1;
		view.m_next       = next_chamber( view.m_index );
		view.m_coop       = input.m_coop;
		view.m_coop_guest = input.m_coop_guest;
		view.m_saved      = input.m_saved && !not_counted_reason( input.m_check.m_practice, input.m_check.m_not_legal );
		name_chambers( input.m_map, view );

		// a recorded partner that waited for the player.
		view.m_partner_waited = input.m_partner_waited > 0;
		if( view.m_partner_waited )
			display::format_time( input.m_partner_waited, view.m_partner_wait, sizeof( view.m_partner_wait ) );

		if( input.m_partner_sync )
			partner_waits( *input.m_partner_sync, view );

		// the time, the golds and the splits.
		compare_pb( input, view );
		count_golds( input, view );
		list_splits( input, view );

		// what the boards know: their WR and the player's place before this run.
		const board_entry_t board = input.m_board_known ? input.m_board : board_entry_t{ no_time, 0 };
		view.m_board_known        = input.m_board_known;
		display::format_time( board.m_world_record_ticks, view.m_world_record, sizeof( view.m_world_record ) );
		display::format_rank( board.m_rank, view.m_rank, sizeof( view.m_rank ) );

		// the Splits tab's comparison comes later (compare_finish): dashes until then.
		compare_finish( timer::comparison_t::personal_best, nullptr, 0, no_time, view );

		tell_status( input, view );
	}

	void compare_finish( timer::comparison_t comparison, const split_t* splits, std::size_t count,
	                     std::int32_t final_ticks, finish_view_t& view ) noexcept {
		for( std::size_t index = 0; index < view.m_split_count; ++index ) {
			finish_split_t&    row       = view.m_splits[ index ];
			const split_t*     reference = splits ? timer::find_split( splits, count, row.m_split ) : nullptr;
			const std::int32_t ticks     = reference ? reference->m_ticks : no_time;
			std::int64_t       centiseconds{ };

			// the comparison's time at this split.
			row.m_compared = ticks != no_time;
			display::format_time( ticks, row.m_compare, sizeof( row.m_compare ) );

			// and how far from it this run was.
			if( timer::delta_centiseconds( row.m_ticks, ticks, centiseconds ) )
				timer::format_delta_centiseconds( centiseconds, row.m_delta, sizeof( row.m_delta ) );
			else
				copy_text( row.m_delta, display::missing_text );

			row.m_ahead  = row.m_compared && centiseconds < 0;
			row.m_behind = row.m_compared && centiseconds > 0;
		}

		// the footer: the final time against the comparison's.
		std::snprintf( view.m_gap_label, sizeof( view.m_gap_label ), "Gap to %s",
		               timer::comparison_short_label( comparison ) );
		view.m_has_gap = display::format_gap( view.m_ticks, final_ticks, view.m_gap, sizeof( view.m_gap ),
		                                      view.m_gap_behind );
	}
}
