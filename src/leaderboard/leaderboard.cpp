#include "leaderboard.h"

#include "clock.h"
#include "demos/demos.h"
#include "http_body.h"
#include "store.h"
#include "version.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace p2sr {
	namespace {
		namespace fs = std::filesystem;

		// connecting, and the longest stall of a transfer.
		constexpr std::uint32_t request_timeout_ms{ 15000 };

		// conditional-request validators kept in memory; the oldest go first.
		constexpr std::size_t max_validators{ 256 };

		// the largest JSON answer accepted; the biggest board is a few hundred KB.
		constexpr std::size_t max_body{ 16 * 1024 * 1024 };

		os::http_response_t system_transport( void*, const os::http_request_t& request ) {
			return os::http_get( request );
		}

		fs::path utf8_path( const std::string& text ) {
			return fs::u8path( text );
		}

		std::string path_text( const fs::path& path ) {
			const auto text = path.generic_u8string( );

			return std::string{ text.begin( ), text.end( ) };
		}

		// writes a download to its .part file and checks the demo magic as
		// soon as the first bytes are in.
		struct demo_sink_t {
			std::ofstream m_file;
			char          m_head[ sizeof( demos::demo_magic ) ]{ };
			std::size_t   m_head_size{ };
			bool          m_bad_header{ };
		};

		bool write_demo( void* context, const void* data, std::size_t size ) {
			auto*       sink  = static_cast< demo_sink_t* >( context );
			const auto* bytes = static_cast< const char* >( data );

			if( sink->m_head_size < sizeof( sink->m_head ) ) {
				const std::size_t take = std::min( size, sizeof( sink->m_head ) - sink->m_head_size );
				std::memcpy( sink->m_head + sink->m_head_size, bytes, take );
				sink->m_head_size += take;

				if( sink->m_head_size == sizeof( sink->m_head ) &&
				    !leaderboard::demo_header_valid( sink->m_head, sink->m_head_size ) ) {
					sink->m_bad_header = true;
					return false;
				}
			}

			sink->m_file.write( bytes, static_cast< std::streamsize >( size ) );

			return static_cast< bool >( sink->m_file );
		}

		struct progress_t {
			std::atomic< std::uint64_t >* m_received;
			std::atomic< std::uint64_t >* m_total;
		};

		bool report_progress( void* context, std::uint64_t received, std::uint64_t total ) {
			auto* progress = static_cast< progress_t* >( context );
			progress->m_received->store( received, std::memory_order_relaxed );
			progress->m_total->store( total, std::memory_order_relaxed );

			return true;
		}

		bool demo_file_valid( const fs::path& path ) {
			std::ifstream file{ path, std::ios::binary };
			char          head[ sizeof( demos::demo_magic ) ]{ };
			file.read( head, sizeof( head ) );

			return file.gcount( ) == static_cast< std::streamsize >( sizeof( head ) ) &&
			       leaderboard::demo_header_valid( head, sizeof( head ) );
		}

		// keep the demo cache under its limit, least recently used first.
		void trim_demo_cache( const fs::path& folder, std::uint64_t limit, const fs::path& keep ) {
			std::error_code                           error;
			std::vector< leaderboard::cached_file_t > files;

			for( fs::directory_iterator it{ folder, error }, end; !error && it != end; it.increment( error ) ) {
				if( !it->is_regular_file( error ) || it->path( ).extension( ) != ".dem" )
					continue;

				const auto size = it->file_size( error );
				const auto used = it->last_write_time( error );

				if( error )
					continue;

				files.push_back( { path_text( it->path( ) ), size,
				                   static_cast< std::int64_t >( used.time_since_epoch( ).count( ) ) } );
			}

			for( const std::string& path : leaderboard::files_to_evict( std::move( files ), limit, path_text( keep ) ) )
				fs::remove( utf8_path( path ), error );
		}

		// only http and https bases are used; anything else falls back.
		bool usable_base( const char* base ) noexcept {
			return base && ( std::strncmp( base, "https://", 8 ) == 0 || std::strncmp( base, "http://", 7 ) == 0 ) &&
			       std::strlen( base ) > 8;
		}
	}

	Leaderboard::~Leaderboard( ) {
		remove( );
	}

	void Leaderboard::add_settings( Config& config ) {
		setting_info_t base{ };

		// where the boards live is no player's choice: the '.' keeps it off
		// the Settings screen; config.ini can still point a test at
		// another server.
		base.m_name         = "leaderboards.base_url";
		base.m_owner        = "client";
		base.m_section      = "Leaderboards";
		base.m_label        = "Board address";
		base.m_description  = "The challenge mode boards the client reads times, ranks and demos from.";
		base.m_type         = setting_type_t::text;
		base.m_default_text = default_base_url;
		m_base_url_setting  = config.add( base );

		setting_info_t fallback{ };
		fallback.m_name    = "leaderboard_old_fallback";
		fallback.m_owner   = "client";
		fallback.m_section = "Leaderboards";
		fallback.m_label   = "Use the old boards when offline";
		fallback.m_description =
		    "When the boards can't be reached, read single player times and demos from board.portal2.sr instead.";
		fallback.m_type    = setting_type_t::toggle;
		fallback.m_default = 1;
		m_fallback_setting = config.add( fallback );

		setting_info_t limit{ };
		limit.m_name          = "leaderboard_demo_cache_mb";
		limit.m_owner         = "client";
		limit.m_section       = "Leaderboards";
		limit.m_label         = "Demo cache size (MB)";
		limit.m_description   = "How much disk downloaded board demos may use; the least recently watched go first.";
		limit.m_type          = setting_type_t::integer;
		limit.m_default       = 1024;
		limit.m_minimum       = 32;
		limit.m_maximum       = 65536;
		m_cache_limit_setting = config.add( limit );
	}

	bool Leaderboard::install( Config& config, Store& store, const char* user_data ) {
		if( m_installed )
			return true;

		if( !user_data || !user_data[ 0 ] )
			return false;

		m_config = &config;
		m_store  = &store;

		if( !m_transport )
			m_transport = system_transport;

		if( !m_clock )
			m_clock = []( void* ) { return unix_time( ); };

		add_settings( config );

		std::error_code error;
		const fs::path  folder = utf8_path( user_data ) / "demo_cache";
		fs::create_directories( folder, error );
		m_demo_folder = path_text( folder );

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = false;
		}

		try {
			m_worker = std::thread{ [ this ] { run( ); } };
		} catch( ... ) {
			return false;
		}

		m_installed = true;

		return true;
	}

	void Leaderboard::remove( ) {
		if( !m_installed )
			return;

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
			m_jobs.clear( );
		}

		m_cancel_current.store( true, std::memory_order_relaxed );
		m_wake.notify_all( );

		if( m_worker.joinable( ) )
			m_worker.join( );

		m_results.clear( );
		m_validators.clear( );
		m_installed = false;
	}

	void Leaderboard::set_transport( transport_fn_t transport, void* context ) noexcept {
		m_transport         = transport;
		m_transport_context = context;
	}

	void Leaderboard::set_clock( clock_fn_t clock, void* context ) noexcept {
		m_clock         = clock;
		m_clock_context = context;
	}

	board_request_id_t Leaderboard::request_sp_board( const char* map ) {
		return leaderboard::sp_board_url( "x://", map ).empty( )
		           ? invalid_board_request
		           : queue( board_request_t::sp_board, map, leaderboard::source_t::new_boards );
	}

	board_request_id_t Leaderboard::request_coop_board( const char* map ) {
		return leaderboard::coop_board_url( "x://", map ).empty( )
		           ? invalid_board_request
		           : queue( board_request_t::coop_board, map, leaderboard::source_t::new_boards );
	}

	board_request_id_t Leaderboard::request_cached_board( const char* map, bool coop ) {
		if( leaderboard::sp_board_url( "x://", map ).empty( ) )
			return invalid_board_request;

		return queue( coop ? board_request_t::coop_board : board_request_t::sp_board, map,
		              leaderboard::source_t::new_boards, true );
	}

	board_request_id_t Leaderboard::request_scores( const char* profile ) {
		return leaderboard::scores_url( "x://", profile ).empty( )
		           ? invalid_board_request
		           : queue( board_request_t::scores, profile, leaderboard::source_t::new_boards );
	}

	// the key carries both ids as "<profile>/<map>"; both are digits only.
	board_request_id_t Leaderboard::request_changelog( const char* profile, const char* map ) {
		if( leaderboard::changelog_url( "x://", profile, map ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::changelog, std::string{ profile } + "/" + map,
		              leaderboard::source_t::new_boards );
	}

	board_request_id_t Leaderboard::request_segments( std::int64_t changelog_id ) {
		return changelog_id > 0 ? queue( board_request_t::segments, std::to_string( changelog_id ),
		                                 leaderboard::source_t::new_boards )
		                        : invalid_board_request;
	}

	board_request_id_t Leaderboard::request_demo( std::int64_t demo_id, leaderboard::source_t source ) {
		return demo_id > 0 ? queue( board_request_t::demo, std::to_string( demo_id ), source ) : invalid_board_request;
	}

	board_request_id_t Leaderboard::queue( board_request_t request, std::string key, leaderboard::source_t source,
	                                       bool cache_only ) {
		if( !m_installed )
			return invalid_board_request;

		// settings are read here, on the game thread, and travel with the job.
		job_t job{ };
		job.m_request          = request;
		job.m_key              = std::move( key );
		job.m_source           = source;
		job.m_cache_only       = cache_only;
		const char* base       = m_config->text( m_base_url_setting );
		job.m_base_url         = usable_base( base ) ? base : default_base_url;
		job.m_old_fallback     = m_fallback_setting == invalid_setting || m_config->toggle( m_fallback_setting );
		const std::int32_t mb  = m_cache_limit_setting == invalid_setting ? 1024
		                                                                  : m_config->integer( m_cache_limit_setting );
		job.m_demo_cache_limit = static_cast< std::uint64_t >( mb > 0 ? mb : 1024 ) * 1024 * 1024;

		{
			const std::lock_guard lock{ m_mutex };
			job.m_id = m_next_id++;

			if( m_next_id == invalid_board_request )
				m_next_id = 1;

			m_jobs.push_back( job );
		}

		m_wake.notify_one( );

		return job.m_id;
	}

	bool Leaderboard::run_task( task_fn_t task, void* context ) {
		if( !m_installed || !task )
			return false;

		job_t job{ };
		job.m_task         = task;
		job.m_task_context = context;
		{
			const std::lock_guard lock{ m_mutex };
			job.m_id = m_next_id++;

			if( m_next_id == invalid_board_request )
				m_next_id = 1;

			m_jobs.push_back( std::move( job ) );
		}

		m_wake.notify_one( );

		return true;
	}

	void Leaderboard::cancel( board_request_id_t request ) {
		if( request == invalid_board_request )
			return;

		bool dropped{ };
		{
			const std::lock_guard lock{ m_mutex };

			for( auto it = m_jobs.begin( ); it != m_jobs.end( ); ++it ) {
				if( it->m_id != request )
					continue;

				board_result_t result;
				result.m_id      = it->m_id;
				result.m_request = it->m_request;
				result.m_status  = board_status_t::cancelled;
				result.m_key     = it->m_key;
				m_results.push_back( std::move( result ) );
				m_jobs.erase( it );
				dropped = true;
				break;
			}
		}

		if( !dropped && m_current.load( std::memory_order_relaxed ) == request )
			m_cancel_current.store( true, std::memory_order_relaxed );
	}

	bool Leaderboard::take_result( board_result_t& result ) {
		const std::unique_lock lock{ m_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) || m_results.empty( ) )
			return false;

		result = std::move( m_results.front( ) );
		m_results.pop_front( );

		return true;
	}

	void Leaderboard::download_progress( std::uint64_t& received, std::uint64_t& total ) const noexcept {
		received = m_download_received.load( std::memory_order_relaxed );
		total    = m_download_total.load( std::memory_order_relaxed );
	}

	void Leaderboard::run( ) {
		for( ;; ) {
			job_t job;
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || !m_jobs.empty( ); } );

				if( m_stop )
					return;

				job = std::move( m_jobs.front( ) );
				m_jobs.pop_front( );
				m_cancel_current.store( false, std::memory_order_relaxed );
				m_current.store( job.m_id, std::memory_order_relaxed );
			}

			if( job.m_task ) {
				job.m_task( job.m_task_context, m_cancel_current );
				const std::lock_guard lock{ m_mutex };
				m_current.store( invalid_board_request, std::memory_order_relaxed );

				if( m_stop )
					return;

				continue;
			}

			board_result_t result = process( job );

			if( m_cancel_current.load( std::memory_order_relaxed ) )
				result.m_status = board_status_t::cancelled;

			{
				const std::lock_guard lock{ m_mutex };
				m_current.store( invalid_board_request, std::memory_order_relaxed );

				if( m_stop )
					return;

				m_results.push_back( std::move( result ) );
			}
		}
	}

	board_result_t Leaderboard::process( const job_t& job ) {
		board_result_t result;
		result.m_id      = job.m_id;
		result.m_request = job.m_request;
		result.m_key     = job.m_key;
		result.m_source  = job.m_source;

		const char* base = job.m_base_url.c_str( );

		switch( job.m_request ) {
		case board_request_t::sp_board:
			fetch( job, "sp/" + job.m_key, leaderboard::sp_board_url( base, job.m_key.c_str( ) ), board_ttl, result,
			       leaderboard::source_t::new_boards );

			// the old boards answer single player boards when the new ones
			// can't; coop has no old-board equivalent the client reads.
			if( job.m_old_fallback &&
			    ( result.m_status == board_status_t::offline || result.m_status == board_status_t::bad_response ||
			      result.m_status == board_status_t::stale ) ) {
				board_result_t old = result;
				fetch( job, "old_sp/" + job.m_key, leaderboard::old_chamber_url( old_base_url, job.m_key.c_str( ) ),
				       board_ttl, old, leaderboard::source_t::old_boards );

				if( old.m_status == board_status_t::ok ||
				    ( old.m_status == board_status_t::stale && old.m_fetched_at > result.m_fetched_at ) )
					result = std::move( old );
			}

			break;
		case board_request_t::coop_board:
			fetch( job, "coop/" + job.m_key, leaderboard::coop_board_url( base, job.m_key.c_str( ) ), board_ttl, result,
			       leaderboard::source_t::new_boards );
			break;
		case board_request_t::demo:
			download( job, result );
			break;
		case board_request_t::scores:
			fetch( job, "scores/" + job.m_key, leaderboard::scores_url( base, job.m_key.c_str( ) ), profile_ttl, result,
			       leaderboard::source_t::new_boards );
			break;
		case board_request_t::changelog: {
			const std::size_t slash = job.m_key.find( '/' );
			const std::string profile{ job.m_key.substr( 0, slash ) };
			const std::string map{ slash == std::string::npos ? std::string{ } : job.m_key.substr( slash + 1 ) };
			fetch( job, "changelog/" + job.m_key, leaderboard::changelog_url( base, profile.c_str( ), map.c_str( ) ),
			       profile_ttl, result, leaderboard::source_t::new_boards );
			break;
		}
		case board_request_t::segments:
			fetch( job, "segments/" + job.m_key, leaderboard::segments_url( base, std::atoll( job.m_key.c_str( ) ) ),
			       segments_ttl, result, leaderboard::source_t::new_boards );
			break;
		}

		return result;
	}

	void Leaderboard::fetch( const job_t& job, const std::string& cache_key, const std::string& url, std::int64_t ttl,
	                         board_result_t& result, leaderboard::source_t source ) {
		result.m_source            = source;
		const std::int64_t current = now( );

		// a fresh cached answer means no request at all.
		std::string  cached;
		std::int64_t cached_at{ };

		const bool have_cache = m_store && m_store->opened( ) &&
		                        m_store->cached_response( cache_key.c_str( ), cached, cached_at );
		if( have_cache && leaderboard::cache_fresh( cached_at, current, ttl ) &&
		    parse( job.m_request, source, cached, result ) ) {
			result.m_status     = board_status_t::ok;
			result.m_fetched_at = cached_at;

			return;
		}

		// only the cache was asked for: whatever it holds, however old.
		if( job.m_cache_only ) {
			const bool parsed   = have_cache && parse( job.m_request, source, cached, result );
			result.m_status     = parsed ? board_status_t::stale : board_status_t::offline;
			result.m_fetched_at = parsed ? cached_at : 0;

			return;
		}

		validator_t* known = validator( cache_key );
		http_body_t  received{ max_body };
		std::string& body = received.m_text;

		os::http_request_t request{ };
		request.m_url          = url.c_str( );
		request.m_user_agent   = user_agent( );
		request.m_timeout_ms   = request_timeout_ms;
		request.m_sink         = http_body_sink;
		request.m_sink_context = &received;
		request.m_cancel       = &m_cancel_current;

		if( known && have_cache ) {
			request.m_if_none_match     = known->m_etag.c_str( );
			request.m_if_modified_since = known->m_last_modified.c_str( );
		}

		const os::http_response_t response = url.empty( ) ? os::http_response_t{ }
		                                                  : m_transport( m_transport_context, request );

		if( response.m_status == os::http_status_t::cancelled ) {
			result.m_status = board_status_t::cancelled;
			return;
		}

		const bool reached = response.m_status == os::http_status_t::ok ||
		                     response.m_status == os::http_status_t::not_modified ||
		                     response.m_status == os::http_status_t::http_error;
		m_online.store( reached, std::memory_order_relaxed );

		// unchanged since the cached answer: use it and restart its clock.
		if( response.m_status == os::http_status_t::not_modified && have_cache &&
		    parse( job.m_request, source, cached, result ) ) {
			if( m_store )
				m_store->cache_response( cache_key.c_str( ), cached.data( ), cached.size( ), current );

			result.m_status     = board_status_t::ok;
			result.m_fetched_at = current;

			return;
		}

		if( response.m_status == os::http_status_t::ok && parse( job.m_request, source, body, result ) ) {
			if( m_store )
				m_store->cache_response( cache_key.c_str( ), body.data( ), body.size( ), current );

			if( !response.m_etag.empty( ) || !response.m_last_modified.empty( ) ) {
				if( !known ) {
					if( m_validators.size( ) >= max_validators )
						m_validators.erase( m_validators.begin( ) );

					m_validators.push_back( { cache_key, { }, {} } );
					known = &m_validators.back( );
				}

				known->m_etag          = response.m_etag;
				known->m_last_modified = response.m_last_modified;
			}

			result.m_status     = board_status_t::ok;
			result.m_fetched_at = current;

			return;
		}

		// the board answered, but not with something usable.
		const bool bad = response.m_status == os::http_status_t::ok ||
		                 response.m_status == os::http_status_t::http_error;

		// an old answer beats none; the UI marks it as stale.
		if( have_cache && parse( job.m_request, source, cached, result ) ) {
			result.m_status     = board_status_t::stale;
			result.m_fetched_at = cached_at;

			return;
		}

		result.m_status = bad ? board_status_t::bad_response : board_status_t::offline;
	}

	bool Leaderboard::parse( board_request_t request, leaderboard::source_t source, const std::string& body,
	                         board_result_t& result ) const {
		const char*       data = body.data( );
		const std::size_t size = body.size( );

		switch( request ) {
		case board_request_t::sp_board:
			return source == leaderboard::source_t::old_boards
			           ? leaderboard::parse_old_chamber( data, size, result.m_entries )
			           : leaderboard::parse_sp_board( data, size, result.m_entries );
		case board_request_t::coop_board:
			return leaderboard::parse_coop_board( data, size, result.m_entries );
		case board_request_t::scores:
			return leaderboard::parse_scores( data, size, result.m_scores );
		case board_request_t::changelog:
			return leaderboard::parse_changelog( data, size, result.m_changes );
		case board_request_t::segments:
			return leaderboard::parse_segments( data, size, result.m_segments );
		default:
			return false;
		}
	}

	void Leaderboard::download( const job_t& job, board_result_t& result ) {
		std::error_code    error;
		const bool         old    = job.m_source == leaderboard::source_t::old_boards;
		const fs::path     folder = utf8_path( m_demo_folder );
		const fs::path     target = folder / ( std::string{ old ? "old_" : "board_" } + job.m_key + ".dem" );
		const fs::path     part   = folder / ( std::string{ old ? "old_" : "board_" } + job.m_key + ".dem.part" );
		const std::int64_t id     = std::atoll( job.m_key.c_str( ) );
		result.m_demo_path        = path_text( target );

		// already cached: mark it as just used, so the trim keeps it longest.
		if( fs::exists( target, error ) && demo_file_valid( target ) ) {
			fs::last_write_time( target, fs::file_time_type::clock::now( ), error );
			result.m_status = board_status_t::ok;

			return;
		}

		const std::string url = old ? leaderboard::old_demo_url( old_base_url, id )
		                            : leaderboard::demo_url( job.m_base_url.c_str( ), id );
		demo_sink_t       sink;
		sink.m_file.open( part, std::ios::binary | std::ios::trunc );

		if( url.empty( ) || !sink.m_file ) {
			result.m_status = board_status_t::bad_response;
			result.m_demo_path.clear( );

			return;
		}

		m_download_received.store( 0, std::memory_order_relaxed );
		m_download_total.store( 0, std::memory_order_relaxed );
		progress_t progress{ &m_download_received, &m_download_total };

		os::http_request_t request{ };
		request.m_url              = url.c_str( );
		request.m_user_agent       = user_agent( );
		request.m_timeout_ms       = request_timeout_ms;
		request.m_sink             = write_demo;
		request.m_sink_context     = &sink;
		request.m_progress         = report_progress;
		request.m_progress_context = &progress;
		request.m_cancel           = &m_cancel_current;

		const os::http_response_t response = m_transport( m_transport_context, request );
		sink.m_file.close( );
		m_online.store( response.m_status == os::http_status_t::ok ||
		                    response.m_status == os::http_status_t::http_error,
		                std::memory_order_relaxed );

		const bool complete = response.m_status == os::http_status_t::ok && !sink.m_bad_header &&
		                      sink.m_head_size == sizeof( sink.m_head );
		if( !complete ) {
			fs::remove( part, error );
			result.m_demo_path.clear( );

			if( response.m_status == os::http_status_t::cancelled && !sink.m_bad_header )
				result.m_status = board_status_t::cancelled;
			else if( sink.m_bad_header || response.m_status == os::http_status_t::ok ||
			         response.m_status == os::http_status_t::http_error )
				result.m_status = board_status_t::bad_response;
			else
				result.m_status = board_status_t::offline;

			return;
		}

		fs::rename( part, target, error );

		if( error ) {
			fs::remove( part, error );
			result.m_demo_path.clear( );
			result.m_status = board_status_t::bad_response;

			return;
		}

		trim_demo_cache( folder, job.m_demo_cache_limit, target );
		result.m_status     = board_status_t::ok;
		result.m_fetched_at = now( );
	}

	std::int64_t Leaderboard::now( ) const {
		return m_clock ? m_clock( m_clock_context ) : unix_time( );
	}

	Leaderboard::validator_t* Leaderboard::validator( const std::string& key ) {
		for( validator_t& known : m_validators ) {
			if( known.m_key == key )
				return &known;
		}

		return nullptr;
	}
}
