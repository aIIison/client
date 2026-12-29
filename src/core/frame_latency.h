#pragma once

#include <cstdint>

// one frame's latency, as the frame metrics and the GPU timings hand it to the HUD.
namespace p2sr {
	// what a frame's latency was measured to: from its last input read to its present returning or to the driver
	// showing it (the frame trace's input to present and input to display), or from its start to the GPU finishing it
	// (NVIDIA's latency timings, Reflex).
	enum class latency_kind_t : std::uint8_t {
		to_present,
		to_screen,
		render,
	};

	// one frame's latency, in milliseconds, as the live readers (the HUD's latency readouts) get it from the one source
	// behind p2sr_trace and p2sr_latency_timings.
	struct latency_reading_t {
		float          m_ms;
		latency_kind_t m_kind;
	};
}
