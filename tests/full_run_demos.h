#pragma once

#include "fullgame/run_links.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "test_demo_files.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <thread>

namespace p2sr::tests {
	// a full run with a recorded partner that is course 1 alone, each of its levels from another run of two players. the
	// network its demos are downloaded from is this, so it outlives the partner sets.
	struct full_run_demos_t {
		std::map< std::string, std::string > m_web;      // its files, by their name
		std::string                          m_stalled;  // that level's never come all the way; "" for none

		// the run, for the partner sets in place of the shipped one. the demos of its first levels, so many, aren't on this
		// PC yet.
		partner_sets::list_t list( const std::string& user_data, std::size_t missing ) {
			partner_sets::list_t run;

			for( const partner_session::start_point_t& level : partner_session::start_points( ) ) {
				if( level.m_course != 1 )
					continue;

				add_level( run, level.m_map );

				// it is here already.
				if( run.m_segments.size( ) > missing )
					put_demos( user_data + "/partner_sets/", run.m_segments.back( ) );
			}

			return run;
		}

		// its network, on a thread of the partner sets. a file that isn't there is one that it didn't give.
		os::http_response_t get( const os::http_request_t& request ) const {
			const auto          file = m_web.find( run_demos::url_file_name( request.m_url ) );
			os::http_response_t response{ };

			if( file == m_web.end( ) )
				return response;

			const bool stalls = !m_stalled.empty( ) && file->first.rfind( m_stalled, 0 ) == 0;
			while( stalls && !request.m_cancel->load( ) ) {
				request.m_progress( request.m_progress_context, 80, 100 );
				std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
			}

			if( request.m_sink( request.m_sink_context, file->second.data( ), file->second.size( ) ) )
				response.m_status = os::http_status_t::ok;

			return response;
		}

	private:
		// the level is the whole of its run.
		void add_level( partner_sets::list_t& run, const std::string& map ) {
			partner_sets::segment_t level{ };
			level.m_map    = map;
			level.m_run_id = "run" + std::to_string( run.m_downloads.size( ) + 1 );
			level.m_blue   = map + "_blue.dem";
			level.m_orange = map + "_orange.dem";
			level.m_ticks  = 1080;  // 18.00
			run.m_segments.push_back( level );

			m_web[ level.m_blue ]   = robot_demo( 0, 100, map.c_str( ) );
			m_web[ level.m_orange ] = robot_demo( 1, 100, map.c_str( ) );

			partner_sets::download_t download{ };
			download.m_bytes    = 41500000;
			download.m_run.m_id = level.m_run_id;
			download.m_run.m_runners.resize( 2 );
			download.m_run.m_runners[ 0 ].m_name = "Led_Astray";
			download.m_run.m_runners[ 1 ].m_name = "Rattlery";

			for( const std::string& demo : { level.m_blue, level.m_orange } )
				download.m_run.m_comment += "https://www.dropbox.com/s/demo/" + demo + "\n";

			run.m_downloads.push_back( download );
		}

		void put_demos( const std::string& runs, const partner_sets::segment_t& level ) const {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( runs + level.m_run_id ), error );

			for( const std::string& demo : { level.m_blue, level.m_orange } )
				write_file( runs + level.m_run_id + "/" + demo, m_web.at( demo ) );
		}
	};
}
