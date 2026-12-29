#pragma once

#include "game_state.h"
#include "stamp_format.h"
#include "stamp_messages.h"
#include "timing_meters.h"

#include <cstddef>
#include <cstdint>

// the timing messages of a demo (0x40 to 0x4f): what the client measured of the game's speed, its frames and its
// pauses, built and read back. docs/verification.md, "Timing", says what each means.
namespace p2sr::demos::stamp {
	// a frame the engine counted as another length than it had, in seconds.
	struct clamped_frame_t {
		std::int32_t m_tick;
		float        m_passed;
		float        m_counted;
	};

	// the most of them one message holds.
	inline constexpr std::size_t max_clamped{ 160 };

	// frames in the order they came, all of them paused or none.
	MessageWriter clamped_frames( bool paused, const clamped_frame_t* frames, std::size_t count ) noexcept;

	// what decides how long a frame is and what it counts as, apart from the rows and the console's variables.
	struct frame_setup_t {
		bool  m_cap_known{ };
		float m_cap{ };         // fps_max, as the engine has it now
		bool  m_cap_lifted{ };  // load_uncap holds it at 0
		bool  m_limits_known{ };
		bool  m_floor{ };   // the engine counts a frame as 1 ms at least
		float m_step{ };    // the seconds the client makes every frame count, 0 for its own
		float m_pacing{ };  // the seconds p2sr_pacing_test forces between two frames, 0 for none

		bool operator==( const frame_setup_t& other ) const noexcept;
	};

	MessageWriter frame_setup( const frame_setup_t& setup ) noexcept;

	// the first frame of a level that is played, not loaded.
	struct first_frame_t {
		std::int32_t  m_tick{ };
		float         m_real{ };  // the seconds since the frame before it, on the client's clock
		bool          m_known{ };
		float         m_passed{ };   // the engine's own, before its limits
		float         m_counted{ };  // and after them
		frame_setup_t m_setup{ };    // what it was counted under
	};

	MessageWriter first_frame( const first_frame_t& frame ) noexcept;

	// a stretch of play that wasn't at normal speed.
	MessageWriter speed_departure( const speed_departure_t& departure, float interval ) noexcept;

	// what a file measured of its play. server: the ticks are the server's, else a guest's own.
	MessageWriter measured_speed( const SpeedMeter& meter, float interval, bool server ) noexcept;

	// goes_on: the pause was still on at the file's end.
	MessageWriter pause_part( const pause_part_t& part, bool goes_on ) noexcept;

	// one of these messages, after its type byte, as an entry. false for another type, or one that doesn't read.
	bool timing_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry );
}
