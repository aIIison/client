#pragma once

#include "bridge/mounted_content.h"
#include "game_stamps.h"
#include "stamped_files.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// what the game's files and VPKs were, for the demos: a worker lists the folders the game looks in, checks the files a run
// depends on, and reads the directory of every VPK. what it has found is there at any time, with what is still open.
namespace p2sr::demos {
	// where to look, and what a demo calls it. it never names where the player installed the game or keeps their files.
	struct content_places_t {
		std::string       m_game_root;
		std::string       m_client_folder;  // the client's own data
		bool              m_mounts_known{ };
		mounted_content_t m_mounted;

		// "portal2/scripts/a.nut" in the game folder (itself "."), "client/..." in the client's own, and "outside <n>/..." in
		// the n-th folder the game looks in, its VPKs' folders after the others.
		std::string name( const std::string& path ) const;

		// what the game looks in, in its order: the VPKs, then the folders.
		std::vector< stamp::mount_t > mounts( ) const;
	};

	// why the file at path couldn't be read.
	const char* read_problem( const std::string& path );

	// a file a run depends on, and its CRC-32.
	struct checked_file_t {
		std::string   m_name;
		std::uint32_t m_crc;
		const char*   m_problem;  // why it has no checksum; null when it has one
	};

	// the files below the game's folders that a run depends on: the name in the demo -> the whole path.
	using file_list_t = std::map< std::string, std::string >;

	// something else that couldn't be looked at.
	struct unread_t {
		stamp::content_kind_t m_kind;
		std::string           m_name;
		const char*           m_problem;
	};

	// lists them, in what is mounted and in every portal2* and update folder of the game. reads the disk: a worker's.
	void list_folders( const content_places_t& places, file_list_t& files, std::vector< unread_t >& unread );

	// what a look has found; until it begins, only that.
	struct content_scan_t {
		bool                            m_finished{ };  // nothing is open, and nothing was asked for since
		std::vector< unread_t >         m_unread{ { stamp::content_mounts, "of the game", "not listed yet" } };
		std::vector< checked_file_t >   m_files;     // sorted by name, each one there as soon as the folders are listed
		std::vector< stamp::archive_t > m_archives;  // in the game's order
	};

	stamp::file_counts_t count_files( const content_scan_t& scan ) noexcept;

	// "complete", "incomplete" or "unfinished" (stamp::files_result).
	const char* scan_result( const content_scan_t& scan ) noexcept;

	class GameFiles {
	public:
		// the most entries the VPKs of one demo list together: more than the game's largest has, so one with a changed entry is
		// listed to its end.
		static constexpr std::size_t max_entries{ 32768 };

		// what was found is out of date: a look will follow.
		void ask( );

		// what a look has to read, in this order.
		struct listing_t {
			std::vector< std::string > m_archives;
			file_list_t                m_files;
		};

		// looks at everything: lists it, then reads what has changed since the last time. a worker's; stop ends it early.
		void      look( const content_places_t& places, const std::atomic_bool& stop );
		listing_t list( const content_places_t& places );
		void      read( const listing_t& listing, const std::atomic_bool& stop );

		// what the last look has found so far. any thread; the worker waits meanwhile.
		using visit_fn_t = void ( * )( void* context, const content_scan_t& scan );
		void visit( visit_fn_t visit, void* context ) const;

		bool finished( ) const noexcept {
			return m_finished.load( std::memory_order_acquire );
		}

	private:
		// a file that was read before is the same while its size and time are.
		struct version_t {
			std::uint64_t m_size{ };
			std::int64_t  m_time{ };

			bool operator==( const version_t& other ) const noexcept {
				return m_size == other.m_size && m_time == other.m_time;
			}
		};

		template < typename content_t >
		struct known_t {
			version_t m_version;
			content_t m_content;
		};

		static bool version_of( const std::string& path, version_t& version );

		void open_scan( const content_places_t& places, const listing_t& listing, std::vector< unread_t > unread );
		void set_finished( bool finished );

		// false when another look was asked for since this one was: the scan isn't this one's any more. under the lock.
		bool latest( ) const noexcept {
			return m_looked + 1 == m_asked;
		}

		// one file, by its place in the scan. false when the scan isn't this look's any more.
		bool check_file( const std::string& path, std::size_t index );
		bool read_archive( const std::string& path, std::size_t index, std::size_t& room );
		void read_all( const listing_t& listing, const std::atomic_bool& stop );

		// the worker's: a whole path -> what was in it.
		std::map< std::string, known_t< std::uint32_t > >    m_known_files;
		std::map< std::string, known_t< stamp::archive_t > > m_known_archives;

		mutable std::mutex m_mutex;
		content_scan_t     m_scan;
		std::uint32_t      m_asked{ };   // looks
		std::uint32_t      m_looked{ };  // the ones that came to their end
		std::atomic_bool   m_finished{ };
	};
}
