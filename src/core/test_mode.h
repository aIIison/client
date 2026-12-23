#pragma once

#include "events.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// -p2sr_test <script>: runs a scripted check inside the game, writes the result to the client log, then quits.
// scripts/game_test.ps1 starts the game with it and reads the result (docs/testing.md).
//
// a script is a .cfg file: console commands run as they are, and these lines control the test:
//
//   p2sr_wait <frames>                       let that many frames pass
//   p2sr_wait_seconds <seconds>              let that much time pass (an uncapped game's
//                                            frames don't keep time)
//   p2sr_wait_event <event> [seconds]        wait for an event (events.h names) that fired after the
//                                            last command; fail after seconds (60)
//   p2sr_expect_state <field> <value>        check the game state: map, challenge_mode, loading,
//                                            demo_playback, coop_role (none, host, guest) or
//                                            partner (1 when the coop partner's player is seen)
//   p2sr_pass                                end with PASS
//   p2sr_fail <message>                      end with FAIL
//
// reaching the end of the script passes. everything runs on the game thread from the frame event, so commands run
// where the console would run them.
namespace p2sr {
	enum class test_step_kind_t : std::uint8_t {
		command,
		wait_frames,
		wait_seconds,
		wait_event,
		expect_state,
		pass,
		fail,
	};

	struct test_step_t {
		test_step_kind_t m_kind;
		std::string      m_text;        // the command, the message, the event or the state field
		std::string      m_value;       // expect_state: the expected value
		std::int32_t     m_number{ };   // frames to wait, or the event
		float            m_seconds{ };  // how long to wait; wait_event: the time limit
		std::size_t      m_line{ };     // the script line, for messages
	};

	// false with a message (and its line) for a control line it can't read.
	bool parse_test_script( const std::string& text, std::vector< test_step_t >& steps, std::string& error );

	class TestMode {
	public:
		using log_fn_t     = void ( * )( const char* line );
		using command_fn_t = bool ( * )( const char* command );

		// the whole run's time limit.
		static constexpr float default_timeout_seconds{ 300.0f };

		TestMode( ) = default;
		~TestMode( );
		TestMode( const TestMode& )            = delete;
		TestMode& operator=( const TestMode& ) = delete;

		// reads the script and listens to the events; false (logged) when the script can't be read. run_command runs a
		// console command on the game thread; false when the engine isn't there.
		bool install( Events& events, const char* script_path, log_fn_t log, command_fn_t run_command );
		bool install_text( Events& events, const std::string& text, log_fn_t log, command_fn_t run_command );
		void remove( );

		bool finished( ) const noexcept {
			return m_finished;
		}

		bool passed( ) const noexcept {
			return m_passed;
		}

		// one frame of work; the frame event calls it.
		void step( const game_state_t& state );

	private:
		using time_point_t = std::chrono::steady_clock::time_point;

		// -- the events --

		// false when a listener couldn't be added.
		bool listen( );

		// counts each of these events as it fires (m_fired); false when a listener couldn't be added.
		template < typename... event_payloads_t >
		bool count_events( );
		template < typename event_payload_t >
		void count_event( const event_payload_t& event );
		void frame( const frame_event_t& event );

		// -- the steps: true when the next one can run on the same frame --

		bool run_step( const test_step_t& step, const game_state_t& state, time_point_t now );
		void run_command( const test_step_t& step );
		bool wait_frames( const test_step_t& step );
		bool wait_seconds( const test_step_t& step, time_point_t now );
		bool wait_event( const test_step_t& step, time_point_t now );
		bool expect_state( const test_step_t& step, const game_state_t& state );

		// a step that waits starts its clock on its first frame.
		void start_waiting( time_point_t now );
		void next_step( );

		void say( const std::string& line ) const;
		void finish( bool passed, const std::string& message );

		// what the test works with.
		Events*      m_events{ };
		log_fn_t     m_log{ };
		command_fn_t m_run_command{ };

		// where the script is.
		std::vector< test_step_t > m_steps;
		std::size_t                m_next{ };
		std::int32_t               m_frames_left{ };
		bool                       m_waiting{ };
		time_point_t               m_started{ };
		time_point_t               m_step_started{ };

		// how often each event fired, and how many of those the script has used up: a wait takes one firing since the
		// last command ran, even one that came in the same frame as the step before it finished.
		std::array< std::uint32_t, event_count > m_fired{ };
		std::array< std::uint32_t, event_count > m_used{ };

		// how it ended.
		bool m_finished{ };
		bool m_passed{ };
	};
}
