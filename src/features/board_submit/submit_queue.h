#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the runs on their way to the boards, and the file that keeps them across a restart.
namespace p2sr::board_submit {
	// what became of a run.
	enum class run_state_t : std::uint8_t {
		queued,     // waiting to be sent, or to be tried again
		submitted,  // the boards took it
		not_pb,     // the boards have a time as fast or faster
		rejected,   // the boards refused it
		failed,     // it couldn't be sent: the boards stayed out of reach, or its demo is gone
		count
	};

	// its name in the file and the log: "submitted".
	const char* state_name( run_state_t state ) noexcept;

	struct queued_run_t {
		std::uint64_t m_id{ };
		run_state_t   m_state{ run_state_t::queued };

		// the run.
		std::string  m_map;     // the map file, "sp_a1_intro3"
		std::string  m_map_id;  // the boards' id, "62761"
		std::int32_t m_ticks{ };
		std::int64_t m_score{ };  // centiseconds, as the boards keep it
		std::string  m_demo;      // the demo's path, UTF-8
		std::string  m_profile;   // whose it is on the boards: it never goes under another account

		// the attempt whose demo it waits for; 0 once it has it. it isn't in the queue before, nor in the file.
		std::uint32_t m_attempt{ };

		// its tries.
		std::uint32_t m_tries{ };     // the ones that failed
		std::int64_t  m_next_try{ };  // unix seconds
		std::string   m_note;         // why it ended as it did, for the log
	};

	// a run is tried this many times before it fails.
	inline constexpr std::uint32_t max_tries{ 8 };

	// the finished runs kept for the PB history; the oldest go first.
	inline constexpr std::size_t max_kept{ 64 };

	// the seconds until the next try after this many failed ones: 30, then twice as long each time, an hour at most.
	std::int64_t retry_delay( std::uint32_t tries ) noexcept;

	std::string write_queue( const std::vector< queued_run_t >& runs );

	// false, with runs empty, for text that isn't a queue. a run that misses something it needs is left out.
	bool read_queue( const std::string& text, std::vector< queued_run_t >& runs );

	// drops the oldest finished runs past max_kept; those still to be sent stay.
	void trim_queue( std::vector< queued_run_t >& runs );
}
