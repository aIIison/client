#pragma once

#include "http.h"
#include "robot.h"
#include "run_links.h"
#include "speedrun/speedrun_board.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

// a speedrun.com run's demos (#1421, docs/recorded-partner-plan.md, FB2):
// found in the run's comment, downloaded into <user data>/run_demos/<run
// id>/, unpacked from .zip archives and sorted by map, order and robot,
// read from the demos themselves. only .dem files are kept: nothing else
// in a download is written, opened or run, and nothing is written outside
// the run's folder.
namespace p2sr::run_demos {
	// the biggest single download: a whole coop run zipped is about 35 MB;
	// the archive is read in memory, in a 32-bit game.
	inline constexpr std::uint64_t default_max_download{ 256ull * 1024 * 1024 };

	// performs one request; tests replace it.
	using transport_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

	struct options_t {
		const char*             m_user_data{ };   // the user data folder, UTF-8
		const char*             m_user_agent{ };  // P2SR-Client/<version>
		transport_fn_t          m_transport{ };   // null: os::http_get
		void*                   m_transport_context{ };
		const std::atomic_bool* m_cancel{ };  // set from any thread to stop
		// the running download: bytes so far and the size the server
		// announced (0 when unknown); for a Drive folder, its files done
		// and its file count. false cancels.
		os::http_progress_fn_t m_progress{ };
		void*                  m_progress_context{ };
		std::uint64_t          m_max_download{ default_max_download };
	};

	// one demo kept, in the run's order.
	struct demo_t {
		std::string m_path;  // UTF-8
		std::string m_name;  // its file name in the run's folder
		std::string m_map;   // from its header
		robot_t     m_robot{ robot_t::none };
	};

	// what couldn't be fetched, in the player's words.
	struct problem_t {
		std::string m_link;
		std::string m_reason;
	};

	enum class status_t : std::uint8_t {
		ok,         // demos, and no problems
		partial,    // demos, and some links that couldn't be fetched
		none,       // no demos: the problems say why
		cancelled,  // the cancel flag or the progress callback stopped it
	};

	struct result_t {
		status_t                 m_status{ status_t::none };
		std::string              m_folder;  // <user data>/run_demos/<run id>, UTF-8
		std::vector< demo_t >    m_demos;
		std::vector< problem_t > m_problems;
	};

	// <user data>/run_demos/<run id>; empty for a run id that isn't one.
	std::string run_folder( const char* user_data, const std::string& run_id );

	// fetches run's demos into its folder, replacing what an earlier fetch
	// left there. blocking: a worker thread's, never the game thread's.
	// false only when it couldn't start (no user data folder, a bad run id,
	// a folder it can't make); the result says the rest.
	bool fetch( const speedrun::run_t& run, const options_t& options, result_t& result );

	// sorts demos into the run's order: a recording's numbered sequence
	// (sar_autorecord's x, x_2 ... x_10, the client's 01_map, 02_map) by its
	// numbers, hub visits and all; the sequences, and demos named neither
	// way, by where their (first) map is in the game; blue before orange.
	void sort_demos( std::vector< demo_t >& demos );
}
