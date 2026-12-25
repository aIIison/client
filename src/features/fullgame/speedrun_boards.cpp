#include "speedrun_boards.h"

#include "clock.h"
#include "files.h"
#include "http_body.h"
#include "text.h"
#include "version.h"

#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::speedrun {
	namespace {
		namespace fs = std::filesystem;

		// the largest answer accepted; a board of 100 runs is about 300 KB.
		constexpr std::size_t max_body{ 8 * 1024 * 1024 };

		// speedrun.com's answer when a client asks too often.
		constexpr std::int32_t too_many_requests{ 420 };
		constexpr std::int32_t unknown_page{ 404 };

		os::http_response_t system_transport( void*, const os::http_request_t& request ) {
			return os::http_get( request );
		}

		std::int64_t system_clock( void* ) {
			return unix_time( );
		}

		// the room for the first line of a cache file.
		constexpr std::size_t max_first_line{ 32 };

		// a cache file is the unix time it was fetched on its first line, then the answer as it came.
		bool read_cache( const std::string& path, std::string& body, std::int64_t& fetched_at ) {
			std::string text;

			if( !read_file( path, text, max_body + max_first_line ) )
				return false;

			const std::size_t line = text.find( '\n' );
			if( line == std::string::npos || line == 0 )
				return false;

			fetched_at = std::strtoll( text.c_str( ), nullptr, 10 );
			body       = text.substr( line + 1 );

			return fetched_at > 0;
		}

		void write_cache( const std::string& path, const std::string& body, std::int64_t fetched_at ) {
			write_file( path, std::to_string( fetched_at ) + "\n" + body );
		}
	}

	Boards::~Boards( ) {
		remove( );
	}

	bool Boards::install( const char* user_data ) {
		if( m_installed )
			return true;

		if( !user_data || !user_data[ 0 ] )
			return false;

		// the real network and clock, unless a test set its own.
		if( !m_transport )
			m_transport = system_transport;

		if( !m_clock )
			m_clock = system_clock;

		// where the answers are kept; without the folder nothing is cached.
		std::error_code error;
		const fs::path  folder = fs::u8path( user_data ) / "cache" / "speedrun";
		fs::create_directories( folder, error );

		m_cache_folder = folder.generic_u8string( );

		// the worker.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = false;
		}

		m_cancel.store( false, std::memory_order_relaxed );

		try {
			m_worker = std::thread{ &Boards::work, this };
		} catch( ... ) {
			return false;
		}

		m_installed = true;

		return true;
	}

	void Boards::remove( ) {
		if( !m_installed )
			return;

		// no more jobs.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
			m_jobs.clear( );
		}

		// the request going stops too.
		m_cancel.store( true, std::memory_order_relaxed );
		m_wake.notify_all( );
		m_worker.join( );

		m_results.clear( );
		m_installed = false;
	}

	void Boards::set_transport( transport_fn_t transport, void* context ) noexcept {
		m_transport         = transport;
		m_transport_context = context;
	}

	void Boards::set_clock( clock_fn_t clock, void* context ) noexcept {
		m_clock         = clock;
		m_clock_context = context;
	}

	request_id_t Boards::board( const char* client_category, std::int32_t top ) {
		if( !board_key( client_category ) || top <= 0 )
			return invalid_request;

		return queue( request_t::board, client_category, top );
	}

	request_id_t Boards::run( const char* run_id ) {
		if( !valid_id( run_id ) )
			return invalid_request;

		return queue( request_t::run, run_id, 0 );
	}

	request_id_t Boards::personal_bests( const char* user_name ) {
		if( !valid_user_name( user_name ) )
			return invalid_request;

		return queue( request_t::personal_bests, user_name, 0 );
	}

	request_id_t Boards::queue( request_t request, const char* key, std::int32_t top ) {
		if( !m_installed )
			return invalid_request;

		// what is asked.
		job_t job{ };
		job.m_request = request;
		job.m_key     = key;
		job.m_top     = top;

		{
			const std::lock_guard lock{ m_mutex };
			job.m_id = m_next_id++;

			// the ids go round, past the one that means none.
			if( m_next_id == invalid_request )
				m_next_id = 1;

			m_jobs.push_back( job );
		}

		m_wake.notify_one( );

		return job.m_id;
	}

	bool Boards::take_result( result_t& result ) {
		const std::unique_lock lock{ m_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) || m_results.empty( ) )
			return false;

		result = std::move( m_results.front( ) );
		m_results.pop_front( );

		return true;
	}

	std::int64_t Boards::now( ) const {
		return m_clock( m_clock_context );
	}

	// -- the worker --

	void Boards::work( ) {
		for( ;; ) {
			// the next request, once there is one.
			job_t job;

			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || !m_jobs.empty( ); } );

				if( m_stop )
					return;

				job = std::move( m_jobs.front( ) );
				m_jobs.pop_front( );
			}

			result_t result = process( job );

			// the game thread picks it up from here.
			const std::lock_guard lock{ m_mutex };

			if( m_stop )
				return;

			m_results.push_back( std::move( result ) );
		}
	}

	bool Boards::wait_turn( ) {
		// the first request needn't wait.
		if( m_asked ) {
			const auto       next = m_last_request + m_min_interval;
			std::unique_lock lock{ m_mutex };
			m_wake.wait_until( lock, next,
			                   [ this, next ] { return m_stop || std::chrono::steady_clock::now( ) >= next; } );

			if( m_stop )
				return false;
		}

		// its turn.
		m_asked        = true;
		m_last_request = std::chrono::steady_clock::now( );

		return true;
	}

	std::string Boards::cache_path( const job_t& job ) const {
		if( job.m_request == request_t::run )
			return m_cache_folder + "/run_" + job.m_key + ".json";

		if( job.m_request == request_t::personal_bests )
			return m_cache_folder + "/bests_" + lowercase( job.m_key ) + ".json";

		// each depth is cached on its own; the first page keeps the name it always had.
		std::string name = "/board_" + job.m_key;
		if( job.m_top != board_top )
			name += "_" + std::to_string( job.m_top );

		return m_cache_folder + name + ".json";
	}

	result_t Boards::process( const job_t& job ) {
		result_t result;
		result.m_id      = job.m_id;
		result.m_request = job.m_request;
		result.m_key     = job.m_key;
		result.m_top     = job.m_top;

		// a fresh cached answer means no request at all.
		cached_t cached;
		cached.m_path  = cache_path( job );
		cached.m_found = read_cache( cached.m_path, cached.m_body, cached.m_fetched_at );

		const std::int64_t asked_at = now( );
		const bool         fresh    = cached.m_fetched_at <= asked_at && asked_at - cached.m_fetched_at < ttl;
		if( cached.m_found && fresh && parse( job.m_request, cached.m_body, result ) ) {
			result.m_status     = status_t::ok;
			result.m_fetched_at = cached.m_fetched_at;

			return result;
		}

		// told to slow down: nothing is asked until the quiet time ends.
		if( asked_at < m_quiet_until ) {
			fall_back( cached, status_t::offline, result );
			return result;
		}

		// ask, a second after the last request.
		if( wait_turn( ) )
			ask( job, cached, result );
		else
			result.m_status = status_t::cancelled;

		return result;
	}

	std::string Boards::request_url( const job_t& job ) {
		const char* key = job.m_key.c_str( );

		switch( job.m_request ) {
		case request_t::board:
			return board_url( key, job.m_top );
		case request_t::run:
			return run_url( key );
		default:
			return personal_bests_url( key );
		}
	}

	void Boards::ask( const job_t& job, const cached_t& cached, result_t& result ) {
		const std::string url = request_url( job );

		// the request.
		http_body_t        received{ max_body };
		os::http_request_t request{ };
		request.m_url          = url.c_str( );
		request.m_user_agent   = user_agent( );
		request.m_timeout_ms   = http_timeout_ms;
		request.m_sink         = http_body_sink;
		request.m_sink_context = &received;
		request.m_cancel       = &m_cancel;

		const os::http_response_t response = m_transport( m_transport_context, request );
		if( response.m_status == os::http_status_t::cancelled && !received.m_too_big ) {
			result.m_status = status_t::cancelled;
			return;
		}

		// did speedrun.com answer at all?
		const bool loaded   = response.m_status == os::http_status_t::ok;
		const bool answered = loaded || received.m_too_big || response.m_status == os::http_status_t::http_error;
		m_online.store( answered, std::memory_order_relaxed );

		// a good answer is kept for the next time.
		const std::int64_t answered_at = now( );
		if( loaded && parse( job.m_request, received.m_text, result ) ) {
			write_cache( cached.m_path, received.m_text, answered_at );
			result.m_status     = status_t::ok;
			result.m_fetched_at = answered_at;

			return;
		}

		// a run that is gone or a player nobody knows is an answer, not an outage.
		if( response.m_code == unknown_page ) {
			fall_back( cached, status_t::not_found, result );
			return;
		}

		// a 420 is speedrun.com not answering for now.
		const bool slow_down = response.m_code == too_many_requests;
		if( slow_down )
			m_quiet_until = answered_at + backoff;

		fall_back( cached, answered && !slow_down ? status_t::bad_response : status_t::offline, result );
	}

	void Boards::fall_back( const cached_t& cached, status_t without, result_t& result ) const {
		if( !cached.m_found || !parse( result.m_request, cached.m_body, result ) ) {
			result.m_status = without;
			return;
		}

		result.m_status     = status_t::stale;
		result.m_fetched_at = cached.m_fetched_at;
	}

	bool Boards::parse( request_t request, const std::string& body, result_t& result ) const {
		if( request == request_t::board )
			return parse_board( body.data( ), body.size( ), result.m_runs );

		if( request == request_t::run )
			return parse_run( body.data( ), body.size( ), result.m_run );

		return parse_personal_bests( body.data( ), body.size( ), result.m_bests );
	}
}
