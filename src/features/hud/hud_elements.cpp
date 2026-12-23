#include "hud_elements.h"

namespace p2sr::hud {
	namespace {
		constexpr std::uint32_t chamber_only{ layout_bit( layout_id_t::fullgame ) };

		// practice-only elements show in the practice layout alone.
		constexpr std::uint32_t run_layouts{ layout_bit( layout_id_t::challenge_mode ) |
		                                     layout_bit( layout_id_t::fullgame ) };
	}

	// the client's elements: documents in ui/screens/hud, each anchored to
	// the corner or edge it sits at in the mockup, margin_x and margin_y
	// (hud_registry.h) in from the screen's edges. A value that grows pushes the
	// element away from its anchor, never off the screen. The challenge
	// mode timer and the attempt element, both about one chamber, are
	// hidden in the fullgame layout.
	const built_in_t built_in[]{
	    { { "timer", "screens/hud/timer.rml", "Timer", margin_x, margin_y, true, anchor_t::top_left, chamber_only,
	        timer_options.m_options, timer_options.m_count },
	      { anchor_t::top_left, 0.025f, 0.044f } },
	    { { "status", "screens/hud/status.rml", "Status chips", -margin_x, margin_y, true, anchor_t::top_right, 0,
	        status_options.m_options, status_options.m_count },
	      { anchor_t::top_left, 0.805f, 0.044f } },
	    // off until the player turns them on: a fresh layout shows the
	    // timer and the status chips. a saved layout keeps what it has.
	    { { "inputs", "screens/hud/inputs.rml", "Inputs", margin_x, -margin_y, false, anchor_t::bottom_left, 0,
	        inputs_options.m_options, inputs_options.m_count },
	      { anchor_t::top_left, 0.025f, 0.778f } },
	    { { "speed", "screens/hud/speed.rml", "Speed", 0.0f, -margin_y, false, anchor_t::bottom, 0,
	        speed_options.m_options, speed_options.m_count },
	      { anchor_t::top_left, 0.4f, 0.823f } },
	    { { "attempt", "screens/hud/attempt.rml", "Attempt", -margin_x, -margin_y, false, anchor_t::bottom_right,
	        chamber_only, attempt_options.m_options, attempt_options.m_count },
	      { anchor_t::top_left, 0.825f, 0.7f } },
	    // off until the player turns them on, stacked at the right edge's middle.
	    { { "position", "screens/hud/position.rml", "Position", -margin_x, -0.165f, false, anchor_t::right, 0,
	        position_options.m_options, position_options.m_count } },
	    { { "angles", "screens/hud/angles.rml", "Angles", -margin_x, 0.0f, false, anchor_t::right, 0,
	        angles_options.m_options, angles_options.m_count } },
	    { { "velocity", "screens/hud/velocity.rml", "Velocity", -margin_x, 0.165f, false, anchor_t::right, 0,
	        velocity_options.m_options, velocity_options.m_count } },
	    // off until the player turns it on, at the top edge's middle, clear of the corners.
	    { { "performance", "screens/hud/performance.rml", "Performance", 0.0f, margin_y, false, anchor_t::top, 0,
	        performance_options.m_options, performance_options.m_count } },
	    // practice only, off until the player turns them on, stacked at the left edge's middle.
	    { { "jump_stats",
	        "screens/hud/jump_stats.rml",
	        "Jump stats",
	        margin_x,
	        -0.06f,
	        false,
	        anchor_t::left,
	        run_layouts,
	        jump_options.m_options,
	        jump_options.m_count,
	        nullptr,
	        nullptr,
	        { },
	        true } },
	    { { "strafe_sync",
	        "screens/hud/strafe_sync.rml",
	        "Strafe sync",
	        margin_x,
	        0.12f,
	        false,
	        anchor_t::left,
	        run_layouts,
	        sync_options.m_options,
	        sync_options.m_count,
	        nullptr,
	        nullptr,
	        { },
	        true } },
	    // on in every layout, but held hidden outside coop: under the status chips.
	    { { Hud::connection_id, "screens/hud/coop_connection.rml", "Coop connection", -margin_x, 0.11f, true,
	        anchor_t::top_right, 0, connection_options.m_options, connection_options.m_count } },
	};
	static_assert( sizeof( built_in ) / sizeof( built_in[ 0 ] ) == Hud::element_count, "one view per element" );
	static_assert( connection_element + 1 == Hud::element_count,
	               "the readouts, the performance overlay, the movement stats, then the coop connection come last" );
}
