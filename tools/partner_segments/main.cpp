#include "picker.h"

#include "board.h"
#include "callback.h"
#include "files.h"
#include "fullgame/speedrun_boards.h"
#include "http_body.h"
#include "partner_sets/cache.h"
#include "text.h"
#include "version.h"
#include "zip.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

// refresh the shipped AMC pairs from speedrun.com. only the board cache survives the downloads.
namespace p2sr::picker {
	namespace {
		bool board( const char* folder, speedrun::result_t& result ) {
			speedrun::Boards boards;
			if( !boards.install( folder ) || boards.board( "coop_amc" ) == speedrun::invalid_request )
				return false;

			while( !boards.take_result( result ) )
				std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );

			return result.m_status == speedrun::status_t::ok && result.m_runs.size( ) >= board_depth;
		}

		// a Drive folder can have several requests in flight at once.
		struct transfer_t {
			std::atomic_uint64_t m_bytes{ };
			std::atomic_bool     m_failed{ };

			os::http_response_t measure( const os::http_request_t& request );
		};

		os::http_response_t transfer_t::measure( const os::http_request_t& request ) {
			const auto response = os::http_get( request );
			if( transient_failure( response ) )
				m_failed = true;

			if( response.m_status != os::http_status_t::ok || request.m_sink != http_body_sink )
				return response;

			// count only the files the loader downloads, leaving out Drive's changing HTML pages.
			const auto& body = static_cast< http_body_t* >( request.m_sink_context )->m_text;
			if( leaderboard::demo_header_valid( body.data( ), body.size( ) ) ||
			    zip::looks_like_zip( body.data( ), body.size( ) ) )
				m_bytes += response.m_received;

			return response;
		}

		// board comments may link separate game content. keep the demo links in their original order.
		std::string demo_links( const std::string& comment ) {
			std::size_t position{ };
			std::string links;
			bool        content = false;

			while( position < comment.size( ) ) {
				const auto line  = next_line( comment, position );
				const auto label = lowercase( line.substr( 0, line.find( "http" ) ) );
				if( label.find( "demo" ) != std::string::npos )
					content = false;
				else if( label.find( "vpk" ) != std::string::npos )
					content = true;

				if( content )
					continue;

				for( const auto& link : run_demos::find_links( line ) ) {
					if( link.m_host != run_demos::host_t::video && link.m_host != run_demos::host_t::unknown )
						links += ( links.empty( ) ? "" : " " ) + link.m_url;
				}
			}

			return links;
		}

		bool both_robots( const std::vector< run_demos::demo_t >& demos ) {
			bool blue   = false;
			bool orange = false;
			for( const auto& demo : demos ) {
				blue   = blue || demo.m_robot == robot_t::blue;
				orange = orange || demo.m_robot == robot_t::orange;
			}

			return blue && orange;
		}

		bool collect( const char* folder, speedrun::run_t run, std::vector< candidate_t >& runs, std::string& skipped ) {
			std::printf( "Place %d  %s\n", run.m_place, run.m_id.c_str( ) );
			std::fflush( stdout );

			// fetch clears its destination. give it a fresh folder that removes just this download.
			partner_sets::DownloadFolder staging{ folder, run.m_id };
			transfer_t                   transfer;
			run_demos::options_t         options{ };
			options.m_user_data         = staging.m_path.c_str( );
			options.m_user_agent        = user_agent( );
			options.m_transport         = member_callback< &transfer_t::measure >;
			options.m_transport_context = &transfer;
			options.m_cancel            = &transfer.m_failed;

			auto& result  = staging.m_result;
			run.m_comment = demo_links( run.m_comment );
			if( staging.m_path.empty( ) || !run_demos::fetch( run, options, result ) )
				return false;

			// fetch can succeed with missing files. never rank a run after a temporary failure.
			if( transfer.m_failed || result.m_status == run_demos::status_t::cancelled ) {
				std::fputs( "Download interrupted. Try again later.\n", stderr );
				return false;
			}

			// archives the client can't open and one-sided recordings have no pair.
			if( !both_robots( result.m_demos ) ) {
				std::string reason = "Skipped place " + std::to_string( run.m_place ) + " (" + run.m_id + "):";
				if( result.m_problems.empty( ) )
					reason += " missing a robot's recording.";

				for( const auto& problem : result.m_problems )
					reason += " " + problem.m_reason + ".";

				std::puts( reason.c_str( ) );
				skipped += reason + "\n";
				return true;
			}

			for( const auto& problem : result.m_problems )
				std::printf( "  %s\n", problem.m_reason.c_str( ) );

			auto& candidate              = runs.emplace_back( );
			candidate.m_download.m_run   = run;
			candidate.m_download.m_bytes = transfer.m_bytes.load( );
			return candidate.m_download.m_bytes && run.m_runners.size( ) == 2 && read_run( result.m_demos, candidate );
		}
	}

	int generate( const char* folder, const char* output ) {
		speedrun::result_t result;
		if( !board( folder, result ) ) {
			std::fputs( "Could not read the AMC top ten from speedrun.com.\n", stderr );
			return 1;
		}

		// verify every complete run before comparing any level.
		std::vector< candidate_t > runs;
		std::string                skipped;
		for( std::size_t index = 0; index < board_depth; ++index ) {
			const auto& run = result.m_runs[ index ];
			if( !collect( folder, run, runs, skipped ) ) {
				std::fputs( skipped.c_str( ), stderr );
				std::fprintf( stderr, "Could not verify the route and board time for %s. No list written.\n",
				              run.m_id.c_str( ) );
				return 1;
			}
		}

		const auto list = choose( runs, true );
		std::fputs( skipped.c_str( ), stdout );
		if( list.m_levels.empty( ) ) {
			std::fputs( "No complete route. No list written.\n", stderr );
			return 1;
		}

		const auto generated = source( list );
		if( generated.empty( ) || !write_file( output, generated ) ) {
			std::fprintf( stderr, "Could not write %s.\n", output );
			return 1;
		}

		std::printf( "Wrote %s with %zu downloads.\n", output, list.m_downloads.size( ) );
		return 0;
	}
}

int main( int argc, char** argv ) {
	if( argc != 3 ) {
		std::fputs( "Usage: partner_segments <cache folder> <output.cpp>\n", stderr );
		return 1;
	}

	return p2sr::picker::generate( argv[ 1 ], argv[ 2 ] );
}
