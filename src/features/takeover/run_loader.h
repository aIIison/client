#pragma once

#include "recorded_partner/run_demo.h"
#include "run_points.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// reads the run a player takes over from: its demo, and the points in it. read_run( ) takes a while and reads files,
// so the game thread leaves it to a RunLoader.
namespace p2sr::takeover {
	// the split-screen player whose run it is, and whether the takeover plays the other robot too: in Solo Co-op
	// without a recorded partner.
	struct robots_t {
		std::int32_t m_slot{ };
		bool         m_both{ };
	};

	// the demos to read, and what says where the run's splits are.
	struct run_file_t {
		recorded_partner::run_files_t m_files;
		robots_t                      m_robots;
		std::string                   m_map;
		std::string                   m_user_data;  // holds the split triggers
	};

	struct loaded_run_t {
		recorded_partner::replay_demo_t m_demo{ };
		recorded_partner::replay_demo_t m_other{ };  // the other robot's half, when both are played
		std::vector< run_point_t >      m_points;
	};

	// null, or why the run can't be played, in the player's words.
	const char* read_run( const run_file_t& file, loaded_run_t& run );

	// one run at a time, on a thread of its own. game thread only.
	class RunLoader {
	public:
		RunLoader( ) = default;
		~RunLoader( );
		RunLoader( const RunLoader& )            = delete;
		RunLoader& operator=( const RunLoader& ) = delete;

		// false while the last one is still being read or wasn't taken.
		bool start( run_file_t file );

		bool busy( ) const noexcept {
			return m_thread.joinable( );
		}

		bool done( ) const noexcept {
			return m_done.load( std::memory_order_acquire );
		}

		// once done: the run, and read_run's answer.
		const char* take( loaded_run_t& run );

	private:
		void work( );

		std::thread         m_thread;
		std::atomic< bool > m_done{ };

		// the thread's own until it is done.
		run_file_t   m_file;
		loaded_run_t m_run;
		const char*  m_problem{ };
	};
}
