#include "speedrun_boards.h"

#include "clock.h"
#include "files.h"
#include "http_body.h"
#include "version.h"

#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::speedrun {
	namespace {
		namespace fs = std::filesystem;

		// connecting, and the longest stall of a transfer.
		constexpr std::uint32_t request_timeout_ms{ 15000 };

		// the largest answer accepted; a board of 100 runs is about 300 KB.
		constexpr std::size_t max_body{ 8 * 1024 * 1024 };

		// speedrun.com's answer when a client asks too often.
		constexpr std::int32_t too_many_requests{ 420 };

		os::http_response_t system_transport( void*, const os::http_request_t& request ) {
			return os::http_get( request );
		}

		// a cache file is the unix time it was fetched on its first line,
		// then the answer as it came.
		bool read_cache( const std::string& path, std::string& body, std::int64_t& fetched_at ) {
			std::string text;

			if( !read_file( path, text, max_body + 32 ) )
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

		if( !m_transport )
			m_transport = system_transport;

		if( !m_clock )
			m_clock = []( void* ) { return unix_time( ); };

		std::error_code error;
		const fs::path  folder = fs::u8path( user_data ) / "cache" / "speedrun";
		fs::create_directories( folder, error );
		const auto text = folder.generic_u8string( );
		m_cache_folder  = std::string{ text.begin( ), text.end( ) };

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = false;
		}

		m_cancel.store( false, std::memory_order_relaxed );

		try {
			m_worker = std::thread{ [ this ] { work( ); } };
		} catch( ... ) {
			return false;
		}

		m_installed = true;
		return true;
	}

	void Boards::remove( ) {
		if( !m_installed )
			return;

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
			m_jobs.clear( );
		}

		m_cancel.store( true, std::memory_order_relaxed );
		m_wake.notify_all( );

		if( m_worker.joinable( ) )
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
		return board_key( client_category ) && top > 0 ? queue( request_t::board, client_category, top )
		                                               : invalid_request;
	}

	request_id_t Boards::run( const char* run_id ) {
		return valid_id( run_id ) ? queue( request_t::run, run_id ) : invalid_request;
	}

	request_id_t Boards::queue( request_t request, const char* key, std::int32_t top ) {
		if( !m_installed )
			return invalid_request;

		job_t job{ invalid_request, request, key, top };
		{
			const std::lock_guard lock{ m_mutex };
			job.m_id = m_next_id++;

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

	void Boards::work( ) {
		for( ;; ) {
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

			const std::lock_guard lock{ m_mutex };

			if( m_stop )
				return;

			m_results.push_back( std::move( result ) );
		}
	}

	// waits until a second has passed since the last request; false when the
	// client is removed meanwhile.
	bool Boards::wait_turn( ) {
		if( m_asked ) {
			const auto       next = m_last_request + m_min_interval;
			std::unique_lock lock{ m_mutex };
			m_wake.wait_until( lock, next,
			                   [ this, next ] { return m_stop || std::chrono::steady_clock::now( ) >= next; } );

			if( m_stop )
				return false;
		}

		m_asked        = true;
		m_last_request = std::chrono::steady_clock::now( );

		return true;
	}

	result_t Boards::process( const job_t& job ) {
		result_t result;
		result.m_id      = job.m_id;
		result.m_request = job.m_request;
		result.m_key     = job.m_key;
		result.m_top     = job.m_top;

		// the first page keeps the cache name it always had.
		const bool        board = job.m_request == request_t::board;
		const std::string depth = board && job.m_top != board_top ? "_" + std::to_string( job.m_top ) : std::string{ };
		const std::string path  = m_cache_folder + ( board ? "/board_" : "/run_" ) + job.m_key + depth + ".json";
		const std::string url   = board ? board_url( job.m_key.c_str( ), job.m_top ) : run_url( job.m_key.c_str( ) );

		// a fresh cached answer means no request at all.
		std::string  cached;
		std::int64_t cached_at{ };
		const bool   have_cache = read_cache( path, cached, cached_at );

		std::int64_t current = now( );
		if( have_cache && cached_at <= current && current - cached_at < ttl &&
		    parse( job.m_request, cached, result ) ) {
			result.m_status     = status_t::ok;
			result.m_fetched_at = cached_at;

			return result;
		}

		// the cache, however old, when speedrun.com can't be asked.
		const auto fall_back = [ & ]( status_t without ) {
			if( have_cache && parse( job.m_request, cached, result ) ) {
				result.m_status     = status_t::stale;
				result.m_fetched_at = cached_at;
			}
			else {
				result.m_status = without;
			}
		};

		// told to slow down: nothing is asked until the quiet time ends.
		if( current < m_quiet_until ) {
			fall_back( status_t::offline );
			return result;
		}

		if( !wait_turn( ) ) {
			result.m_status = status_t::cancelled;
			return result;
		}

		http_body_t        received{ max_body };
		os::http_request_t request{ };
		request.m_url          = url.c_str( );
		request.m_user_agent   = user_agent( );
		request.m_timeout_ms   = request_timeout_ms;
		request.m_sink         = http_body_sink;
		request.m_sink_context = &received;
		request.m_cancel       = &m_cancel;

		const os::http_response_t response = m_transport( m_transport_context, request );
		if( response.m_status == os::http_status_t::cancelled ) {
			result.m_status = status_t::cancelled;
			return result;
		}

		const bool answered = response.m_status == os::http_status_t::ok ||
		                      response.m_status == os::http_status_t::http_error;
		m_online.store( answered, std::memory_order_relaxed );
		current = now( );

		if( response.m_status == os::http_status_t::ok && parse( job.m_request, received.m_text, result ) ) {
			write_cache( path, received.m_text, current );
			result.m_status     = status_t::ok;
			result.m_fetched_at = current;

			return result;
		}

		// a 404 for a run that is gone is an answer, not an outage; a 420 is
		// speedrun.com not answering for now.
		const bool slow_down = response.m_code == too_many_requests;
		if( slow_down )
			m_quiet_until = current + backoff;

		fall_back( answered && !slow_down ? status_t::bad_response : status_t::offline );
		return result;
	}

	bool Boards::parse( request_t request, const std::string& body, result_t& result ) const {
		if( request == request_t::board )
			return parse_board( body.data( ), body.size( ), result.m_runs );

		return parse_run( body.data( ), body.size( ), result.m_run );
	}
}
