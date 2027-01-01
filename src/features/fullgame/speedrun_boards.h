#pragma once

#include "http.h"
#include "speedrun_board.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// reads speedrun.com's fullgame boards for the client's fullgame categories.
namespace p2sr::speedrun {
	enum class request_t : std::uint8_t {
		board,           // a fullgame category's board
		run,             // one run by id
		personal_bests,  // a player's best run of each category
	};

	// how an answer came about. never an error dialog: the UI shows a quiet "offline" or "cached" note from
	// this, as the challenge mode boards do.
	enum class status_t : std::uint8_t {
		ok,            // fresh from speedrun.com, or from a cache still fresh
		stale,         // speedrun.com couldn't be asked; this is the last cached answer
		offline,       // it couldn't be asked and nothing is cached
		not_found,     // it doesn't know the run or the player
		bad_response,  // it answered something that isn't a board or a run
		cancelled,     // the client was removed first
	};

	using request_id_t = std::uint32_t;
	inline constexpr request_id_t invalid_request{ 0 };

	// one finished request, handed to the game thread by take_result.
	struct result_t {
		request_id_t         m_id{ };
		request_t            m_request{ };
		status_t             m_status{ };
		std::string          m_key;            // the client category or the run id asked for
		std::int64_t         m_fetched_at{ };  // unix seconds of the answer used; 0 for none
		std::vector< run_t > m_runs;           // board: by place
		run_t                m_run;            // run

		std::vector< personal_best_t > m_bests;  // personal_bests
	};

	// one worker thread does every request and cache read; the game thread only queues and picks up results, and never
	// waits. answers are cached in <user data>/cache/speedrun/.
	class Boards {
	public:
		// performs one request; tests replace it.
		using transport_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

		// the current time in unix seconds; tests replace it.
		using clock_fn_t = std::int64_t ( * )( void* context );

		// how long an answer stays fresh: the API's own max-age.
		static constexpr std::int64_t ttl{ 5 * 60 };

		// how long nothing is asked after a 420 (100 requests a minute per IP).
		static constexpr std::int64_t backoff{ 60 };

		// how many requests may go right after each other. with one a second after them, no minute has more than 64.
		static constexpr int burst{ 4 };

		~Boards( );
		Boards( )                          = default;
		Boards( const Boards& )            = delete;
		Boards& operator=( const Boards& ) = delete;

		// prepare <user data>/cache/speedrun and start the worker. false without a user data folder or when the
		// worker can't start.
		bool install( const char* user_data );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// for tests, before install.
		void set_transport( transport_fn_t transport, void* context ) noexcept;
		void set_clock( clock_fn_t clock, void* context ) noexcept;
		void set_min_interval( std::chrono::milliseconds interval ) noexcept {
			m_min_interval = interval;
		}

		// queue a request; invalid_request when not installed, for a category with no speedrun.com board
		// (board_key), a bad run id or a bad name.
		request_id_t board( const char* client_category );
		request_id_t run( const char* run_id );
		request_id_t personal_bests( const char* user_name );

		// the next finished request, oldest first. game thread; never waits: false when nothing is ready, or
		// the worker happens to hold the queue.
		bool take_result( result_t& result );

		// whether the last request reached speedrun.com.
		bool online( ) const noexcept {
			return m_online.load( std::memory_order_relaxed );
		}

	private:
		struct job_t {
			request_id_t m_id;
			request_t    m_request;
			std::string  m_key;
		};

		// the cached answer to a job, however old.
		struct cached_t {
			std::string  m_path;
			bool         m_found{ };
			std::string  m_body;
			std::int64_t m_fetched_at{ };
		};

		request_id_t queue( request_t request, const char* key );

		// -- the worker --

		void work( );

		static std::string request_url( const job_t& job );

		// answers a job from the cache while it is fresh, else from speedrun.com.
		result_t process( const job_t& job );
		void     ask( const job_t& job, const cached_t& cached, result_t& result );

		// the cache, however old, when speedrun.com can't be asked; without, the status when there is none.
		void fall_back( const cached_t& cached, status_t without, result_t& result ) const;

		// waits until the next request may go; false when the client is removed meanwhile.
		bool wait_turn( );

		std::string  cache_path( const job_t& job ) const;
		bool         parse( request_t request, const std::string& body, result_t& result ) const;
		std::int64_t now( ) const;

		bool        m_installed{ };
		std::string m_cache_folder;

		transport_fn_t m_transport{ };
		void*          m_transport_context{ };
		clock_fn_t     m_clock{ };
		void*          m_clock_context{ };

		// how far apart the requests are once a burst is used up. each interval without one gives one of the burst back.
		std::chrono::milliseconds m_min_interval{ 1000 };

		// m_mutex guards the queue and the results; the worker never holds it while it does network or disk
		// work.
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		std::deque< job_t >     m_jobs;
		std::deque< result_t >  m_results;
		bool                    m_stop{ };
		request_id_t            m_next_id{ 1 };
		std::thread             m_worker;

		std::atomic_bool m_cancel{ };
		std::atomic_bool m_online{ true };

		// worker thread only.
		std::chrono::steady_clock::time_point m_next_turn{ };    // an interval after the last one's; a burst goes ahead of it
		std::int64_t                          m_quiet_until{ };  // unix seconds; no request before it
	};
}
