#pragma once

#include "store.h"

#include <cstddef>

// a coop checkpoint is two split triggers, one per player: "Ground Blue" and
// "Ground Orange" (#723). a run's hits stay one split each, as the triggers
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
	std::size_t fold_checkpoints( const split_t* hits, std::size_t count, split_t* checkpoints, std::size_t capacity ) noexcept;

	// the most segments a run has: its checkpoints', the finish's, and each
	// player's own.
	inline constexpr std::size_t max_run_segments{ 2 * max_store_splits + 1 };

	// a run's segments as golds count them, each from the one before: its
	// checkpoints', the one up to the finish (its cumulative time; skipped
	// without a name), then each player's, under their split's own name.
	std::size_t run_segments( const split_t* hits, std::size_t count, const split_t& finish, split_t* segments, std::size_t capacity ) noexcept;
}
