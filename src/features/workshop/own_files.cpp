#include "own_files.h"

#include "board.h"
#include "bspfile.h"
#include "files.h"
#include "folders.h"
#include "map_files.h"
#include "text.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::workshop {
	namespace {
		namespace fs = std::filesystem;

		// the engine's server keeps 63 characters of a map's name, its folders included.
		constexpr std::size_t longest_name{ 63 };

		// Windows opens a device for these, whatever comes after them.
		bool device_name( const std::string& name ) {
			const std::string low = lowercase( name );

			for( const char* device : { "con", "prn", "aux", "nul" } ) {
				if( low == device )
					return true;
			}

			const bool port = starts_with( low, "com" ) || starts_with( low, "lpt" );
			return port && low.size( ) == 4 && decimal_digit( low[ 3 ] );
		}

		fs::path downloading_folder( const std::string& folder ) {
			return fs::u8path( folder ) / "downloading";
		}

		fs::path map_path( const std::string& folder, const std::string& map ) {
			return fs::u8path( folder ) / "maps" / fs::u8path( map + ".bsp" );
		}

		// whether the file starts like a map this engine loads.
		bool playable_map( const fs::path& path ) {
			// only the numbers in front of its parts.
			constexpr std::size_t numbers{ offsetof( sdk::BSPHeader_t, lumps ) };

			std::string bytes;
			if( !read_file_part( path_text( path ), 0, numbers, bytes ) || bytes.size( ) != numbers )
				return false;

			sdk::BSPHeader_t header{ };
			std::memcpy( &header, bytes.data( ), numbers );

			return header.ident == sdk::IDBSPHEADER && header.m_nVersion >= sdk::MINBSPVERSION &&
			       header.m_nVersion <= sdk::BSPVERSION;
		}

		// null, or what is wrong with what Steam wrote.
		const char* check_part( const fs::path& part, std::uint64_t expected ) {
			std::error_code     error;
			const std::uint64_t size = fs::file_size( part, error );

			if( error || size == 0 || ( expected != 0 && size != expected ) )
				return "The download didn't arrive whole";

			return playable_map( part ) ? nullptr : "This isn't a map the game can load";
		}

		// the file, the picture beside it, and their folder, which only goes when it is empty. false when the file is
		// still there.
		bool delete_map_file( const fs::path& file ) {
			std::error_code error;
			fs::remove( file, error );

			if( fs::exists( file, error ) || error )
				return false;

			// listed first: a folder that changes while it is read may skip a file.
			std::vector< fs::path > pictures;
			const fs::path          folder = file.parent_path( );
			fs::directory_iterator  entry{ folder, error };

			for( const fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
				if( picture_file( entry->path( ) ) )
					pictures.push_back( entry->path( ) );
			}

			for( const fs::path& picture : pictures )
				fs::remove( picture, error );

			fs::remove( folder, error );

			return true;
		}

		bool move_in_place( const fs::path& part, const fs::path& place ) {
			std::error_code error;
			fs::create_directories( place.parent_path( ), error );
			fs::rename( part, place, error );

			return !error;
		}
	}

	std::string own_map_name( std::uint64_t number, const std::string& steam_file ) {
		const std::string folder = "workshop/" + std::to_string( number ) + '/';

		// the last part, without its ending.
		std::string name = steam_file.substr( steam_file.find_last_of( "/\\" ) + 1 );
		if( name.size( ) >= 4 && equal_without_case( name.c_str( ) + name.size( ) - 4, ".bsp" ) )
			name.resize( name.size( ) - 4 );

		// the stock game turns spaces into '_' too, and a dot would cut the name in the map command.
		for( char& character : name ) {
			if( !letter_or_digit( character ) && character != '-' )
				character = '_';
		}

		name.resize( std::min( name.size( ), longest_name - folder.size( ) ) );

		return folder + ( name.empty( ) || device_name( name ) ? "map" : name );
	}

	std::string part_file( const std::string& folder, std::uint64_t number, std::uint32_t download ) {
		return folder + "/downloading/" + std::to_string( number ) + '_' + std::to_string( download ) + ".part";
	}

	std::string part_picture( const std::string& folder, std::uint64_t number ) {
		return folder + "/downloading/" + std::to_string( number ) + ".jpg";
	}

	const char* prepare_download( const std::string& folder, std::uint64_t size ) {
		clear_downloads( folder );

		std::error_code error;
		const fs::path  downloading = downloading_folder( folder );
		fs::create_directories( downloading, error );

		if( error )
			return "The client's workshop folder can't be written to";

		// a disk that doesn't say is tried.
		const fs::space_info space = fs::space( downloading, error );

		if( !error && space.available / copies_of_a_map < size )
			return "There isn't enough free space on the disk";

		return nullptr;
	}

	const char* finish_download( const finished_file_t& file ) {
		const fs::path part    = fs::u8path( file.m_part );
		const fs::path place   = map_path( file.m_folder, file.m_map );
		const char*    problem = check_part( part, file.m_size );

		if( !problem && !move_in_place( part, place ) )
			problem = "The map couldn't be saved";

		if( problem ) {
			clear_downloads( file.m_folder );
			return problem;
		}

		// its picture, named as the game names it. a map is fine without one.
		const std::uint64_t number  = map_number( file.m_map.c_str( ) );
		const fs::path      picture = fs::u8path( part_picture( file.m_folder, number ) );
		std::error_code     error;

		if( fs::exists( picture, error ) )
			move_in_place( picture, place.parent_path( ) / ( "thumb" + std::to_string( file.m_item ) + ".jpg" ) );

		mark_played( file.m_folder, file.m_map );
		keep_within( file.m_folder, file.m_limit, file.m_map, file.m_playing );

		return nullptr;
	}

	void clear_downloads( const std::string& folder ) {
		std::error_code        error;
		fs::directory_iterator files{ downloading_folder( folder ), error };

		// one Steam still writes can't go yet; the others do.
		for( ; !error && files != fs::directory_iterator{ }; files.increment( error ) ) {
			std::error_code busy;
			fs::remove( files->path( ), busy );
		}

		fs::remove( downloading_folder( folder ), error );
	}

	void keep_within( const std::string& folder, std::uint64_t limit, const std::string& added,
	                  const std::string& playing ) {
		std::vector< leaderboard::cached_file_t > files;

		for( const found_map_t& map : find_map_files( folder, std::atomic_bool{ false } ) ) {
			// these two stay, and take their part of the room.
			if( equal_without_case( map.m_file, added.c_str( ) ) || equal_without_case( map.m_file, playing.c_str( ) ) ) {
				limit -= std::min( limit, static_cast< std::uint64_t >( map.m_size ) );
				continue;
			}

			// one that can't be read now is left alone.
			std::error_code error;
			const auto      used = fs::last_write_time( fs::u8path( map.m_path ), error );
			if( error )
				continue;

			leaderboard::cached_file_t file{ };
			file.m_path = map.m_path;
			file.m_size = static_cast< std::uint64_t >( map.m_size );
			file.m_used = static_cast< std::int64_t >( used.time_since_epoch( ).count( ) );
			files.push_back( std::move( file ) );
		}

		for( const std::string& path : leaderboard::files_to_evict( std::move( files ), limit, { } ) )
			delete_map_file( fs::u8path( path ) );
	}

	bool delete_map( const std::string& folder, const std::string& map ) {
		// nothing but such a name leads into the maps' own folders.
		return plain_map_name( map.c_str( ) ) && delete_map_file( map_path( folder, map ) );
	}

	void mark_played( const std::string& folder, const std::string& map ) {
		std::error_code error;
		fs::last_write_time( map_path( folder, map ), fs::file_time_type::clock::now( ), error );
	}
}
