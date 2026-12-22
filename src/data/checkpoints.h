#pragma once

#include "store.h"

#include <cstddef>

// a coop checkpoint is two split triggers, one per player: "Ground Blue" and
// "Ground Orange". a run's hits stay one split each, as the triggers
// name them; what players read and compare is the checkpoint "Ground", at
// the later of the two. every function is free of state and never allocates.
namespace p2sr {
	// one player's half of a checkpoint, from its split's name.
	struct player_split_t {
		char m_checkpoint[ sizeof( split_t::m_name ) ];
		char m_partner[ sizeof( split_t::m_name ) ];  // the other player's split
		bool m_orange;                                // Orange (P-body), else Blue (Atlas)
	};

	// false for a split that belongs to no player ("Portal").
	bool player_split( const char* name, player_split_t& player ) noexcept;

	// a run's hits (cumulative, in order) as its checkpoints: a pair becomes
	// one at the place and time of its later hit; every other split, also a
	// half whose other one is missing, stays as it is. checkpoints must not
	// be hits. returns their count.
	std::size_t fold_checkpoints( const split_t* hits, std::size_t count, split_t* checkpoints,
	                              std::size_t capacity ) noexcept;

	// whether a player's split is half of a pair: its partner is
	// one of the hits, or one of names (the trigger set's, which can still
	// come). a half without one, like a solo chamber's "Blue Gel", is a
	// checkpoint of its own.
	bool paired_split( const player_split_t& player, const split_t* hits, std::size_t count,
	                   const char* const* names = nullptr, std::size_t name_count = 0 ) noexcept;

	// where a player's own segment to hits[ index ] starts: at the
	// last checkpoint both players had passed before it (a split of no
	// player's, an unpaired half, or a pair whose halves both came earlier),
	// else at 0. the partner's half of the same checkpoint isn't one, so a
	// player's segment is the same whoever got there first. count and names
	// tell paired halves (paired_split).
	std::int32_t player_segment_start( const split_t* hits, std::size_t count, std::size_t index,
	                                   const char* const* names = nullptr, std::size_t name_count = 0 ) noexcept;

	// the most segments a run has: its checkpoints', the finish's, and each
	// player's own.
	inline constexpr std::size_t max_run_segments{ 2 * max_store_splits + 1 };

	// a run's segments as golds count them, each from the one before: its
	// checkpoints', the one up to the finish (its cumulative time; skipped
	// without a name), then each paired player's, under their split's own
	// name and from player_segment_start.
	std::size_t run_segments( const split_t* hits, std::size_t count, const split_t& finish, split_t* segments,
	                          std::size_t capacity ) noexcept;
}
