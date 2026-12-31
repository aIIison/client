#include "leaderboard.h"

#include "clock.h"
#include "http_body.h"
#include "store.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		namespace fs = std::filesystem;

		// conditional-request validators kept in memory; the oldest go first.
		constexpr std::size_t max_validators{ 256 };

		// the largest JSON answer accepted; the biggest board is a few hundred KB.
		constexpr std::size_t max_body{ 16 * 1024 * 1024 };

		// only http and https bases are used, with a host after the scheme; anything else falls back.
		bool usable_base( const std::string& base ) {
			const bool web = starts_with( base, "https://" ) || starts_with( base, "http://" );

			return web && base.size( ) > std::strlen( "https://" );
		}

		// the setting for the demo cache's size, in MB.
		constexpr std::int32_t default_cache_mb{ 1024 };
		constexpr std::int32_t smallest_cache_mb{ 32 };
		constexpr std::int32_t largest_cache_mb{ 65536 };

		// where a request's address is only checked for a valid id.
		constexpr const char* any_base{ "x://" };

		// how often the worker looks whether a job that has to wait may go.
		constexpr std::chrono::milliseconds wait_poll{ 100 };

		// once: the demos an older version kept in a folder of their own.
		void move_old_cache( const fs::path& old_folder, const fs::path& folder ) {
			std::error_code         error;
			std::vector< fs::path > files;

			for( fs::directory_iterator it{ old_folder, error }, end; !error && it != end; it.increment( error ) )
				files.push_back( it->path( ) );

			for( const fs::path& file : files )
				fs::rename( file, folder / file.filename( ), error );

			// only an empty folder goes: a file that couldn't move stays.
			fs::remove( old_folder, error );
		}
	}

	Leaderboard::Leaderboard( ) : SelfAdding{ "leaderboard_worker", stage_t::menus } {
	}

	Leaderboard::~Leaderboard( ) {
		remove( );
	}

	void Leaderboard::add_settings( Config& config ) {
		// where the boards live is no player's choice: the '.' keeps it off the Settings screen; config.ini can still
		// point a test at another server.
		setting_info_t base{ };
		base.m_name         = "leaderboards.base_url";
		base.m_owner        = "client";
		base.m_section      = "Leaderboards";
		base.m_label        = "Board address";
		base.m_description  = "The challenge mode boards the client reads times, ranks and demos from.";
		base.m_type         = setting_type_t::text;
		base.m_default_text = default_base_url;
		m_base_url_setting  = config.add( base );

		// the old boards when the new ones are away, on by default.
		setting_info_t fallback{ };
		fallback.m_name        = "leaderboard_old_fallback";
		fallback.m_owner       = "client";
		fallback.m_section     = "Leaderboards";
		fallback.m_label       = "Use the old boards when offline";
		fallback.m_description = "For single player times and demos.";
		fallback.m_type        = setting_type_t::toggle;
		fallback.m_default     = 1;
		m_fallback_setting     = config.add( fallback );

		// how much disk the demos may take.
		setting_info_t limit{ };
		limit.m_name          = "leaderboard_demo_cache_mb";
		limit.m_owner         = "client";
		limit.m_section       = "Leaderboards";
		limit.m_label         = "Demo cache size (MB)";
		limit.m_description   = "For downloaded demos. The ones watched longest ago go first.";
		limit.m_type          = setting_type_t::integer;
		limit.m_default       = default_cache_mb;
		limit.m_minimum       = smallest_cache_mb;
		limit.m_maximum       = largest_cache_mb;
		m_cache_limit_setting = config.add( limit );
	}

	bool Leaderboard::install( Config& config, Store& store, const char* user_data ) {
		if( m_installed )
			return true;

		// nowhere to keep anything.
		if( !user_data || !user_data[ 0 ] )
			return false;

		m_config = &config;
		m_store  = &store;

		// the real network and clock, unless a test set its own.
		if( !m_transport )
			m_transport = system_transport;

		if( !m_clock )
			m_clock = []( void* ) { return unix_time( ); };

		add_settings( config );

		// where the demos are kept.
		std::error_code error;
		const fs::path  folder = fs::u8path( user_data ) / "cache" / "demos";
		fs::create_directories( folder, error );
		move_old_cache( fs::u8path( user_data ) / "demo_cache", folder );
		m_demo_folder = folder.generic_u8string( );

		// the worker.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = false;
		}

		try {
			m_worker = std::thread{ &Leaderboard::run, this };
		} catch( ... ) {
			return false;
		}

		m_installed = true;

		return true;
	}

	void Leaderboard::remove( ) {
		if( !m_installed )
			return;

		// no more jobs.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		// the request or task going stops too.
		m_cancel_current.store( true, std::memory_order_relaxed );
		m_wake.notify_all( );
		m_worker.join( );

		// nobody asks for these any more.
		m_jobs.clear( );
		m_results.clear( );
		m_validators.clear( );
		m_tries.clear( );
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

	os::http_response_t Leaderboard::system_transport( void*, const os::http_request_t& request ) {
		return os::http_get( request );
	}

	// -- asking --

	board_request_id_t Leaderboard::request_sp_board( const char* map ) {
		if( leaderboard::sp_board_url( any_base, map ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::sp_board, map );
	}

	board_request_id_t Leaderboard::request_coop_board( const char* map ) {
		if( leaderboard::coop_board_url( any_base, map ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::coop_board, map );
	}

	board_request_id_t Leaderboard::request_cached_board( const char* map, bool coop ) {
		if( leaderboard::sp_board_url( any_base, map ).empty( ) )
			return invalid_board_request;

		job_t job        = new_job( coop ? board_request_t::coop_board : board_request_t::sp_board, map );
		job.m_cache_only = true;

		return add_job( std::move( job ) );
	}

	board_request_id_t Leaderboard::request_scores( const char* profile ) {
		if( leaderboard::scores_url( any_base, profile ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::scores, profile );
	}

	board_request_id_t Leaderboard::request_standing( const char* profile ) {
		if( leaderboard::standing_url( any_base, profile ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::standing, profile );
	}

	board_request_id_t Leaderboard::request_peak( const char* profile ) {
		if( leaderboard::peak_points_url( any_base, profile ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::peak, profile );
	}

	// the key carries both ids as "<profile>/<map>"; both are digits only.
	board_request_id_t Leaderboard::request_changelog( const char* profile, const char* map ) {
		if( leaderboard::changelog_url( any_base, profile, map ).empty( ) )
			return invalid_board_request;

		return queue( board_request_t::changelog, std::string{ profile } + "/" + map );
	}

	board_request_id_t Leaderboard::request_segments( std::int64_t changelog_id, std::int64_t since ) {
		if( changelog_id <= 0 )
			return invalid_board_request;

		job_t job   = new_job( board_request_t::segments, std::to_string( changelog_id ) );
		job.m_since = since;

		return add_job( std::move( job ) );
	}

	board_request_id_t Leaderboard::request_demo( std::int64_t demo_id, leaderboard::source_t source ) {
		if( demo_id <= 0 )
			return invalid_board_request;

		job_t job    = new_job( board_request_t::demo, std::to_string( demo_id ) );
		job.m_source = source;

		return add_job( std::move( job ) );
	}

	board_request_id_t Leaderboard::queue( board_request_t request, std::string key ) {
		return add_job( new_job( request, std::move( key ) ) );
	}

	std::string Leaderboard::profile_page( const char* profile ) const {
		return leaderboard::profile_page_url( base_url( ).c_str( ), profile );
	}

	std::string Leaderboard::base_url( ) const {
		const std::string base = m_installed ? m_config->text( m_base_url_setting ) : std::string{ };
		return usable_base( base ) ? base : default_base_url;
	}

	Leaderboard::job_t Leaderboard::new_job( board_request_t request, std::string key ) const {
		job_t job{ };
		job.m_request = request;
		job.m_key     = std::move( key );

		// not installed: there are no settings, and add_job refuses it.
		if( !m_installed )
			return job;

		// settings are read here, on the game thread, and travel with the job.
		job.m_base_url     = base_url( );
		job.m_old_fallback = m_fallback_setting == invalid_setting || m_config->toggle( m_fallback_setting );

		std::int32_t megabytes = 0;
		if( m_cache_limit_setting != invalid_setting )
			megabytes = m_config->integer( m_cache_limit_setting );

		if( megabytes <= 0 )
			megabytes = default_cache_mb;

		job.m_demo_cache_limit = static_cast< std::uint64_t >( megabytes ) * 1024 * 1024;

		return job;
	}

	board_request_id_t Leaderboard::add_job( job_t job ) {
		if( !m_installed )
			return invalid_board_request;

		board_request_id_t id{ };

		{
			const std::lock_guard lock{ m_mutex };
			id = m_next_id++;

			// the ids go round, past the one that means none.
			if( m_next_id == invalid_board_request )
				m_next_id = 1;

			job.m_id = id;
			m_jobs.push_back( std::move( job ) );
		}

		// the worker may be asleep.
		m_wake.notify_one( );

		return id;
	}

	bool Leaderboard::run_task( task_fn_t task, void* context ) {
		if( !task )
			return false;

		job_t job{ };
		job.m_task         = task;
		job.m_task_context = context;

		return add_job( std::move( job ) ) != invalid_board_request;
	}

	void Leaderboard::cancel( board_request_id_t request ) {
		if( request == invalid_board_request )
			return;

		// under the lock the worker can't put the job back between the two looks, so none is missed.
		const std::lock_guard lock{ m_mutex };

		// the one the worker is on stops.
		if( !drop_job( request ) && m_current.load( std::memory_order_relaxed ) == request )
			m_cancel_current.store( true, std::memory_order_relaxed );
	}

	void Leaderboard::forget_tries( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_tries.clear( );
			m_first_since_press = m_next_id;
		}

		m_wake.notify_one( );
	}

	bool Leaderboard::drop_job( board_request_id_t request ) {
		for( auto it = m_jobs.begin( ); it != m_jobs.end( ); ++it ) {
			if( it->m_id != request )
				continue;

			// it still gets its answer.
			board_result_t result;
			result.m_id      = it->m_id;
			result.m_request = it->m_request;
			result.m_status  = board_status_t::cancelled;
			result.m_key     = it->m_key;

			// in the queue's place.
			m_results.push_back( std::move( result ) );
			m_jobs.erase( it );

			return true;
		}

		return false;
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

	// -- the worker --

	void Leaderboard::run( ) {
		delete_half_demos( );

		job_t job;

		while( next_job( job ) ) {
			// another feature's work publishes its own result.
			if( job.m_task ) {
				job.m_task( job.m_task_context, m_cancel_current );
				m_current.store( invalid_board_request, std::memory_order_relaxed );
				continue;
			}

			// a board request: not done when it is too soon to ask the boards.
			board_result_t result;
			const bool     done = process( job, result );

			const std::lock_guard lock{ m_mutex };
			m_current.store( invalid_board_request, std::memory_order_relaxed );

			const bool cancelled = m_cancel_current.load( std::memory_order_relaxed );
			if( cancelled )
				result.m_status = board_status_t::cancelled;

			// it waits in the queue.
			if( !done && !cancelled ) {
				job.m_waits = true;
				m_jobs.push_back( std::move( job ) );
				continue;
			}

			// this may be what others wait for: they look in the cache.
			if( result.m_status == board_status_t::ok ) {
				for( job_t& other : m_jobs )
					other.m_waits = false;
			}

			m_results.push_back( std::move( result ) );
		}
	}

	bool Leaderboard::next_job( job_t& job ) {
		std::unique_lock lock{ m_mutex };
		auto             next = due_job( );

		// no job, or only ones that have to wait: nobody wakes the worker when their time comes.
		while( !m_stop && next == m_jobs.end( ) ) {
			if( m_jobs.empty( ) )
				m_wake.wait( lock );
			else
				m_wake.wait_for( lock, wait_poll );

			next = due_job( );
		}

		if( m_stop )
			return false;

		job = std::move( *next );
		m_jobs.erase( next );

		// cancel( ) reaches it from here on.
		m_cancel_current.store( false, std::memory_order_relaxed );
		m_current.store( job.m_id, std::memory_order_relaxed );

		return true;
	}

	std::deque< Leaderboard::job_t >::iterator Leaderboard::due_job( ) {
		return std::find_if( m_jobs.begin( ), m_jobs.end( ),
		                     [ this ]( const job_t& job ) { return !job.m_waits || !too_soon( job ); } );
	}

	bool Leaderboard::same_thing( const try_t& known, const job_t& job ) noexcept {
		return known.m_request == job.m_request && known.m_key == job.m_key && known.m_source == job.m_source;
	}

	bool Leaderboard::too_soon( const job_t& job ) const {
		const auto known = std::find_if( m_tries.begin( ), m_tries.end( ),
		                                 [ & ]( const try_t& last ) { return same_thing( last, job ); } );

		// its own try is no reason to wait: it asks the old boards after the new ones.
		if( known == m_tries.end( ) || known->m_id == job.m_id )
			return false;

		// what a button asked for doesn't wait for a request from before the press.
		if( known->m_id < m_first_since_press && job.m_id >= m_first_since_press )
			return false;

		return leaderboard::cache_fresh( known->m_ended_at, now( ), ask_again_after );
	}

	bool Leaderboard::may_ask( const job_t& job ) {
		const std::lock_guard lock{ m_mutex };
		return !too_soon( job );
	}

	void Leaderboard::remember_try( const job_t& job ) {
		const std::lock_guard lock{ m_mutex };
		const std::int64_t    current = now( );

		// it replaces the last try for the same thing. older ones than ask_again_after go too.
		const auto old = std::remove_if( m_tries.begin( ), m_tries.end( ), [ & ]( const try_t& last ) {
			return same_thing( last, job ) || !leaderboard::cache_fresh( last.m_ended_at, current, ask_again_after );
		} );
		m_tries.erase( old, m_tries.end( ) );

		m_tries.push_back( { job.m_request, job.m_key, job.m_source, current, job.m_id } );
	}

	bool Leaderboard::process( const job_t& job, board_result_t& result ) {
		result.m_id      = job.m_id;
		result.m_request = job.m_request;
		result.m_key     = job.m_key;
		result.m_source  = job.m_source;

		if( job.m_request == board_request_t::demo )
			return download( job, result );

		if( !fetch( job, new_boards_query( job ), result ) )
			return false;

		// the old boards answer single player boards when the new ones can't; coop has no old-board equivalent the
		// client reads.
		const bool usable = result.m_status == board_status_t::ok || result.m_status == board_status_t::cancelled;
		if( job.m_request == board_request_t::sp_board && job.m_old_fallback && !usable )
			fetch_old_board( job, result );

		return true;
	}

	Leaderboard::query_t Leaderboard::new_boards_query( const job_t& job ) const {
		const char* base = job.m_base_url.c_str( );
		const char* key  = job.m_key.c_str( );

		// every request but a demo has one.
		query_t query;
		query.m_source = leaderboard::source_t::new_boards;

		switch( job.m_request ) {
		case board_request_t::sp_board:
			// a board.
			query.m_cache_key = "sp/" + job.m_key;
			query.m_url       = leaderboard::sp_board_url( base, key );
			query.m_ttl       = board_ttl;
			break;
		case board_request_t::coop_board:
			query.m_cache_key = "coop/" + job.m_key;
			query.m_url       = leaderboard::coop_board_url( base, key );
			query.m_ttl       = board_ttl;
			break;
		case board_request_t::scores:
			// a player's PBs.
			query.m_cache_key = "scores/" + job.m_key;
			query.m_url       = leaderboard::scores_url( base, key );
			query.m_ttl       = profile_ttl;
			break;
		case board_request_t::standing:
			query.m_cache_key = "standing/" + job.m_key;
			query.m_url       = leaderboard::standing_url( base, key );
			query.m_ttl       = profile_ttl;
			break;
		case board_request_t::peak:
			query.m_cache_key = "peak/" + job.m_key;
			query.m_url       = leaderboard::peak_points_url( base, key );
			query.m_ttl       = profile_ttl;
			break;
		case board_request_t::changelog: {
			// request_changelog's "<profile>/<map>".
			const std::size_t slash   = job.m_key.find( '/' );
			const std::string profile = job.m_key.substr( 0, slash );
			const std::string map     = job.m_key.substr( slash + 1 );

			query.m_cache_key = "changelog/" + job.m_key;
			query.m_url       = leaderboard::changelog_url( base, profile.c_str( ), map.c_str( ) );
			query.m_ttl       = profile_ttl;
			break;
		}
		case board_request_t::segments:
			// a run's segments, by its changelog id.
			query.m_cache_key = "segments/" + job.m_key;
			query.m_url       = leaderboard::segments_url( base, std::atoll( key ) );
			query.m_ttl       = segments_ttl;
			break;
		case board_request_t::demo:
			break;
		}

		return query;
	}

	void Leaderboard::fetch_old_board( const job_t& job, board_result_t& result ) {
		query_t query;
		query.m_cache_key = "old_sp/" + job.m_key;
		query.m_url       = leaderboard::old_chamber_url( old_base_url, job.m_key.c_str( ) );
		query.m_ttl       = board_ttl;
		query.m_source    = leaderboard::source_t::old_boards;

		// the new boards' answer stays until this one is better.
		board_result_t old = result;
		fetch( job, query, old );

		// between two old answers the newer one counts.
		const bool newer = old.m_status == board_status_t::stale && old.m_fetched_at > result.m_fetched_at;
		if( old.m_status == board_status_t::ok || newer )
			result = std::move( old );
	}

	bool Leaderboard::fetch( const job_t& job, const query_t& query, board_result_t& result ) {
		result.m_source = query.m_source;

		// what the store has from last time.
		cached_t cached;
		cached.m_found = m_store->opened( ) &&
		                 m_store->cached_response( query.m_cache_key.c_str( ), cached.m_body, cached.m_fetched_at );

		// a fresh cached answer means no request at all.
		const std::int64_t current = now( );
		const bool         recent  = job.m_since != 0 && cached.m_fetched_at >= job.m_since;
		const bool         fresh   = recent || leaderboard::cache_fresh( cached.m_fetched_at, current, query.m_ttl );
		if( cached.m_found && fresh && parse( query.m_source, cached.m_body, result ) ) {
			result.m_status     = board_status_t::ok;
			result.m_fetched_at = cached.m_fetched_at;
			result.m_kept       = true;

			return true;
		}

		// only the cache was asked for: whatever it holds, however old.
		if( job.m_cache_only ) {
			if( !use_stale( query, cached, result ) ) {
				result.m_status     = board_status_t::offline;
				result.m_fetched_at = 0;
			}

			return true;
		}

		if( !may_ask( job ) )
			return false;

		ask( query, cached, current, result );
		remember_try( job );

		return true;
	}

	void Leaderboard::ask( const query_t& query, const cached_t& cached, std::int64_t current,
	                       board_result_t& result ) {
		http_body_t        received{ max_body };
		os::http_request_t request{ };
		request.m_url          = query.m_url.c_str( );
		request.m_user_agent   = user_agent( );
		request.m_timeout_ms   = http_timeout_ms;
		request.m_sink         = http_body_sink;
		request.m_sink_context = &received;
		request.m_cancel       = &m_cancel_current;

		// only what changed since the cached answer.
		const validator_t* known = validator( query.m_cache_key );
		if( known && cached.m_found ) {
			request.m_if_none_match     = known->m_etag.c_str( );
			request.m_if_modified_since = known->m_last_modified.c_str( );
		}

		// ask the board.
		os::http_response_t response;
		if( !query.m_url.empty( ) )
			response = m_transport( m_transport_context, request );

		if( response.m_status == os::http_status_t::cancelled && !received.m_too_big ) {
			result.m_status = board_status_t::cancelled;
			return;
		}

		const bool unchanged = response.m_status == os::http_status_t::not_modified;
		const bool online    = answered( response ) || unchanged || received.m_too_big;
		m_online.store( online, std::memory_order_relaxed );

		// the new answer, or the cached one with its clock restarted.
		const bool         loaded = response.m_status == os::http_status_t::ok;
		const std::string* body   = nullptr;

		if( unchanged && cached.m_found )
			body = &cached.m_body;
		else if( loaded )
			body = &received.m_text;

		if( body && parse( query.m_source, *body, result ) ) {
			m_store->cache_response( query.m_cache_key.c_str( ), body->data( ), body->size( ), current );

			if( loaded )
				remember_validator( query.m_cache_key, response );

			result.m_status     = board_status_t::ok;
			result.m_fetched_at = current;

			return;
		}

		// an old answer beats none; the UI marks it as stale.
		if( use_stale( query, cached, result ) )
			return;

		// the board answered, but not with something usable.
		result.m_status = online ? board_status_t::bad_response : board_status_t::offline;
	}

	bool Leaderboard::use_stale( const query_t& query, const cached_t& cached, board_result_t& result ) const {
		if( !cached.m_found || !parse( query.m_source, cached.m_body, result ) )
			return false;

		result.m_status     = board_status_t::stale;
		result.m_fetched_at = cached.m_fetched_at;

		return true;
	}

	bool Leaderboard::parse( leaderboard::source_t source, const std::string& body, board_result_t& result ) const {
		const char*       data = body.data( );
		const std::size_t size = body.size( );

		// the old boards only answer single player boards.
		if( source == leaderboard::source_t::old_boards )
			return leaderboard::parse_old_chamber( data, size, result.m_entries );

		// the new boards.
		switch( result.m_request ) {
		case board_request_t::sp_board:
			return leaderboard::parse_sp_board( data, size, result.m_entries );
		case board_request_t::coop_board:
			return leaderboard::parse_coop_board( data, size, result.m_entries );
		case board_request_t::scores:
			// a player's own runs.
			return leaderboard::parse_scores( data, size, result.m_scores );
		case board_request_t::standing:
			return leaderboard::parse_standing( data, size, result.m_standing );
		case board_request_t::peak:
			return leaderboard::parse_peak_points( data, size, result.m_standing.m_peak );
		case board_request_t::changelog:
			return leaderboard::parse_changelog( data, size, result.m_changes );
		case board_request_t::segments:
			return leaderboard::parse_segments( data, size, result.m_segments );
		default:
			return false;
		}
	}

	bool Leaderboard::answered( const os::http_response_t& response ) noexcept {
		return response.m_status == os::http_status_t::ok || response.m_status == os::http_status_t::http_error;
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

	void Leaderboard::remember_validator( const std::string& key, const os::http_response_t& response ) {
		if( response.m_etag.empty( ) && response.m_last_modified.empty( ) )
			return;

		// a new one takes the oldest one's place once there are enough.
		validator_t* known = validator( key );
		if( !known ) {
			if( m_validators.size( ) >= max_validators )
				m_validators.erase( m_validators.begin( ) );

			known        = &m_validators.emplace_back( );
			known->m_key = key;
		}

		// what the next request sends along.
		known->m_etag          = response.m_etag;
		known->m_last_modified = response.m_last_modified;
	}
}
