#include "modpack_scan.h"

#include "files.h"
#include "text.h"
#include "vpk.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

namespace p2sr::modpacks {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* dir_suffix{ "_dir.vpk" };
		constexpr const char* archive_suffix{ "_000.vpk" };
		// a VPK's directory lists every file it holds: a big texture pack's
		// is a few megabytes.
		constexpr std::size_t max_directory{ 64 * 1024 * 1024 };
		// one loose file, read whole while it is written into the archive.
		constexpr std::size_t max_loose_file{ 512 * 1024 * 1024 };

		std::int64_t write_stamp( const fs::directory_entry& entry, std::error_code& error ) {
			return static_cast< std::int64_t >( entry.last_write_time( error ).time_since_epoch( ).count( ) );
		}

		std::string without_suffix( const std::string& path, const char* suffix ) {
			return path.substr( 0, path.size( ) - std::char_traits< char >::length( suffix ) );
		}

		bool same_files( const std::vector< file_state_t >& left, const std::vector< loose_file_t >& right ) noexcept {
			if( left.size( ) != right.size( ) )
				return false;

			for( std::size_t index = 0; index < left.size( ); ++index ) {
				const file_state_t& file = right[ index ].m_state;
				if( left[ index ].m_path != file.m_path || left[ index ].m_size != file.m_size || left[ index ].m_stamp != file.m_stamp )
					return false;
			}

			return true;
		}

		// what a modpack's folder holds: the loose files it packs (packed_loose
		// and sound_file, each sorted) and its own VPKs' directory files, sorted.
		struct pack_files_t {
			std::vector< loose_file_t > m_loose;
			std::vector< loose_file_t > m_sounds;
			std::vector< fs::path >     m_vpks;
		};

		// one file per path: a second spelling of a path (Linux tells case
		// apart) loses.
		void sort_loose( std::vector< loose_file_t >& files ) {
			std::sort( files.begin( ), files.end( ), []( const loose_file_t& left, const loose_file_t& right ) {
				return left.m_state.m_path != right.m_state.m_path ? left.m_state.m_path < right.m_state.m_path : left.m_source < right.m_source;
			} );
			files.erase( std::unique( files.begin( ), files.end( ),
			                          []( const loose_file_t& left, const loose_file_t& right ) {
				                          return left.m_state.m_path == right.m_state.m_path;
			                          } ),
			             files.end( ) );
		}

		// a modpack may never change collision (docs/decisions.md): a .phy
		// anywhere in it, loose or in a VPK, refuses the whole pack. keeps the
		// first in path order, so the page names the same file every scan.
		bool phy_file( const std::string& path ) noexcept {
			return ends_with( path, ".phy" );
		}

		void refuse_phy( pack_info_t& info, const std::string& path ) {
			if( info.m_refused_file.empty( ) || path < info.m_refused_file )
				info.m_refused_file = path;
		}

		pack_files_t list_pack( const fs::path& folder, pack_info_t& info ) {
			pack_files_t    files;
			std::error_code error;
			for( fs::recursive_directory_iterator it{ folder, fs::directory_options::skip_permission_denied, error }, end; !error && it != end; it.increment( error ) ) {
				if( !it->is_regular_file( error ) )
					continue;

				const std::string relative = it->path( ).lexically_relative( folder ).generic_u8string( );
				const std::string path     = normalize_path( relative.c_str( ) );
				const bool        at_root  = path.find( '/' ) == std::string::npos;
				if( phy_file( path ) )
					refuse_phy( info, path );
				if( at_root ) {
					// the modpack's own VPKs; its archives come with them, and
					// anything else at the top (a readme) isn't game content.
					if( ends_with( path, dir_suffix ) )
						files.m_vpks.push_back( it->path( ) );
					continue;
				}
				const bool sound = sound_file( path );
				if( !sound && !packed_loose( path ) ) {
					++info.m_unused;
					continue;
				}

				std::error_code stamp_error;
				loose_file_t    file{ relative, { path, it->file_size( stamp_error ), write_stamp( *it, stamp_error ) } };
				if( !stamp_error )
					( sound ? files.m_sounds : files.m_loose ).push_back( std::move( file ) );
			}

			sort_loose( files.m_loose );
			sort_loose( files.m_sounds );
			std::sort( files.m_vpks.begin( ), files.m_vpks.end( ) );
			for( const loose_file_t& file : files.m_loose ) {
				if( model_file( file.m_state.m_path ) )
					++info.m_models;
				else
					++info.m_materials;
			}
			info.m_sounds = files.m_sounds.size( );
			info.m_vpks   = files.m_vpks.size( );

			return files;
		}

