#include "modpack_scan.h"

#include "files.h"
#include "blake3.h"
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
				if( left[ index ].m_path != file.m_path || left[ index ].m_size != file.m_size ||
				    left[ index ].m_stamp != file.m_stamp )
					return false;
			}

			return true;
		}

		// one of a modpack's own VPKs, in its folder's top: a directory file
		// <name>_dir.vpk with its archives <name>_000.vpk and on, or a single
		// file VPK <name>.vpk that holds its tree and its data.
		struct pack_vpk_t {
			fs::path                m_file;  // the directory file, or the single file
			std::vector< fs::path > m_archives;
			bool                    m_single{ };
		};

		// what a modpack's folder holds: the loose files it packs (packed_loose
		// and sound_file, each sorted), its own VPKs, sorted, and every file
		// in it for its manifest: the path as normalize_path spells
		// it, and where it is.
		struct pack_files_t {
			std::vector< loose_file_t >                       m_loose;
			std::vector< loose_file_t >                       m_sounds;
			std::vector< pack_vpk_t >                         m_vpks;
			std::vector< std::pair< std::string, fs::path > > m_all;
		};

		// "<name>_000.vpk" to "<name>": an archive of a directory file's
		// set; empty for any other name.
		std::string archive_base( const std::string& path ) {
			constexpr std::size_t number_length{ 8 };  // "_000.vpk"
			if( path.size( ) <= number_length || !ends_with( path, ".vpk" ) )
				return { };

			const std::size_t at = path.size( ) - number_length;
			if( path[ at ] != '_' )
				return { };
			for( std::size_t digit = at + 1; digit < at + 4; ++digit )
				if( path[ digit ] < '0' || path[ digit ] > '9' )
					return { };

			return path.substr( 0, at );
		}

		bool has_file( const std::vector< std::pair< std::string, fs::path > >& files, const std::string& path ) {
			return std::any_of( files.begin( ), files.end( ),
			                    [ &path ]( const auto& file ) { return file.first == path; } );
		}

		// the VPKs among a modpack's top files (paths as normalize_path
		// spells them, with where they are): every directory file with its
		// archives, and every other .vpk alone. an archive without its
		// directory file is a single file VPK of that name.
		std::vector< pack_vpk_t > group_vpks( std::vector< std::pair< std::string, fs::path > > files ) {
			std::sort( files.begin( ), files.end( ) );
			std::vector< pack_vpk_t > vpks;
			for( const auto& [ path, where ] : files ) {
				if( ends_with( path, dir_suffix ) ) {
					pack_vpk_t vpk;
					vpk.m_file             = where;
					const std::string base = without_suffix( path, dir_suffix );
					for( const auto& [ other, other_where ] : files )
						if( archive_base( other ) == base )
							vpk.m_archives.push_back( other_where );
					vpks.push_back( std::move( vpk ) );
				} else if( const std::string base = archive_base( path );
				           base.empty( ) || !has_file( files, base + dir_suffix ) ) {
					vpks.push_back( { where, { }, true } );
				}
			}

			return vpks;
		}

		// one file per path: a second spelling of a path (Linux tells case
		// apart) loses.
		void sort_loose( std::vector< loose_file_t >& files ) {
			std::sort( files.begin( ), files.end( ), []( const loose_file_t& left, const loose_file_t& right ) {
				return left.m_state.m_path != right.m_state.m_path ? left.m_state.m_path < right.m_state.m_path
				                                                   : left.m_source < right.m_source;
			} );
			files.erase( std::unique( files.begin( ), files.end( ),
			                          []( const loose_file_t& left, const loose_file_t& right ) {
				                          return left.m_state.m_path == right.m_state.m_path;
			                          } ),
			             files.end( ) );
		}

		// a modpack loads in Run mode without approval only while every
		// file it supplies is a texture on the allowed list: its
		// loose files in the game's layout and the files in all its VPKs,
		// together. keeps the first other one in path order, so the page
		// names the same file every scan.
		void note_file( pack_info_t& info, const std::string& path ) {
			if( !allowed_texture( path ) && ( info.m_unlisted.empty( ) || path < info.m_unlisted ) )
				info.m_unlisted = path;
			if( physics_file( path ) && ( info.m_physics_file.empty( ) || path < info.m_physics_file ) )
				info.m_physics_file = path;
		}

		pack_files_t list_pack( const fs::path& folder, pack_info_t& info ) {
			pack_files_t                                      files;
			std::vector< std::pair< std::string, fs::path > > top_vpks;
			std::error_code                                   error;
			for( fs::recursive_directory_iterator it{ folder, fs::directory_options::skip_permission_denied, error },
			     end;
			     !error && it != end; it.increment( error ) ) {
				if( !it->is_regular_file( error ) )
					continue;

				const std::string relative = it->path( ).lexically_relative( folder ).generic_u8string( );
				const std::string path     = normalize_path( relative.c_str( ) );
				const bool        at_root  = path.find( '/' ) == std::string::npos;
				files.m_all.emplace_back( path, it->path( ) );
				if( at_root ) {
					// the modpack's own VPKs; anything else at the top (a
					// readme) isn't game content.
					if( ends_with( path, ".vpk" ) )
						top_vpks.emplace_back( path, it->path( ) );
					continue;
				}
				note_file( info, path );
				const bool sound = sound_file( path );
				if( !sound && !packed_loose( path ) ) {
					++info.m_unused;
					continue;
				}

				std::error_code stamp_error;
				loose_file_t file{ relative, { path, it->file_size( stamp_error ), write_stamp( *it, stamp_error ) } };
				if( !stamp_error )
					( sound ? files.m_sounds : files.m_loose ).push_back( std::move( file ) );
			}

			sort_loose( files.m_loose );
			sort_loose( files.m_sounds );
			files.m_vpks = group_vpks( std::move( top_vpks ) );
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

		// whether a VPK at the top of the modpacks folder (its name as
		// normalize_path spells it) is a modpack of its own: a
		// directory file, or a single file VPK. an archive of a directory
		// file there belongs to that file's modpack. top holds every top
		// file's name, spelled the same way.
		bool vpk_pack( const std::string& path, const std::vector< std::string >& top ) {
			if( !ends_with( path, ".vpk" ) )
				return false;
			const std::string base = archive_base( path );
			return base.empty( ) || std::find( top.begin( ), top.end( ), base + dir_suffix ) == top.end( );
		}

		// a modpack that is one VPK at the top of the modpacks folder: the
		// file, with its archives next to it when it is a directory file.
		pack_files_t list_vpk_pack( const fs::path& packs, const fs::path& file, pack_info_t& info ) {
			const std::string path = normalize_path( file.filename( ).u8string( ).c_str( ) );
			std::vector< std::pair< std::string, fs::path > > top_vpks{ { path, file } };
			if( ends_with( path, dir_suffix ) ) {
				const std::string base = without_suffix( path, dir_suffix );
				std::error_code   error;
				for( fs::directory_iterator it{ packs, error }, end; !error && it != end; it.increment( error ) ) {
					std::error_code   type_error;
					const std::string other = normalize_path( it->path( ).filename( ).u8string( ).c_str( ) );
					if( it->is_regular_file( type_error ) && archive_base( other ) == base )
						top_vpks.emplace_back( other, it->path( ) );
				}
			}

			pack_files_t files;
			files.m_all  = top_vpks;
			files.m_vpks = group_vpks( std::move( top_vpks ) );
			info.m_vpks  = files.m_vpks.size( );
			return files;
		}

		// a VPK's header and tree, and none of its data: a single file VPK
		// holds its data after the tree.
		bool read_vpk_tree( const fs::path& path, std::string& bytes, vpk_header_t& header ) {
			std::ifstream file{ path, std::ios::binary };
			bytes.assign( vpk_header_max, '\0' );
			file.read( bytes.data( ), static_cast< std::streamsize >( bytes.size( ) ) );
			bytes.resize( static_cast< std::size_t >( file.gcount( ) ) );
			if( !read_vpk_header( bytes, header ) || header.m_tree_size > max_directory )
				return false;

			const std::size_t length = header.m_size + header.m_tree_size;
			const std::size_t had    = bytes.size( );
			if( length > had ) {
				bytes.resize( length );
				file.read( bytes.data( ) + had, static_cast< std::streamsize >( length - had ) );
				if( static_cast< std::size_t >( file.gcount( ) ) != length - had )
					return false;
			}

			return true;
		}

		// a modpack's own VPK, as the game will see it: what it holds, and a
		// stamp that changes when any of its files does. error says why the
		// game can't mount it; it may still be read (what it holds decides
		// whether Run mode needs the pack approved).
		bool read_pack_vpk( const std::string& pack, const pack_vpk_t& vpk, mount_t& mount, std::string& error ) {
			const std::string         name = vpk.m_file.filename( ).u8string( );
			std::string               bytes;
			vpk_header_t              header;
			std::vector< vpk_file_t > files;
			if( !read_vpk_tree( vpk.m_file, bytes, header ) || !read_vpk_directory( bytes, files ) ) {
				error = name + " isn't a VPK the game reads";
				return false;
			}
			if( header.m_version != 1 )
				error = name + " is a version " + std::to_string( header.m_version ) +
				        " VPK: the game reads version 1 only";

			mount           = { };
			mount.m_pack    = pack;
			mount.m_source  = vpk.m_file.generic_u8string( );
			mount.m_streams = true;
			// a changed VPK mounts again, from a new copy.
			mount.m_stamp = static_cast< std::int64_t >( bytes.size( ) );
			std::vector< fs::path > parts{ vpk.m_file };
			parts.insert( parts.end( ), vpk.m_archives.begin( ), vpk.m_archives.end( ) );
			for( const fs::path& part : parts ) {
				std::error_code           stamp_error;
				const fs::directory_entry entry{ part, stamp_error };
				const auto                size = entry.file_size( stamp_error );
				mount.m_stamp                  = mount.m_stamp * 31 + write_stamp( entry, stamp_error ) +
				                static_cast< std::int64_t >( stamp_error ? 0 : size );
			}
			for( const vpk_file_t& file : files )
				mount.m_files.push_back( { file.m_path, file.m_size, file.m_crc } );
			std::sort(
			    mount.m_files.begin( ), mount.m_files.end( ),
			    []( const file_state_t& left, const file_state_t& right ) { return left.m_path < right.m_path; } );

			return true;
		}

		// a copy, noted in made whether it worked or not.
		bool copy_noted( const fs::path& from, const std::string& to, std::vector< fs::path >& made ) {
			std::error_code error;
			made.push_back( fs::u8path( to ) );
			return fs::copy_file( from, made.back( ), fs::copy_options::overwrite_existing, error ) && !error;
		}

		// a modpack's own VPK is mounted from a copy in the cache, never
		// where it is: the file system keeps its files open and reads them
		// by the tree it read when it was mounted, so the modpack's file can
		// be changed or deleted while the game runs. the copy of a VPK
		// mounted now is used again while it is unchanged. false, with
		// error set and nothing left behind, when a file can't be copied.
		bool copy_pack_vpk( const scan_job_t& job, const fs::path& cache, const pack_vpk_t& vpk, mount_t& mount,
		                    scan_result_t& result, std::string& error ) {
			const auto copied =
			    std::find_if( job.m_mounted.begin( ), job.m_mounted.end( ), [ & ]( const mount_t& mounted ) {
				    return mounted.m_built && mounted.m_source == mount.m_source && mounted.m_stamp == mount.m_stamp &&
				           mounted.m_pack == mount.m_pack;
			    } );
			if( copied != job.m_mounted.end( ) ) {
				mount = *copied;
				return true;
			}

			const std::string base =
			    ( cache / fs::u8path( mount.m_pack + "_" + std::to_string( ++result.m_generation ) ) )
			        .generic_u8string( );
			std::vector< fs::path > made;
			bool                    ok = true;
			if( vpk.m_single ) {
				mount.m_base = base + ".vpk";
				ok           = copy_noted( vpk.m_file, mount.m_base, made );
			} else {
				mount.m_base = base;
				ok           = copy_noted( vpk.m_file, base + dir_suffix, made );
				// "_000.vpk" and on, as the directory's tree numbers them.
				for( const fs::path& archive : vpk.m_archives ) {
					const std::string name = normalize_path( archive.filename( ).u8string( ).c_str( ) );
					ok                     = ok && copy_noted( archive,
					                                           base + name.substr( name.size( ) -
					                                                               std::char_traits< char >::length( archive_suffix ) ),
					                                           made );
				}
			}
			if( !ok ) {
				for( const fs::path& path : made ) {
					std::error_code ignored;
					fs::remove( path, ignored );
				}
				error = vpk.m_file.filename( ).u8string( ) + " couldn't be copied into the cache folder";
				return false;
			}

			mount.m_built = true;
			return true;
		}

		// a file's BLAKE3 hash, as hex: the last scan's while its size and write time are
		// the same, else read now. kept in result for the next scan; empty
		// when it can't be read.
		std::string cached_hash( const scan_job_t& job, const fs::path& file, scan_result_t& result ) {
			std::error_code           error;
			const fs::directory_entry entry{ file, error };
			hashed_file_t hashed{ file.generic_u8string( ), entry.file_size( error ), write_stamp( entry, error ), {} };
			if( error )
				return { };

			const auto found = std::lower_bound(
			    job.m_hashes.begin( ), job.m_hashes.end( ), hashed.m_file,
			    []( const hashed_file_t& left, const std::string& right ) { return left.m_file < right; } );
			if( found != job.m_hashes.end( ) && found->m_file == hashed.m_file && found->m_size == hashed.m_size &&
			    found->m_stamp == hashed.m_stamp )
				hashed.m_hash = found->m_hash;
			else if( blake3_digest_t digest{ }; file_blake3( hashed.m_file, digest ) )
				hashed.m_hash = blake3_hex( digest );
			else
				return { };

			result.m_hashes.push_back( hashed );
			return hashed.m_hash;
		}

		// a mounted modpack's manifest and whether it is approved.
		void check_approval( const scan_job_t& job, const pack_files_t& files, pack_info_t& info,
		                     scan_result_t& result ) {
			for( const auto& [ path, where ] : files.m_all )
				info.m_manifest.push_back( { path, cached_hash( job, where, result ) } );
			std::sort( info.m_manifest.begin( ), info.m_manifest.end( ),
			           []( const manifest_file_t& left, const manifest_file_t& right ) {
				           return left.m_path < right.m_path;
			           } );
			info.m_manifest_hash = manifest_hash( info.m_manifest );
			info.m_approved = approved( job.m_approved_list ? job.m_approved_list : approved_modpacks( ), info.m_name,
			                            info.m_manifest, info.m_approval );
		}

		// a file in the cache belongs to a mount at base: base itself (a
		// single file VPK), base_dir.vpk or one of its archives.
		bool cache_file_of( const std::string& path, const std::string& base ) {
			if( path == base )
				return true;
			if( path.compare( 0, base.size( ), base ) != 0 )
				return false;

			const std::string rest = path.substr( base.size( ) );
			return rest == dir_suffix || ( rest.size( ) == std::char_traits< char >::length( archive_suffix ) &&
			                               archive_base( "x" + rest ) == "x" );
		}

		// the cache's files that belong to no mount in keep: VPKs built for
		// a state that is gone.
		void clean_cache( const fs::path& cache, const std::vector< const std::vector< mount_t >* >& keep ) {
			std::error_code error;
			for( fs::directory_iterator it{ cache, error }, end; !error && it != end; it.increment( error ) ) {
				const std::string path = it->path( ).generic_u8string( );
				bool              kept = false;
				for( const std::vector< mount_t >* mounts : keep )
					kept = kept || std::any_of( mounts->begin( ), mounts->end( ), [ &path ]( const mount_t& mount ) {
						       return mount.m_built && cache_file_of( path, mount.m_base );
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
		std::vector< std::pair< std::string, std::string > >
		                files;  // a top file's name as normalize_path spells it, and on disk
		std::error_code error;
		for( fs::directory_iterator it{ fs::u8path( folder ), error }, end; !error && it != end;
		     it.increment( error ) ) {
			std::error_code   type_error;
			const std::string name = it->path( ).filename( ).u8string( );
			if( !valid_pack_name( name ) )
				continue;
			if( it->is_directory( type_error ) )
				names.push_back( name );
			else if( it->is_regular_file( type_error ) )
				files.emplace_back( normalize_path( name.c_str( ) ), name );
		}

		// a VPK at the top is a modpack too, named as the file is.
		std::vector< std::string > top;
		for( const auto& file : files )
			top.push_back( file.first );
		for( const auto& [ path, name ] : files )
			if( vpk_pack( path, top ) )
				names.push_back( name );
		std::sort( names.begin( ), names.end( ) );

		return names;
	}

	namespace {
		// build_vpk's two files; false, with error set, when one can't be written.
		bool write_vpk( const std::string& folder, const std::vector< loose_file_t >& files,
		                const fs::path& archive_path, const fs::path& directory_path, std::string& error ) {
			std::vector< vpk_file_t > entries;
			{
				std::ofstream archive{ archive_path, std::ios::binary | std::ios::trunc };
				if( !archive ) {
					error = "the cache folder can't be written";
					return false;
				}

				std::uint64_t offset{ };
				std::string   bytes;
				for( const loose_file_t& file : files ) {
					if( !read_file( folder + "/" + file.m_source, bytes, max_loose_file ) ) {
						error = file.m_source + " can't be read";
						return false;
					}
					if( offset + bytes.size( ) > std::numeric_limits< std::uint32_t >::max( ) ) {
						error = "its loose files are more than 4 GB";
						return false;
					}

					entries.push_back( { file.m_state.m_path, crc32( bytes.data( ), bytes.size( ) ),
					                     static_cast< std::uint32_t >( bytes.size( ) ),
					                     static_cast< std::uint32_t >( offset ) } );
					archive.write( bytes.data( ), static_cast< std::streamsize >( bytes.size( ) ) );
					offset += bytes.size( );
				}
				archive.flush( );
				if( !archive ) {
					error = "the cache folder can't be written";
					return false;
				}
			}

			const std::string directory = write_vpk_directory( entries );
			if( directory.empty( ) ) {
				error = "a file's path is too long for a VPK";
				return false;
			}
			if( !write_file( directory_path.u8string( ), directory ) ) {
				error = "the cache folder can't be written";
				return false;
			}

			return true;
		}
	}

	bool build_vpk( const std::string& folder, const std::vector< loose_file_t >& files, const std::string& base,
	                std::string& error ) {
		const fs::path archive_path   = fs::u8path( base + archive_suffix );
		const fs::path directory_path = fs::u8path( base + dir_suffix );
		if( write_vpk( folder, files, archive_path, directory_path, error ) )
			return true;

		std::error_code ignored;
		fs::remove( archive_path, ignored );
		fs::remove( directory_path, ignored );
		return false;
	}

	namespace {
		// the VPK the client builds from one modpack's loose files (its
		// materials and models, or its sounds: streams), the one mounted
		// now when they are unchanged; appended to mounts.
		void mount_loose( const scan_job_t& job, const fs::path& folder, const fs::path& cache,
		                  const std::vector< loose_file_t >& files, bool streams, pack_info_t& info,
		                  scan_result_t& result ) {
			if( files.empty( ) )
				return;

			const auto built =
			    std::find_if( job.m_mounted.begin( ), job.m_mounted.end( ), [ & ]( const mount_t& mount ) {
				    return mount.m_built && mount.m_source.empty( ) && mount.m_streams == streams &&
				           mount.m_pack == info.m_name && same_files( mount.m_files, files );
			    } );
			mount_t mount;
			if( built != job.m_mounted.end( ) ) {
				mount = *built;
			} else {
				mount.m_pack    = info.m_name;
				mount.m_built   = true;
				mount.m_streams = streams;
				mount.m_stamp   = ++result.m_generation;
				mount.m_base =
				    ( cache / fs::u8path( info.m_name + "_" + std::to_string( mount.m_stamp ) ) ).generic_u8string( );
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

		// one of a pack's own VPKs that can be mounted.
		struct ready_vpk_t {
			std::size_t m_index;  // which of the pack's files it is
			mount_t     m_mount;
		};

		// its own VPKs, read for a pack that is off too: the page shows
		// a refusal before the pack is switched on.
		std::vector< ready_vpk_t > read_pack_vpks( const std::string& name, const pack_files_t& files, bool mounting,
		                                           pack_info_t& info ) {
			std::vector< ready_vpk_t > vpks;
			for( std::size_t index = 0; index < files.m_vpks.size( ); ++index ) {
				mount_t     mount;
				std::string why;
				const bool  read = read_pack_vpk( name, files.m_vpks[ index ], mount, why );
				if( mounting && !why.empty( ) && info.m_error.empty( ) )
					info.m_error = why;
				if( !read ) {
					// what it holds can't be vouched for.
					note_file( info, normalize_path( files.m_vpks[ index ].m_file.filename( ).u8string( ).c_str( ) ) );
					continue;
				}

				for( const file_state_t& file : mount.m_files )
					note_file( info, file.m_path );
				if( why.empty( ) )
					vpks.push_back( { index, std::move( mount ) } );
			}

			return vpks;
		}

		// a pack's files read, and its mounts made when it is on.
		void scan_pack( const scan_job_t& job, const pack_order_t& pack, scan_result_t& result ) {
			const fs::path packs = fs::u8path( job.m_packs_folder );
			const fs::path cache = fs::u8path( job.m_cache_folder );

			pack_info_t info;
			info.m_name            = pack.m_name;
			info.m_enabled         = pack.m_enabled;
			const fs::path  folder = packs / fs::u8path( pack.m_name );
			std::error_code type_error;
			// a folder, or one VPK at the top of the modpacks folder.
			const pack_files_t files = fs::is_regular_file( folder, type_error ) ? list_vpk_pack( packs, folder, info )
			                                                                     : list_pack( folder, info );

			const bool                 mounting = pack.m_enabled && !job.m_list_only;
			std::vector< ready_vpk_t > vpks     = read_pack_vpks( pack.m_name, files, mounting, info );
			if( !mounting ) {
				result.m_packs.push_back( std::move( info ) );
				return;
			}

			// its loose files first: they win over its own VPKs, so a file
			// being edited shows over the packed one. the sounds in a VPK of
			// their own, so an edited material never takes out a VPK a sound
			// may stream from.
			check_approval( job, files, info, result );
			const std::size_t first_mount = result.m_mounts.size( );
			mount_loose( job, folder, cache, files.m_loose, false, info, result );
			mount_loose( job, folder, cache, files.m_sounds, true, info, result );

			for( ready_vpk_t& vpk : vpks ) {
				mount_t&    mount = vpk.m_mount;
				std::string why;
				if( !copy_pack_vpk( job, cache, files.m_vpks[ vpk.m_index ], mount, result, why ) ) {
					if( info.m_error.empty( ) )
						info.m_error = why;
					continue;
				}
				for( const file_state_t& file : mount.m_files )
					info.m_bytes += file.m_size;
				result.m_mounts.push_back( std::move( mount ) );
			}
			for( std::size_t index = first_mount; index < result.m_mounts.size( ); ++index ) {
				result.m_mounts[ index ].m_run_allowed   = run_allowed( info );
				result.m_mounts[ index ].m_run_refused   = !info.m_physics_file.empty( );
				result.m_mounts[ index ].m_manifest_hash = info.m_manifest_hash;
			}
			result.m_packs.push_back( std::move( info ) );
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
		for( const pack_order_t& pack : result.m_order )
			scan_pack( job, pack, result );
		std::sort( result.m_hashes.begin( ), result.m_hashes.end( ),
		           []( const hashed_file_t& left, const hashed_file_t& right ) { return left.m_file < right.m_file; } );

		// what is mounted now stays until the game thread takes it out.
		clean_cache( cache, { &job.m_mounted, &result.m_mounts } );

		return result;
	}
}
