#include "leaderboard.h"

#include "demos/demos.h"
#include "folders.h"
#include "http_body.h"
#include "version.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

// the worker's demo downloads, and the folder they are cached in.
namespace p2sr {
	namespace {
		namespace fs = std::filesystem;

		// a download has this after its name until it is whole, so the cache only holds whole demos.
		constexpr const char* half_suffix{ ".part" };

		// writes a download to its file and checks the demo magic as soon as the first bytes are in.
		struct demo_sink_t {
			std::ofstream m_file;
			char          m_head[ sizeof( sdk::DEMO_HEADER_ID ) ]{ };
			std::size_t   m_head_size{ };
			std::size_t   m_size{ };
			bool          m_refused{ };  // not a demo, or larger than any
		};

		bool write_demo( void* context, const void* data, std::size_t size ) {
			auto*       sink  = static_cast< demo_sink_t* >( context );
			const auto* bytes = static_cast< const char* >( data );

			// larger than what the client reads.
			sink->m_size += size;
			if( sink->m_size > demos::max_demo_size ) {
				sink->m_refused = true;
				return false;
			}

			// the first bytes, until the magic is complete: not a demo stops the download.
			if( sink->m_head_size < sizeof( sink->m_head ) ) {
				const std::size_t take = std::min( size, sizeof( sink->m_head ) - sink->m_head_size );
				std::memcpy( sink->m_head + sink->m_head_size, bytes, take );
				sink->m_head_size += take;

				const bool whole = sink->m_head_size == sizeof( sink->m_head );
				if( whole && !leaderboard::demo_header_valid( sink->m_head, sink->m_head_size ) ) {
					sink->m_refused = true;
					return false;
				}
			}

			// all of it goes to the file.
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
			char          head[ sizeof( sdk::DEMO_HEADER_ID ) ]{ };
			file.read( head, sizeof( head ) );

			return file.gcount( ) == static_cast< std::streamsize >( sizeof( head ) ) &&
			       leaderboard::demo_header_valid( head, sizeof( head ) );
		}

		// how a demo's download went, once its file is closed.
		board_status_t download_status( const os::http_response_t& response, const demo_sink_t& sink ) {
			// no demo to have, or it couldn't be saved: the answer only says that the download was stopped.
			if( sink.m_refused || !sink.m_file )
				return board_status_t::bad_response;

			// else the answer says it.
			switch( response.m_status ) {
			case os::http_status_t::ok:
				// shorter than the magic isn't a demo either.
				return sink.m_head_size == sizeof( sink.m_head ) ? board_status_t::ok : board_status_t::bad_response;
			case os::http_status_t::http_error:
				return board_status_t::bad_response;
			case os::http_status_t::cancelled:
				return board_status_t::cancelled;
			default:
				return board_status_t::offline;
			}
		}

		// the demos in the cache folder.
		std::vector< leaderboard::cached_file_t > cached_demos( const fs::path& folder ) {
			std::error_code                           error;
			std::vector< leaderboard::cached_file_t > files;

			for( fs::directory_iterator it{ folder, error }, end; !error && it != end; it.increment( error ) ) {
				if( !it->is_regular_file( error ) || it->path( ).extension( ) != ".dem" )
					continue;

				// one that can't be read now is left alone, as is one whose name isn't text.
				const auto  size = it->file_size( error );
				const auto  used = it->last_write_time( error );
				std::string path = path_text( it->path( ) );
				if( error || path.empty( ) )
					continue;

				// when it was last watched is when it was last written to (download touches it).
				leaderboard::cached_file_t file{ };
				file.m_path = std::move( path );
				file.m_size = size;
				file.m_used = static_cast< std::int64_t >( used.time_since_epoch( ).count( ) );
				files.push_back( std::move( file ) );
			}

			return files;
		}

		// keep the demo cache under its limit, least recently used first.
		void trim_demo_cache( const fs::path& folder, std::uint64_t limit, const std::string& keep ) {
			std::error_code error;

			for( const std::string& path : leaderboard::files_to_evict( cached_demos( folder ), limit, keep ) )
				fs::remove( fs::u8path( path ), error );
		}
	}

	bool Leaderboard::download( const job_t& job, board_result_t& result ) {
		const bool     old    = job.m_source == leaderboard::source_t::old_boards;
		const fs::path folder = fs::u8path( m_demo_folder );
		const fs::path target = folder / ( ( old ? "old_" : "board_" ) + job.m_key + ".dem" );

		// already cached: mark it as just used, so the trim keeps it longest.
		std::error_code error;
		if( fs::exists( target, error ) && demo_file_valid( target ) ) {
			fs::last_write_time( target, fs::file_time_type::clock::now( ), error );
			result.m_status    = board_status_t::ok;
			result.m_demo_path = target.generic_u8string( );

			return true;
		}

		if( !may_ask( job ) )
			return false;

		// where it comes from.
		const std::int64_t id   = std::atoll( job.m_key.c_str( ) );
		const char*        base = job.m_base_url.c_str( );
		const std::string  url  = old ? leaderboard::old_demo_url( old_base_url, id ) : leaderboard::demo_url( base, id );

		result.m_status = download_file( url, target.generic_u8string( ) );
		remember_try( job );

		if( result.m_status != board_status_t::ok )
			return true;

		result.m_demo_path = target.generic_u8string( );

		// the new one stays, whatever the limit.
		trim_demo_cache( folder, job.m_demo_cache_limit, result.m_demo_path );
		result.m_fetched_at = now( );

		return true;
	}

	board_status_t Leaderboard::download_file( const std::string& url, const std::string& path ) {
		const fs::path part = fs::u8path( path + half_suffix );
		demo_sink_t    sink;
		sink.m_file.open( part, std::ios::binary | std::ios::trunc );

		if( url.empty( ) || !sink.m_file )
			return board_status_t::bad_response;

		// the progress bar starts over.
		m_download_received.store( 0, std::memory_order_relaxed );
		m_download_total.store( 0, std::memory_order_relaxed );

		progress_t progress{ };
		progress.m_received = &m_download_received;
		progress.m_total    = &m_download_total;

		// the request.
		os::http_request_t request{ };
		request.m_url              = url.c_str( );
		request.m_user_agent       = user_agent( );
		request.m_timeout_ms       = http_timeout_ms;
		request.m_sink             = write_demo;
		request.m_sink_context     = &sink;
		request.m_progress         = report_progress;
		request.m_progress_context = &progress;
		request.m_cancel           = &m_cancel_current;

		const os::http_response_t response = m_transport( m_transport_context, request );
		sink.m_file.close( );
		m_online.store( answered( response ) || sink.m_refused, std::memory_order_relaxed );

		// a whole demo gets its name.
		std::error_code error;
		board_status_t  status = download_status( response, sink );

		if( status == board_status_t::ok ) {
			fs::rename( part, fs::u8path( path ), error );
			if( !error )
				return status;

			status = board_status_t::bad_response;
		}

		fs::remove( part, error );

		return status;
	}

	void Leaderboard::delete_half_demos( ) {
		std::error_code error;
		std::error_code ignored;

		for( fs::directory_iterator it{ fs::u8path( m_demo_folder ), error }, end; !error && it != end;
		     it.increment( error ) ) {
			if( it->path( ).extension( ) == half_suffix )
				fs::remove( it->path( ), ignored );
		}
	}
}