		// a modpack's own VPK, as the game will see it.
		bool read_pack_vpk( const std::string& pack, const fs::path& directory, mount_t& mount, std::string& error ) {
			const std::string         path = directory.generic_u8string( );
			std::string               bytes;
			std::error_code           stamp_error;
			const fs::directory_entry entry{ directory, stamp_error };
			std::vector< vpk_file_t > files;
			if( !read_file( path, bytes, max_directory ) || !read_vpk_directory( bytes, files ) ) {
				error = directory.filename( ).u8string( ) + " isn't a VPK the game reads";
				return false;
			}

			mount           = { };
			mount.m_pack    = pack;
			mount.m_base    = without_suffix( path, dir_suffix );
			mount.m_streams = true;
			// a changed VPK at the same place mounts again.
			mount.m_stamp = write_stamp( entry, stamp_error ) ^ static_cast< std::int64_t >( bytes.size( ) );
			for( const vpk_file_t& file : files )
				mount.m_files.push_back( { file.m_path, file.m_size, file.m_crc } );
			std::sort( mount.m_files.begin( ), mount.m_files.end( ), []( const file_state_t& left, const file_state_t& right ) {
				return left.m_path < right.m_path;
			} );

			return true;
		}

		// the cache's files that belong to no mount in keep: VPKs built for
		// a state that is gone.
		void clean_cache( const fs::path& cache, const std::vector< const std::vector< mount_t >* >& keep ) {
			std::error_code error;
			for( fs::directory_iterator it{ cache, error }, end; !error && it != end; it.increment( error ) ) {
				const std::string path = it->path( ).generic_u8string( );
				std::string       base;
				if( ends_with( path, dir_suffix ) )
					base = without_suffix( path, dir_suffix );
				else if( ends_with( path, archive_suffix ) )
					base = without_suffix( path, archive_suffix );

				bool kept = false;
				for( const std::vector< mount_t >* mounts : keep )
					kept = kept || std::any_of( mounts->begin( ), mounts->end( ), [ &base ]( const mount_t& mount ) {
						       return mount.m_built && mount.m_base == base;
					       } );
				if( !kept ) {
					std::error_code ignored;
					fs::remove( it->path( ), ignored );
				}
			}
		}
	}

	std::vector< std::string > find_packs( const std::string& folder ) {
		std::vector< std::string > names;
		std::error_code            error;
		for( fs::directory_iterator it{ fs::u8path( folder ), error }, end; !error && it != end; it.increment( error ) ) {
			std::error_code   type_error;
			const std::string name = it->path( ).filename( ).u8string( );
			if( it->is_directory( type_error ) && valid_pack_name( name ) )
				names.push_back( name );
		}
		std::sort( names.begin( ), names.end( ) );

		return names;
	}

	bool build_vpk( const std::string& folder, const std::vector< loose_file_t >& files, const std::string& base, std::string& error ) {
		const fs::path archive_path   = fs::u8path( base + archive_suffix );
		const fs::path directory_path = fs::u8path( base + dir_suffix );
		const auto     fail           = [ & ]( std::string why ) {
            std::error_code ignored;
            fs::remove( archive_path, ignored );
            fs::remove( directory_path, ignored );
            error = std::move( why );
            return false;
		};

		std::vector< vpk_file_t > entries;
		{
			std::ofstream archive{ archive_path, std::ios::binary | std::ios::trunc };
			if( !archive )
				return fail( "the cache folder can't be written" );

			std::uint64_t offset{ };
			std::string   bytes;
			for( const loose_file_t& file : files ) {
				if( !read_file( folder + "/" + file.m_source, bytes, max_loose_file ) )
					return fail( file.m_source + " can't be read" );
				if( offset + bytes.size( ) > std::numeric_limits< std::uint32_t >::max( ) )
					return fail( "its loose files are more than 4 GB" );

				entries.push_back( { file.m_state.m_path, crc32( bytes.data( ), bytes.size( ) ), static_cast< std::uint32_t >( bytes.size( ) ), static_cast< std::uint32_t >( offset ) } );
				archive.write( bytes.data( ), static_cast< std::streamsize >( bytes.size( ) ) );
				offset += bytes.size( );
			}
			archive.flush( );
			if( !archive )
				return fail( "the cache folder can't be written" );
		}

		const std::string directory = write_vpk_directory( entries );
		if( directory.empty( ) )
			return fail( "a file's path is too long for a VPK" );
		if( !write_file( directory_path.u8string( ), directory ) )
			return fail( "the cache folder can't be written" );

		return true;
	}

	namespace {
		// the VPK the client builds from one modpack's loose files (its
		// materials and models, or its sounds: streams), the one mounted
		// now when they are unchanged; appended to mounts.
		void mount_loose( const scan_job_t& job, const fs::path& folder, const fs::path& cache, const std::vector< loose_file_t >& files, bool streams, pack_info_t& info,
		                  scan_result_t& result ) {
			if( files.empty( ) )
				return;

			const auto built = std::find_if( job.m_mounted.begin( ), job.m_mounted.end( ), [ & ]( const mount_t& mount ) {
				return mount.m_built && mount.m_streams == streams && mount.m_pack == info.m_name && same_files( mount.m_files, files );
			} );
			mount_t    mount;
			if( built != job.m_mounted.end( ) ) {
				mount = *built;
			} else {
				mount.m_pack    = info.m_name;
				mount.m_built   = true;
				mount.m_streams = streams;
				mount.m_stamp   = ++result.m_generation;
				mount.m_base    = ( cache / fs::u8path( info.m_name + "_" + std::to_string( mount.m_stamp ) ) ).generic_u8string( );
				for( const loose_file_t& file : files )
					mount.m_files.push_back( file.m_state );
				if( !build_vpk( folder.generic_u8string( ), files, mount.m_base, info.m_error ) )
					mount.m_files.clear( );
			}
			if( mount.m_files.empty( ) )
				return;

			for( const file_state_t& file : mount.m_files )
				info.m_bytes += file.m_size;
			result.m_mounts.push_back( std::move( mount ) );
		}
	}

	scan_result_t scan( const scan_job_t& job ) {
		scan_result_t result;
		result.m_generation = job.m_generation;

		const fs::path  packs = fs::u8path( job.m_packs_folder );
		const fs::path  cache = fs::u8path( job.m_cache_folder );
		std::error_code error;
		fs::create_directories( packs, error );
		fs::create_directories( cache, error );
		if( error ) {
			result.m_error = "the modpacks folder can't be made: " + error.message( );
			return result;
		}

		result.m_order = merge_order( job.m_order, find_packs( job.m_packs_folder ) );
		for( const pack_order_t& pack : result.m_order ) {
			pack_info_t info;
			info.m_name               = pack.m_name;
			info.m_enabled            = pack.m_enabled;
			const fs::path     folder = packs / fs::u8path( pack.m_name );
			const pack_files_t files  = list_pack( folder, info );

			// its own VPKs, read for a pack that is off too: the page shows
			// a refusal before the pack is switched on.
			std::string            ignored;
			const bool             mounting = pack.m_enabled && !job.m_list_only;
			std::vector< mount_t > vpks;
			for( const fs::path& directory : files.m_vpks ) {
				mount_t mount;
				if( !read_pack_vpk( pack.m_name, directory, mount, mounting ? info.m_error : ignored ) )
					continue;

				for( const file_state_t& file : mount.m_files )
					if( phy_file( file.m_path ) )
						refuse_phy( info, file.m_path );
				vpks.push_back( std::move( mount ) );
			}
			if( !info.m_refused_file.empty( ) )
				info.m_refusal = std::string{ refusal_reason } + ": " + info.m_refused_file;
			if( !mounting || !info.m_refusal.empty( ) ) {
				result.m_packs.push_back( std::move( info ) );
				continue;
			}

			// its loose files first: they win over its own VPKs, so a file
			// being edited shows over the packed one. the sounds in a VPK of
			// their own, so an edited material never takes out a VPK a sound
			// may stream from.
			mount_loose( job, folder, cache, files.m_loose, false, info, result );
			mount_loose( job, folder, cache, files.m_sounds, true, info, result );

			for( mount_t& mount : vpks ) {
				for( const file_state_t& file : mount.m_files )
					info.m_bytes += file.m_size;
				result.m_mounts.push_back( std::move( mount ) );
			}
			result.m_packs.push_back( std::move( info ) );
		}

		// what is mounted now stays until the game thread takes it out.
		clean_cache( cache, { &job.m_mounted, &result.m_mounts } );

		return result;
	}
}
