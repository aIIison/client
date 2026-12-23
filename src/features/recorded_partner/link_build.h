#pragma once

#include "partner_links.h"

#include <cstdint>
#include <vector>

// making the links of a track, shared by partner_links.cpp and gel_links.cpp:
// make_link starts one, finish_link says where the partner waits for it.
namespace p2sr::recorded_partner {
	// a link without its block tick yet, and with nothing in reach.
	link_t make_link( link_kind_t kind, link_side_t side, std::int32_t made, std::int32_t used ) noexcept;

	// the block tick, loitering and lag of a link: block before limit; lag as
	// its kind says.
	void finish_link( const replay_demo_t& demo, link_t& link, std::int32_t limit ) noexcept;

	// it presses a button there, by touch or by use.
	bool partner_presses( const partner_outcome_t& outcome ) noexcept;

	// the gel links (kind 11), each with the wait before the partner's own press
	// of its sprayer's button. none in a map without a sprayer.
	void gel_links( const replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t& partner,
	                const demos::robot_track_t* runner, std::vector< link_t >& out );
}
