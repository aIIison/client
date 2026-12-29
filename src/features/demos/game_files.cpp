#include "game_files.h"

#include "files.h"
#include "folders.h"
#include "modpacks/vpk.h"
#include "stock_archives.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>

namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* not_read_yet{ "not read yet" };
	}

	// -- what a demo calls a path --

	namespace {
		// path's part below folder, without the separator; false when it isn't in there. compares without case.
		bool below( const std::string& path, const std::string& folder, std::string& part ) {
			std::string start = fold_path( folder );

			while( ends_with( start, "/" ) )
				start.pop_back( );

			if( start.empty( ) || !starts_with( fold_path( path ) + "/", start + "/" ) )
				return false;

			part = path.size( ) > start.size( ) ? path.substr( start.size( ) + 1 ) : std::string{ };

			while( ends_with( part, "/" ) )
				part.pop_back( );

			return true;
		}

		// the game folder itself is ".".
		std::string joined( const std::string& folder, const std::string& name ) {
			if( name.empty( ) )
				return folder;

			return folder == "." ? name : folder + "/" + name;
		}
	}

	std::string content_places_t::name( const std::string& path ) const {
		std::string part;

		if( below( path, m_game_root, part ) )
			return part.empty( ) ? "." : part;

		if( below( path, m_client_folder, part ) )
			return joined( "client", part );

		// one of the other folders the game looks in, or the folder of one of its VPKs.
		std::vector< std::string > folders = m_mounted.m_folders;

		for( const std::string& archive : m_mounted.m_archives )
			folders.push_back( path_text( fs::u8path( archive ).parent_path( ) ) );

		for( std::size_t index = 0; index < folders.size( ); ++index ) {
			if( below( path, folders[ index ], part ) )
				return joined( "outside " + std::to_string( index + 1 ), part );
		}

		return "outside";
	}

	std::vector< stamp::mount_t > content_places_t::mounts( ) const {
		std::vector< stamp::mount_t > named;

		for( const std::string& archive : m_mounted.m_archives )
			named.push_back( { stamp::content_archive, name( archive ) } );

		for( const std::string& folder : m_mounted.m_folders )
			named.push_back( { stamp::content_folder, name( folder ) } );

		return named;
	}

	const char* read_problem( const std::string& path ) {
		std::error_code error;

		return fs::exists( fs::u8path( path ), error ) ? "the file couldn't be read" : "the file isn't on disk";
	}

	// -- listing the folders --

	namespace {
		const char* listing_problem( const std::error_code& error ) noexcept {
			const bool missing = error == std::errc::no_such_file_or_directory;

			return missing ? "the folder isn't on disk" : "the folder couldn't be opened";
		}

		// the run files below one folder and everything in it, links followed.
		class FolderWalk {
		public:
			FolderWalk( file_list_t& files, std::vector< unread_t >& unread ) : m_files{ files }, m_unread{ unread } {
			}

			void walk( const fs::path& root, const std::string& name ) {
				std::error_code error;
				m_entered = { path_text( fs::canonical( root, error ) ) };
				list( root, name, stamp::content_root );

				while( !m_open.empty( ) ) {
					const auto [ folder, folder_name ] = std::move( m_open.back( ) );
					m_open.pop_back( );
					list( folder, folder_name, stamp::content_folder );
				}
			}

		private:
			void list( const fs::path& folder, const std::string& name, stamp::content_kind_t kind ) {
				std::error_code        error;
				fs::directory_iterator entry{ folder, error }, last;

				for( ; !error && entry != last; entry.increment( error ) )
					take( *entry, joined( name, shown_name( entry->path( ) ) ) );

				if( !error )
					return;

				// one that its own folder lists is there.
				const bool root = kind == stamp::content_root;
				m_unread.push_back( { kind, name, root ? listing_problem( error ) : "the folder couldn't be opened" } );
			}

			void take( const fs::directory_entry& entry, const std::string& name ) {
				std::error_code     error;
				const fs::file_type type = entry.status( error ).type( );

				if( type == fs::file_type::directory ) {
					enter( entry, name );
					return;
				}

				if( !run_file( "/" + name ) )
					return;

				const std::string path = path_text( entry.path( ) );

				if( type == fs::file_type::not_found )
					m_unread.push_back( { stamp::content_file, name, "a link to a file that isn't on disk" } );
				else if( path.empty( ) )
					m_unread.push_back( { stamp::content_file, name, "its name isn't text" } );
				else
					m_files.emplace( name, path );
			}

			// a link may lead back to where the walk came from, so each folder is entered through one only once.
			void enter( const fs::directory_entry& entry, const std::string& name ) {
				std::error_code error;
				const bool      linked = entry.symlink_status( error ).type( ) != fs::file_type::directory;

				if( linked && !m_entered.insert( path_text( fs::canonical( entry.path( ), error ) ) ).second ) {
					m_unread.push_back( { stamp::content_folder, name, "a link to a folder that is listed already" } );
					return;
				}

				m_open.emplace_back( entry.path( ), name );
			}

			file_list_t&             m_files;
			std::vector< unread_t >& m_unread;

			std::vector< std::pair< fs::path, std::string > > m_open;     // folders to list, and their names in the demo
			std::set< std::string >                           m_entered;  // the root, and where the links led
		};

		bool same_as_one( const fs::path& folder, const std::vector< fs::path >& others ) {
			for( const fs::path& other : others ) {
				std::error_code error;

				if( fs::equivalent( folder, other, error ) )
					return true;
			}

			return false;
		}

		// the game's own folders that are on disk: portal2, its DLCs and the update.
		std::vector< fs::path > game_folders( const std::string& game_root, std::vector< unread_t >& unread ) {
			std::vector< fs::path > folders;
			std::error_code         error;
			fs::directory_iterator  entry{ fs::u8path( game_root ), error }, last;

			for( ; !error && entry != last; entry.increment( error ) ) {
				const std::string name = lowercase( shown_name( entry->path( ) ) );
				std::error_code   ignored;

				if( ( starts_with( name, "portal2" ) || name == "update" ) && entry->is_directory( ignored ) )
					folders.push_back( entry->path( ) );
			}

			if( error )
				unread.push_back( { stamp::content_root, ".", listing_problem( error ) } );

			std::sort( folders.begin( ), folders.end( ) );

			return folders;
		}
	}

	void list_folders( const content_places_t& places, file_list_t& files, std::vector< unread_t >& unread ) {
		FolderWalk              walk{ files, unread };
		std::vector< fs::path > walked;

		// what the game looks in.
		for( const std::string& folder : places.m_mounted.m_folders ) {
			walked.push_back( fs::u8path( folder ) );
			walk.walk( walked.back( ), places.name( folder ) );
		}

		// then the game's folders it doesn't: one can be mounted later.
		for( const fs::path& folder : game_folders( places.m_game_root, unread ) ) {
			if( !same_as_one( folder, walked ) )
				walk.walk( folder, shown_name( folder ) );
		}
	}

	// -- what a scan comes to --

	stamp::file_counts_t count_files( const content_scan_t& scan ) noexcept {
		stamp::file_counts_t counts;

		for( const checked_file_t& file : scan.m_files )
			++( file.m_problem ? counts.m_files_unread : counts.m_files );

		for( const unread_t& unread : scan.m_unread )
			++( unread.m_kind == stamp::content_file ? counts.m_files_unread : counts.m_folders_unread );

		for( const stamp::archive_t& archive : scan.m_archives )
			++( archive.m_whole ? counts.m_archives : counts.m_archives_unread );

		return counts;
	}

	const char* scan_result( const content_scan_t& scan ) noexcept {
		if( !scan.m_finished )
			return "unfinished";

		const stamp::file_counts_t counts = count_files( scan );

		return counts.m_files_unread + counts.m_folders_unread + counts.m_archives_unread == 0 ? "complete" : "incomplete";
	}

	// -- looking --

	void GameFiles::ask( ) {
		const std::lock_guard lock{ m_mutex };

		++m_asked;
		m_scan = { };
		set_finished( false );
	}

	void GameFiles::set_finished( bool finished ) {
		m_scan.m_finished = finished;
		m_finished.store( finished, std::memory_order_release );
	}

	void GameFiles::visit( visit_fn_t visit, void* context ) const {
		const std::lock_guard lock{ m_mutex };
		visit( context, m_scan );
	}

	void GameFiles::look( const content_places_t& places, const std::atomic_bool& stop ) {
		read( list( places ), stop );
	}

	GameFiles::listing_t GameFiles::list( const content_places_t& places ) {
		// which files are there?
		listing_t               listing;
		std::vector< unread_t > unread;
		list_folders( places, listing.m_files, unread );

		if( !places.m_mounts_known )
			unread.push_back( { stamp::content_mounts, "of the game", "the game didn't say what is mounted" } );

		// and which VPKs? without the game's word, those of the folders.
		listing.m_archives = places.m_mounted.m_archives;

		for( const auto& [ name, path ] : listing.m_files ) {
			if( !places.m_mounts_known && ends_with( lowercase( name ), "_dir.vpk" ) )
				listing.m_archives.push_back( path );
		}

		open_scan( places, listing, std::move( unread ) );

		return listing;
	}

	void GameFiles::read( const listing_t& listing, const std::atomic_bool& stop ) {
		read_all( listing, stop );

		if( stop )
			return;

		// a look that was asked for meanwhile is still to come.
		const std::lock_guard lock{ m_mutex };
		++m_looked;
		set_finished( m_looked == m_asked );
	}

	// ends early when another look was asked for: that one finds everything itself.
	void GameFiles::read_all( const listing_t& listing, const std::atomic_bool& stop ) {
		// the VPKs first: a directory is small, and says the most.
		std::size_t room  = max_entries;
		std::size_t index = 0;

		for( const std::string& archive : listing.m_archives ) {
			if( stop || !read_archive( archive, index++, room ) )
				return;
		}

		index = 0;

		for( const auto& [ name, path ] : listing.m_files ) {
			if( stop || !check_file( path, index++ ) )
				return;
		}
	}

	// everything is open until it is read.
	void GameFiles::open_scan( const content_places_t& places, const listing_t& listing, std::vector< unread_t > unread ) {
		const std::lock_guard lock{ m_mutex };

		if( !latest( ) )
			return;

		m_scan          = { };
		m_scan.m_unread = std::move( unread );

		for( const auto& [ name, path ] : listing.m_files )
			m_scan.m_files.push_back( { name, 0, not_read_yet } );

		for( const std::string& path : listing.m_archives ) {
			stamp::archive_t archive;
			archive.m_name   = places.name( path );
			archive.m_result = not_read_yet;
			m_scan.m_archives.push_back( std::move( archive ) );
		}
	}

	bool GameFiles::version_of( const std::string& path, version_t& version ) {
		std::error_code size_error, time_error;
		const fs::path  file = fs::u8path( path );

		version.m_size = fs::file_size( file, size_error );
		version.m_time = fs::last_write_time( file, time_error ).time_since_epoch( ).count( );

		return !size_error && !time_error;
	}

	bool GameFiles::check_file( const std::string& path, std::size_t index ) {
		version_t                 version;
		const bool                versioned = version_of( path, version );
		known_t< std::uint32_t >& known     = m_known_files[ path ];
		const char*               problem   = nullptr;

		if( !versioned || !( known.m_version == version ) ) {
			problem         = file_crc32( path, known.m_content ) ? nullptr : "the file couldn't be read";
			known.m_version = problem ? version_t{ } : version;
		}

		const std::lock_guard lock{ m_mutex };

		if( !latest( ) )
			return false;

		m_scan.m_files[ index ].m_crc     = known.m_content;
		m_scan.m_files[ index ].m_problem = problem;

		return true;
	}

	// -- the VPKs --

	namespace {
		// no more than this many entries are listed.
		void shorten( stamp::archive_t& archive, std::size_t most ) {
			if( archive.m_files.size( ) <= most )
				return;

			archive.m_files.resize( most );
			archive.m_whole  = false;
			archive.m_result = "INCOMPLETE, the first " + std::to_string( most ) + " entries are listed";
		}

		void read_directory( const std::string& path, stamp::archive_t& archive ) {
			if( !file_blake3( path, archive.m_hash ) ) {
				archive.m_result = read_problem( path );
				return;
			}

			std::string                         bytes;
			modpacks::vpk_header_t              header;
			std::vector< modpacks::vpk_file_t > files;

			archive.m_whole = modpacks::read_vpk_tree( path, bytes, header ) && modpacks::read_vpk_directory( bytes, files );
			archive.m_count = static_cast< std::uint32_t >( files.size( ) );

			// anybody can look up what one of the game's own has.
			if( const char* stock = stock_file( blake3_hex( archive.m_hash ) ) ) {
				archive.m_whole  = true;
				archive.m_result = std::string{ "the game's own " } + stock;
				return;
			}

			archive.m_result = archive.m_whole ? "every entry is listed" : "MALFORMED, not every entry is listed";

			for( modpacks::vpk_file_t& file : files )
				archive.m_files.push_back( { std::move( file.m_path ), file.m_crc } );
		}
	}

	bool GameFiles::read_archive( const std::string& path, std::size_t index, std::size_t& room ) {
		version_t                    version;
		const bool                   versioned = version_of( path, version );
		known_t< stamp::archive_t >& known     = m_known_archives[ path ];

		if( !versioned || !( known.m_version == version ) ) {
			known.m_content = { };
			read_directory( path, known.m_content );
			shorten( known.m_content, max_entries );
			known.m_version = known.m_content.m_hash == blake3_digest_t{ } ? version_t{ } : version;
		}

		stamp::archive_t archive = known.m_content;
		shorten( archive, room );
		room -= archive.m_files.size( );

		const std::lock_guard lock{ m_mutex };

		if( !latest( ) )
			return false;

		archive.m_name             = m_scan.m_archives[ index ].m_name;
		m_scan.m_archives[ index ] = std::move( archive );

		return true;
	}
}
