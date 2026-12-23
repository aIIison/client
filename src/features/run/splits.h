#pragma once

#include "store.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>

// times and splits as numbers and text: segments, golds and the sum of best. free functions that never
// allocate, so the tests check them directly.
namespace p2sr::timer {
	// ---- times --------------------------------------------------------------

	// times show in hundredths truncated like the game's own result
	// (ticks_to_centiseconds in ticks.h): 565 ticks at 1/60 s is 941.67,
	// shown 9.41. A tick is 1.67 hundredths, so not every hundredth is a
	// possible time.

	// the difference between two times as they are shown: each truncated to
	// hundredths first, so a split shown 9.41 against a PB shown 8.83 reads
	// +0.58, the gap a reader works out from the two shown times. false when
	// either time is no_time.
	bool delta_centiseconds( std::int32_t current, std::int32_t reference, std::int64_t& centiseconds,
	                         float interval_per_tick = default_interval_per_tick ) noexcept;

	// a time into a caller's buffer: "9.42", "1:35.13", "1:02:03.45"; "-"
	// for no_time. returns the characters written (without the terminator),
	// 0 when the buffer is too small; the buffer is always terminated when
	// size > 0. never allocates.
	std::size_t format_time( std::int32_t ticks, char* buffer, std::size_t size,
	                         float interval_per_tick = default_interval_per_tick ) noexcept;

	// a difference in hundredths with its sign: "+0.59", "-0.14", "-1:02.30";
	// "0.00" when it is zero.
	std::size_t format_delta_centiseconds( std::int64_t centiseconds, char* buffer, std::size_t size ) noexcept;

	// a tick difference, truncated toward zero like a time.
	std::size_t format_delta( std::int32_t ticks, char* buffer, std::size_t size,
	                          float interval_per_tick = default_interval_per_tick ) noexcept;

	// ---- splits and segments ---------------------------------------------------

	// current minus reference, or no_time when either is missing. negative
	// means ahead.
	inline std::int32_t delta( std::int32_t current, std::int32_t reference ) noexcept {
		return current == no_time || reference == no_time ? no_time : current - reference;
	}

	// the segment ending at split index: its cumulative time minus the one
	// before (the first segment starts at 0). no_time when either is missing.
	std::int32_t segment_ticks( const split_t* splits, std::size_t count, std::size_t index ) noexcept;

	// the split with this name, or null.
	const split_t* find_split( const split_t* splits, std::size_t count, const char* name ) noexcept;

	// a segment beats the gold when there is no gold yet, or it is faster.
	inline bool beats_gold( std::int32_t segment, std::int32_t gold ) noexcept {
		if( segment == no_time || segment < 0 )
			return false;

		return gold == no_time || segment < gold;
	}

	// one split of the running attempt with everything the HUD shows.
	struct live_split_t {
		split_t      m_split;     // name and cumulative time
		std::int32_t m_segment;   // this attempt's segment
		std::int32_t m_pb_delta;  // against the PB's split of the same name; no_time without one
		std::int32_t m_gold;      // the gold for this name before this attempt; no_time without one
		bool         m_new_gold;  // this segment beat it
	};

	// ---- the PB --------------------------------------------------------------

	// whether the player's board time is their PB rather than the client's
	// local PB: a local PB counts only when it beats the board run. a
	// tie is the same run, kept local, which has its splits for sure.
	inline bool board_pb_wins( std::int32_t local, std::int32_t board ) noexcept {
		return board != no_time && ( local == no_time || board < local );
	}

	// ---- golds and the sum of best ---------------------------------------------

	// a split's best segment: its gold, or the attempt's segment that beat it; no_time without either.
	std::int32_t best_segment( const char* name, const split_t* golds, std::size_t gold_count,
	                           const live_split_t* splits, std::size_t split_count ) noexcept;

	// adds a segment to a sum; the sum stays no_time once one is missing.
	std::int32_t add_segment( std::int32_t sum, std::int32_t segment ) noexcept;

	// the sum of best of a route: every split of it by name, at its
	// gold or at the segment of an attempt that beat it. an attempt that
	// doesn't count never sets a gold, so pass none of its splits. no_time
	// while any split of the route has no gold, or no route is known.
	std::int32_t sum_of_best( const split_t* route, std::size_t route_count, const split_t* golds,
	                          std::size_t gold_count, const live_split_t* splits = nullptr,
	                          std::size_t split_count = 0 ) noexcept;

	// whether a run's segment ending at its split index is one segment of the route: the split before it
	// is the same in both. a run that lacks a split of the route has a segment over two of the route's
	// there, which is no gold. true without a route, and for a split the route doesn't have.
	bool route_segment( const split_t* route, std::size_t route_count, const split_t* run, std::size_t index ) noexcept;

	// the player's own board run as the baseline of the golds: each
	// of its segments becomes the gold of a split that has none or a slower
	// one. a split without a time, and the one after it, give none, nor
	// does a segment that isn't one of the route's (route_segment). returns
	// the gold count.
	std::size_t fold_golds( const split_t* run, std::size_t run_count, split_t* golds, std::size_t gold_count,
	                        std::size_t capacity, const split_t* route = nullptr,
	                        std::size_t route_count = 0 ) noexcept;

	// the segment from a run's last split to its finish; no_time without a
	// split or a time, or when a route is given and the run's last split
	// isn't the route's last: the rest of the way then holds the route's
	// splits the run lacks.
	std::int32_t finish_segment( const split_t* splits, std::size_t count, std::int32_t ticks,
	                             const split_t* route = nullptr, std::size_t route_count = 0 ) noexcept;

	// the same for an attempt whose route isn't known (no PB): its own splits
	// are the route once it finished, and no_time before that.
	std::int32_t finished_sum_of_best( const split_t* golds, std::size_t gold_count, const live_split_t* splits,
	                                   std::size_t split_count ) noexcept;
}
