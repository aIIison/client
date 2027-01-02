#pragma once

#include "board.h"
#include "component.h"
#include "config.h"
#include "http.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace p2sr {
	class Store;

	// what the leaderboard can be asked for.
	enum class board_request_t : std::uint8_t {
		sp_board,
		coop_board,
		demo,
		scores,     // the player's PB on every map
		standing,   // the player's points and places
		peak,       // the most points the player ever had
		changelog,  // the player's runs on one map
		segments,   // a run's mtrigger segments
	};

	// how an answer came about. never an error dialog: the UI shows a quiet "offline" or "cached" note from
	// this.
	enum class board_status_t : std::uint8_t {
		ok,            // fresh from the network, or from a cache that was still fresh
		stale,         // the network failed; this is the last cached answer
		offline,       // the network failed and nothing is cached
		bad_response,  // the board's answer isn't what we expect, or its demo can't be saved
		cancelled,     // cancel( ) was called first
	};

	using board_request_id_t = std::uint32_t;
	inline constexpr board_request_id_t invalid_board_request{ 0 };

	// one finished request, handed to the game thread by take_result. only the members matching m_request are
	// filled.
	struct board_result_t {
		board_request_id_t                        m_id{ };
		board_request_t                           m_request{ };
		board_status_t                            m_status{ };
		leaderboard::source_t                     m_source{ };
		std::int64_t                              m_fetched_at{ };  // unix seconds of the answer used; 0 for none
		bool                                      m_kept{ };        // from the cache, without asking the boards
		std::string                               m_key;            // what was asked: the map, profile or demo id
		std::vector< leaderboard::board_entry_t > m_entries;
		std::string                               m_demo_path;  // demo: the cached .dem, UTF-8
		std::vector< leaderboard::score_t >       m_scores;
		leaderboard::standing_t                   m_standing{ };  // peak: only its m_peak
		std::vector< leaderboard::change_t >      m_changes;
		std::vector< leaderboard::segment_t >     m_segments;
	};

	// reads the challenge mode boards: the new boards first, the old ones as a fallback for single player boards and
	// demos. every network and disk access runs on one worker thread; the game thread only queues requests and picks up
	// results. answers are cached in the store with a time-to-live.
	class Leaderboard : public SelfAdding< Leaderboard, Component > {
	public:
		// performs one request; tests replace it to answer from fixtures.
		using transport_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

		// os::http_get as a transport: what sends the requests until a test sets its own.
		static os::http_response_t system_transport( void* context, const os::http_request_t& request );

		// the current time in unix seconds; tests replace it.
		using clock_fn_t = std::int64_t ( * )( void* context );

		// the boards aren't asked for the same thing again within this many seconds of the last try, whoever asks and
		// however that try ended: the request waits in the queue. so a mistake here that asks over and over reaches
		// them once in a while, not many times a second.
		static constexpr std::int64_t ask_again_after{ 5 };

		// how long a cached answer is used without asking the boards, in seconds.
		static constexpr std::int64_t board_ttl{ 5 * 60 };  // a map's board
		static constexpr std::int64_t profile_ttl{ 10 * 60 };

		// a run's segments never change, but a run's demo may be read by the boards after it was asked for.
		static constexpr std::int64_t segments_ttl{ 60 * 60 };

		static constexpr const char* default_base_url{ "https://preview.portal2.sr" };
		static constexpr const char* old_base_url{ "https://board.portal2.sr" };

		Leaderboard( );
		~Leaderboard( ) override;

		// in the client: without the player's folder or a thread there are no boards.
		void install( ) override;

		// add the settings, prepare <user data>/cache/demos and start the worker. store may be closed; answers
		// are then just not cached. false without a user data folder or when the worker can't start.
		bool install( Config& config, Store& store, const char* user_data );
		void remove( ) override;

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the player's page on the boards' website; empty for an id that isn't valid.
		std::string profile_page( const char* profile ) const;

		// the boards' address in the settings, or the usual one.
		std::string base_url( ) const;

		// for tests, before install.
		void set_transport( transport_fn_t transport, void* context ) noexcept;
		void set_clock( clock_fn_t clock, void* context ) noexcept;

		// the time in unix seconds, by that clock.
		std::int64_t now( ) const;

		// queue a request; invalid_board_request when not installed or the id isn't valid. maps and profiles
		// are the board's ids (digits).
		board_request_id_t request_sp_board( const char* map );
		board_request_id_t request_coop_board( const char* map );

		// a map's board from the cache only, however old: never a request. it answers as sp_board or
		// coop_board, stale once past board_ttl and offline when nothing is cached. for screens that show a
		// time before anyone asked for the boards (the main menu at start-up).
		board_request_id_t request_cached_board( const char* map, bool coop );

		// the player's PB on every map, their points and places, the most points they ever had, and their runs on
		// one map; all stay fresh for profile_ttl.
		board_request_id_t request_scores( const char* profile );
		board_request_id_t request_standing( const char* profile );
		board_request_id_t request_peak( const char* profile );
		board_request_id_t request_changelog( const char* profile, const char* map );

		// a run's mtrigger segments, by its changelog id on the new boards; fresh for segments_ttl. an empty
		// answer means the boards have none. one that came since then (unix seconds) is fresh however old it is.
		board_request_id_t request_segments( std::int64_t changelog_id, std::int64_t since = 0 );

		// download a run's demo into the demo cache (or find it there). from the new boards demo_id is the
		// run's demo id; from the old boards it is the changelog id.
		board_request_id_t request_demo( std::int64_t demo_id, leaderboard::source_t source );

		// work of another feature that goes online (the update check) runs on this worker too, between board requests,
		// so the client has one network thread. task gets context and a flag that is set when the worker stops; it
		// should give up soon after. it hands back no result: the task publishes its own. false when not installed.
		using task_fn_t = void ( * )( void* context, const std::atomic_bool& cancel );
		bool run_task( task_fn_t task, void* context );

		// drop a queued request or stop the running one; it finishes as cancelled.
		void cancel( board_request_id_t request );

		// call it when the player presses a button that asks for something: what is asked for next goes out at once, and
		// so does what the waiting requests want (ask_again_after).
		void forget_tries( );

		// the next finished request, oldest first. game thread; never waits: false when nothing is ready, or
		// the worker happens to hold the queue.
		bool take_result( board_result_t& result );

		// the running demo download, for a progress bar: bytes so far and the size the server announced (0 when
		// unknown).
		void download_progress( std::uint64_t& received, std::uint64_t& total ) const noexcept;

		// whether the last network request reached the board.
		bool online( ) const noexcept {
			return m_online.load( std::memory_order_relaxed );
		}

		// the user data subfolder demos are cached in.
		const std::string& demo_folder( ) const noexcept {
			return m_demo_folder;
		}

	private:
		struct job_t {
			board_request_id_t    m_id;
			board_request_t       m_request;
			std::string           m_key;
			std::string           m_base_url;
			bool                  m_old_fallback;
			std::uint64_t         m_demo_cache_limit;
			leaderboard::source_t m_source;
			bool                  m_cache_only;
			std::int64_t          m_since;  // a cached answer from then on is fresh; 0: as long as its time to live
			task_fn_t             m_task;   // run_task: runs instead of a board request
			void*                 m_task_context;
			bool                  m_waits;  // the same thing was tried a moment ago
		};

		// the last time a job asked the boards for something.
		struct try_t {
			board_request_t       m_request;
			std::string           m_key;
			leaderboard::source_t m_source;
			std::int64_t          m_ended_at;  // unix seconds
			board_request_id_t    m_id;        // the job's
		};

		// a validator from an earlier answer, for conditional requests.
		struct validator_t {
			std::string m_key;
			std::string m_etag;
			std::string m_last_modified;
		};

		// what a request asks a board, and where its answer is cached.
		struct query_t {
			std::string           m_cache_key;
			std::string           m_url;
			std::int64_t          m_ttl{ };
			leaderboard::source_t m_source{ };
		};

		// the cached answer to a query, however old.
		struct cached_t {
			bool         m_found{ };
			std::string  m_body;
			std::int64_t m_fetched_at{ };
		};

		void add_settings( Config& config );

		// -- the game thread --

		// a job with the settings as they are now, for the new boards.
		job_t new_job( board_request_t request, std::string key ) const;

		// hands the worker a job; invalid_board_request when not installed.
		board_request_id_t add_job( job_t job );
		board_request_id_t queue( board_request_t request, std::string key );

		// a job the worker hasn't started finishes as cancelled; false when it isn't in the queue. call it with m_mutex
		// locked.
		bool drop_job( board_request_id_t request );

		// -- the worker --

		void run( );

		// waits for the next job; false when the worker has to stop.
		bool next_job( job_t& job );

		// the first job that doesn't have to wait; m_jobs.end( ) for none. call it with m_mutex locked.
		std::deque< job_t >::iterator due_job( );

		// whether another job asked the boards for what this one wants less than ask_again_after ago. call it with
		// m_mutex locked; may_ask locks it.
		bool        too_soon( const job_t& job ) const;
		bool        may_ask( const job_t& job );
		static bool same_thing( const try_t& known, const job_t& job ) noexcept;

		// this job just asked the boards.
		void remember_try( const job_t& job );

		// process, fetch and download are false when it is too soon to ask the boards: the job goes back to the queue.
		bool process( const job_t& job, board_result_t& result );

		// answers a query from the cache while it is fresh, else from the board.
		bool fetch( const job_t& job, const query_t& query, board_result_t& result );

		// leaderboard_demos.cpp: a demo into the cache, or found there; download_file fetches one file, and
		// delete_half_demos removes those of a client that was closed in the middle of one.
		bool           download( const job_t& job, board_result_t& result );
		board_status_t download_file( const std::string& url, const std::string& path );
		void           delete_half_demos( );

		query_t new_boards_query( const job_t& job ) const;
		void    fetch_old_board( const job_t& job, board_result_t& result );
		void    ask( const query_t& query, const cached_t& cached, std::int64_t current, board_result_t& result );
		bool    use_stale( const query_t& query, const cached_t& cached, board_result_t& result ) const;
		bool    parse( leaderboard::source_t source, const std::string& body, board_result_t& result ) const;

		// did the board answer at all?
		static bool answered( const os::http_response_t& response ) noexcept;

		validator_t* validator( const std::string& key );
		void         remember_validator( const std::string& key, const os::http_response_t& response );

		Config* m_config{ };
		Store*  m_store{ };
		bool    m_installed{ };

		setting_id_t m_base_url_setting{ invalid_setting };
		setting_id_t m_fallback_setting{ invalid_setting };
		setting_id_t m_cache_limit_setting{ invalid_setting };

		transport_fn_t m_transport{ };
		void*          m_transport_context{ };
		clock_fn_t     m_clock{ };
		void*          m_clock_context{ };

		std::string m_demo_folder;

		// m_mutex guards the queue and the results; the worker never holds it while it does network or disk
		// work.
		std::mutex                   m_mutex;
		std::condition_variable      m_wake;
		std::deque< job_t >          m_jobs;
		std::deque< board_result_t > m_results;
		bool                         m_stop{ };
		board_request_id_t           m_next_id{ 1 };
		std::thread                  m_worker;

		// under m_mutex too: the last try for each thing, from the last ask_again_after seconds, and the first request
		// after the last forget_tries.
		std::vector< try_t > m_tries;
		board_request_id_t   m_first_since_press{ };

		// the job the worker is on, so cancel( ) can reach it.
		std::atomic< board_request_id_t > m_current{ invalid_board_request };
		std::atomic_bool                  m_cancel_current{ };
		std::atomic_bool                  m_online{ true };
		std::atomic< std::uint64_t >      m_download_received{ };
		std::atomic< std::uint64_t >      m_download_total{ };

		// worker thread only.
		std::vector< validator_t > m_validators;
	};
}
