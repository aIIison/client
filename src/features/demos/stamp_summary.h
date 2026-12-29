#pragma once

#include "callback.h"
#include "stamp_format.h"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

// a demo's verification data in words: the lines p2sr_demo_verify prints (print_report), and the short summary
// the Demos screen's card shows (summarize), read on a worker so picking a demo never waits on its file.
namespace p2sr::demos {
	enum class stamp_verdict_t : std::int32_t {
		unread,    // not read yet, or not a demo
		none,      // no plugin data: recorded without the client, or by an older one
		valid,     // follows the Plugin Demo Data format
		modified,  // breaks it: changed after it was recorded, or written wrong
	};

	// what the card shows, one line each.
	struct stamp_summary_t {
		std::int32_t m_verdict;        // stamp_verdict_t
		char         m_plugins[ 64 ];  // the loaded-plugin record and the format
		char         m_client[ 96 ];
		char         m_settings[ 64 ];
		char         m_files[ 48 ];
		char         m_timer[ 96 ];
		std::int32_t m_signed;  // stamp::signed_t + 1; 0 not read yet
		char         m_signature[ 48 ];
		char         m_history[ 24 ];  // whether the client's messages are all there
	};

	// the summary of a read report; interval for the run's time.
	void summarize( const stamp::report_t& report, stamp_summary_t& summary, float interval_per_tick );

	// what the summary says of a signature: "Missing", "Development build", "Valid (release build)" or "Invalid
	// (edited after signing)".
	const char* signature_text( stamp::signed_t signed_state ) noexcept;

	// whether the demo has every message the client had for it: "complete, ...", "INCOMPLETE, ..." or "NOT CONFIRMED, ...".
	const char* history_text( const stamp::report_t& report ) noexcept;

	// every line p2sr_demo_verify prints: the signature, every way the demo breaks the format, the signed libraries
	// and records, the client, the snapshot, the changes, the game files, the timer and other plugins' data.
	void print_report( const stamp::report_t& report, print_fn_t print, void* context );

	// reads one demo's stamps at a time on its own thread; the newest request wins.
	class StampReader {
	public:
		StampReader( ) = default;
		~StampReader( );
		StampReader( const StampReader& )            = delete;
		StampReader& operator=( const StampReader& ) = delete;

		// path empty: forget the last request.
		void request( const std::string& path );

		// true once with the summary of the last request. called on the game thread.
		bool poll( stamp_summary_t& summary );

	private:
		void worker( );

		std::thread             m_thread;
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		bool                    m_stop{ };

		// the requests, counted.
		std::string   m_path;  // waiting to be read
		std::uint64_t m_requested{ };
		std::uint64_t m_done{ };

		// the last one's summary, until it is polled.
		stamp_summary_t m_result{ };
		bool            m_fresh{ };
	};
}
