#pragma once

#include "run_demos.h"
#include "run_links.h"
#include "zip.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// downloads what one link of a run's comment leads to and keeps the demos in it: a file, a zip or a Drive folder.
namespace p2sr::run_demos {
	// a demo bigger than this isn't one a run has.
	inline constexpr std::uint32_t max_demo{ 64 * 1024 * 1024 };

	// whether the file is called something with this extension (".dem"), upper or lower case.
	bool extension_is( const std::string& name, const char* extension );

	class Fetcher {
	public:
		// the demos go into folder and result.
		Fetcher( const options_t& options, std::string folder, result_t& result );

		void fetch( const link_t& link );

		bool cancelled( ) const noexcept;

	private:
		// how a request went.
		enum class got_t : std::uint8_t {
			ok,
			too_big,
			failed,
			cancelled
		};

		// a Drive folder's file: listed, then downloaded beside others.
		struct drive_entry_t {
			std::string m_id;
			std::string m_name;
			std::string m_body;
			const char* m_reason{ };  // why it didn't come; null when it did
		};

		// a Drive folder's files going through run_ordered.
		struct drive_download_t {
			Fetcher*                     m_fetcher{ };
			std::string                  m_link;
			std::vector< drive_entry_t > m_files;

			// on a thread of its own: one file's bytes.
			bool download( std::size_t index );

			// on the calling thread, in the folder's order.
			bool take( std::size_t index );
		};

		// -- one request --

		got_t get( const std::string& url, std::string& body );

		// why a download didn't come, in the player's words; null when it was cancelled.
		static const char* missed_reason( got_t got );

		void add_missed( const std::string& link, got_t got );
		void add_problem( const std::string& link, const char* reason );

		// -- the hosts --

		void fetch_drive_file( const std::string& link, const std::string& id );
		void fetch_drive_folder( const std::string& link, const std::string& id );
		void fetch_dropbox( const std::string& link );
		void fetch_mediafire( const std::string& link );

		// a file whose URL is known.
		void fetch_file( const std::string& link, const std::string& name, const std::string& url );

		// a Drive file's bytes; null, or why they didn't come. name is the folder's, empty for a file linked
		// alone, and becomes the file's. it touches only its arguments, so several run at once.
		const char* drive_download( const std::string& id, std::string& name, std::string& body );

		// the same past the page that asks first, which body holds.
		const char* drive_confirmed( std::string& name, std::string& body );

		void list_drive_folder( const std::string& link, const std::string& id, int depth,
		                        std::vector< drive_entry_t >& files );

		// -- what came --

		// a downloaded file: a demo or a zip of demos is kept.
		void take( const std::string& link, const std::string& name, const std::string& body );
		void unzip( const std::string& link, const std::string& archive );
		bool take_zipped( const zip::entry_t& entry );

		// writes a demo under its own name in the run's folder; a name taken already gets " (2)" and on.
		bool save( const std::string& path, const std::string& data );

		const options_t& m_options;
		std::string      m_folder;
		result_t&        m_result;
		std::atomic_bool m_cancelled{ };
		bool             m_counting_files{ };  // set before a folder's downloads start, read by them
	};
}
