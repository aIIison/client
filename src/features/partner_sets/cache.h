#pragma once

#include "partner_sets.h"

#include <string>

// a pair on disk belongs to its run, even when several runs use the same demo names.
namespace p2sr::partner_sets {
	bool        valid_segment( const segment_t& segment );
	std::string cache_folder( const std::string& user_data );
	bool        cached_pair( const std::string& folder, const segment_t& segment );

	// only files from this fetch are removed, even when it stops part way through.
	struct DownloadFolder {
		explicit DownloadFolder( const std::string& folder );
		~DownloadFolder( );
		DownloadFolder( const DownloadFolder& )            = delete;
		DownloadFolder& operator=( const DownloadFolder& ) = delete;

		bool keep( const std::string& folder, const segment_t& segment, robot_t robot ) const;

		std::string         m_path;
		run_demos::result_t m_result;
	};
}
