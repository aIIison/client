// the scan of the modpack folders, and the VPKs it builds and copies into the client's cache.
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

		// files by their path as normalize_path spells it, with where they are.
		using path_list_t = std::vector< std::pair< std::string, fs::path > >;

		constexpr const char* dir_suffix{ "_dir.vpk" };
		constexpr const char* archive_suffix{ "_000.vpk" };

		// a VPK's directory lists every file it holds: a big texture pack's is a few megabytes.
		constexpr std::size_t max_directory{ 64 * 1024 * 1024 };

		// one loose file, read whole while it is written into the archive.
		constexpr std::size_t max_loose_file{ 512 * 1024 * 1024 };

		// one scan, as its steps pass it on.
		struct scan_t {
			const scan_job_t& m_job;
			scan_result_t&    m_result;
			fs::path          m_packs;  // the modpacks folder
			fs::path          m_cache;
		};

		void remove_file( const fs::path& path ) {
			std::error_code ignored;
			fs::remove( path, ignored );
		}

		std::int64_t write_stamp( const fs::directory_entry& entry, std::error_code& error ) {
			return static_cast< std::int64_t >( entry.last_write_time( error ).time_since_epoch( ).count( ) );
		}

		std::string without_suffix( const std::string& path, const char* suffix ) {
			return path.substr( 0, path.size( ) - std::char_traits< char >::length( suffix ) );
		}

		// a path as text. false when it has none: Windows takes names UTF-8 can't hold, with half of a UTF-16 pair.
		bool path_to_text( const fs::path& path, std::string& text ) {
			try {
				text = path.generic_u8string( );
				return true;
			} catch( const std::system_error& ) {
				return false;
			}
		}

		// the name of a folder or file as text. one that has none keeps its ASCII characters, with '?' for the others.
		std::string name_text( const fs::path& path ) {
			const fs::path name = path.filename( );
			std::string    text;
			if( path_to_text( name, text ) )
				return text;

			for( const fs::path::value_type unit : name.native( ) )
				text += static_cast< std::uint32_t >( unit ) < 0x80 ? static_cast< char >( unit ) : '?';

			return text;
		}

		// a path for a modpack's row on the page, which holds 255 bytes: a long one is cut, so that what is said about it
		// still shows.
		std::string shown_path( const std::string& path ) {
			char cut[ 160 ];
			copy_text( cut, path );

			return path.size( ) < sizeof( cut ) ? path : cut + std::string{ "\xE2\x80\xA6" };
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

		// -- a modpack's files --

		// one of a modpack's own VPKs, in its folder's top: a directory file <name>_dir.vpk with its
		// archives <name>_000.vpk and on, or a single file VPK <name>.vpk that holds its tree and its data.
		struct pack_vpk_t {
			fs::path                m_file;  // the directory file, or the single file
			std::vector< fs::path > m_archives;
			bool                    m_single{ };
		};

		// what a modpack's folder holds: the loose files it packs (packed_loose and sound_file), its own
		// VPKs, each sorted, and every file in it for its manifest.
		struct pack_files_t {
			std::vector< loose_file_t > m_loose;
			std::vector< loose_file_t > m_sounds;
			std::vector< pack_vpk_t >   m_vpks;
			path_list_t                 m_all;
		};

		// "<name>_000.vpk" to "<name>": an archive of a directory file's set; empty for any other name.
		std::string archive_base( const std::string& path ) {
			constexpr std::size_t number_length{ 8 };  // "_000.vpk"
			if( path.size( ) <= number_length || !ends_with( path, ".vpk" ) )
				return { };

			const std::size_t at = path.size( ) - number_length;
			if( path[ at ] != '_' )
				return { };

			for( std::size_t digit = at + 1; digit < at + 4; ++digit ) {
				if( path[ digit ] < '0' || path[ digit ] > '9' )
					return { };
			}

			return path.substr( 0, at );
		}

		bool contains_file( const path_list_t& files, const std::string& path ) {
			return std::any_of( files.begin( ), files.end( ),
			                    [ &path ]( const auto& file ) { return file.first == path; } );
		}

		// a directory file with its archives.
		pack_vpk_t directory_vpk( const path_list_t& files, const std::string& path, const fs::path& where ) {
			pack_vpk_t vpk;
			vpk.m_file             = where;
			const std::string base = without_suffix( path, dir_suffix );
			for( const auto& [ other, other_where ] : files ) {
				if( archive_base( other ) == base )
					vpk.m_archives.push_back( other_where );
			}

			return vpk;
		}

		// the VPKs among a modpack's top files: every directory file with its archives, and every other
		// .vpk alone.
		std::vector< pack_vpk_t > group_vpks( path_list_t files ) {
			std::sort( files.begin( ), files.end( ) );
			std::vector< pack_vpk_t > vpks;
			for( const auto& [ path, where ] : files ) {
				if( ends_with( path, dir_suffix ) ) {
					vpks.push_back( directory_vpk( files, path, where ) );
					continue;
				}

				// an archive without its directory file is a single file VPK of that name.
				const std::string base = archive_base( path );
				if( base.empty( ) || !contains_file( files, base + dir_suffix ) )
					vpks.push_back( { where, { }, true } );
			}

			return vpks;
		}

		// by path, a path's spellings by their own name.
		bool loose_before( const loose_file_t& left, const loose_file_t& right ) {
			const int order = left.m_state.m_path.compare( right.m_state.m_path );
			return order != 0 ? order < 0 : left.m_source < right.m_source;
		}

		// one file per path: a second spelling of a path (Linux tells case apart) loses.
		void sort_loose( std::vector< loose_file_t >& files ) {
			std::sort( files.begin( ), files.end( ), loose_before );

			const auto same_path = []( const loose_file_t& left, const loose_file_t& right ) {
				return left.m_state.m_path == right.m_state.m_path;
			};
			files.erase( std::unique( files.begin( ), files.end( ), same_path ), files.end( ) );
		}

		// what Run mode asks of every file a modpack supplies: a texture on the allowed list, and no
		// collision file. keeps the first other one in path order, so the page names the same file every
		// scan.
		void note_file( pack_info_t& info, const std::string& path ) {
			if( !allowed_texture( path ) && ( info.m_unlisted.empty( ) || path < info.m_unlisted ) )
				info.m_unlisted = path;
			if( physics_file( path ) && ( info.m_physics_file.empty( ) || path < info.m_physics_file ) )
				info.m_physics_file = path;
		}

		// one file of a modpack's folder.
		void list_file( const fs::directory_entry& entry, const fs::path& folder, pack_files_t& files,
		                path_list_t& top_vpks, pack_info_t& info ) {
			// the game can't ask for a file whose name has no text: it isn't loaded, nor part of the manifest.
			std::string relative;
			if( !path_to_text( entry.path( ).lexically_relative( folder ), relative ) ) {
				++info.m_unused;
				return;
			}

			const std::string path = normalize_path( relative.c_str( ) );
			files.m_all.emplace_back( path, entry.path( ) );

			// the modpack's own VPKs; anything else at the top (a readme) isn't game content.
			if( path.find( '/' ) == std::string::npos ) {
				if( ends_with( path, ".vpk" ) )
					top_vpks.emplace_back( path, entry.path( ) );

				return;
			}

			note_file( info, path );
			const bool sound = sound_file( path );
			if( !sound && !packed_loose( path ) ) {
				++info.m_unused;
				return;
			}

			// its size and time, unless they can't be read.
			std::error_code error;
			loose_file_t    file;
			file.m_source        = relative;
			file.m_state.m_path  = path;
			file.m_state.m_size  = entry.file_size( error );
			file.m_state.m_stamp = write_stamp( entry, error );
			if( error )
				return;

			std::vector< loose_file_t >& kind = sound ? files.m_sounds : files.m_loose;
			kind.push_back( std::move( file ) );
		}

		// a folder of a modpack whose files can't be listed, for the modpack's row: the first one is enough.
		void note_unread( pack_info_t& info, const fs::path& pack, const fs::path& folder, const std::error_code& error ) {
			if( !info.m_error.empty( ) )
				return;

			// where it is in the modpack, or the modpack's own folder.
			std::string path;
			if( folder == pack || !path_to_text( folder.lexically_relative( pack ), path ) )
				path = name_text( folder );

			const char* why = error == std::errc::permission_denied ? "the client has no access to it"
			                                                        : "its path may be too long";

			info.m_error = "the folder " + shown_path( path ) + " isn't loaded: " + why;
		}

		// whether a folder's files can be listed; when they can't, the modpack's row says so.
		bool listable( const fs::path& pack, const fs::path& folder, pack_info_t& info ) {
			std::error_code              error;
			const fs::directory_iterator first{ folder, error };
			if( error )
				note_unread( info, pack, folder, error );

			return !error;
		}

		// what a modpack's folder holds, counted for its row.
		pack_files_t list_pack( const fs::path& folder, pack_info_t& info ) {
			pack_files_t files;
			path_list_t  top_vpks;
			if( !listable( folder, folder, info ) )
				return files;

			std::error_code                        error;
			fs::recursive_directory_iterator       it{ folder, fs::directory_options::skip_permission_denied, error };
			const fs::recursive_directory_iterator end;
			for( ; !error && it != end; it.increment( error ) ) {
				// a folder that can't be opened would end the walk: it is passed over.
				if( it->is_directory( error ) && !listable( folder, it->path( ), info ) )
					it.disable_recursion_pending( );

				if( it->is_regular_file( error ) )
					list_file( *it, folder, files, top_vpks, info );
			}

			// it ended early all the same.
			if( error && info.m_error.empty( ) )
				info.m_error = "its folder can't be read to the end";

			sort_loose( files.m_loose );
			sort_loose( files.m_sounds );
			files.m_vpks = group_vpks( std::move( top_vpks ) );

			// its row's counts.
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

		// whether a VPK at the top of the modpacks folder is a modpack of its own: a directory file, or a
		// single file VPK. an archive there belongs to its directory file's modpack. top holds every top
		// file's name, spelled as normalize_path does.
		bool vpk_pack( const std::string& path, const std::vector< std::string >& top ) {
			if( !ends_with( path, ".vpk" ) )
				return false;

			const std::string base = archive_base( path );
			return base.empty( ) || std::find( top.begin( ), top.end( ), base + dir_suffix ) == top.end( );
		}

		// a modpack that is one VPK at the top of the modpacks folder: the file, with its archives next to
		// it when it is a directory file.
		pack_files_t list_vpk_pack( const fs::path& packs, const fs::path& file, pack_info_t& info ) {
			const std::string path = normalize_path( file.filename( ).u8string( ).c_str( ) );
			const bool        set  = ends_with( path, dir_suffix );
			const std::string base = set ? without_suffix( path, dir_suffix ) : std::string{ };
			path_list_t       top_vpks{ { path, file } };

			if( set ) {
				std::error_code error;
				for( fs::directory_iterator it{ packs, error }, end; !error && it != end; it.increment( error ) ) {
					std::error_code   type_error;
					const std::string name  = name_text( it->path( ) );
					const std::string other = normalize_path( name.c_str( ) );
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

		// -- a modpack's own VPKs --

		// a VPK's header and tree, and none of its data: a single file VPK holds its data after the tree.
		bool read_vpk_tree( const fs::path& path, std::string& bytes, vpk_header_t& header ) {
			std::ifstream file{ path, std::ios::binary };
			bytes.assign( vpk_header_max, '\0' );
			file.read( bytes.data( ), static_cast< std::streamsize >( bytes.size( ) ) );
			bytes.resize( static_cast< std::size_t >( file.gcount( ) ) );

			if( !read_vpk_header( bytes, header ) || header.m_tree_size > max_directory )
				return false;

			// the rest of the tree, past what was read with the header.
			const std::size_t length = header.m_size + header.m_tree_size;
			const std::size_t had    = bytes.size( );
			if( length <= had )
				return true;

			bytes.resize( length );
			file.read( bytes.data( ) + had, static_cast< std::streamsize >( length - had ) );

			return static_cast< std::size_t >( file.gcount( ) ) == length - had;
		}

		// changes when any of a VPK's files does, so it mounts again from a new copy.
		std::int64_t vpk_stamp( const pack_vpk_t& vpk, std::size_t directory_size ) {
			std::vector< fs::path > parts{ vpk.m_file };
			parts.insert( parts.end( ), vpk.m_archives.begin( ), vpk.m_archives.end( ) );

			auto stamp = static_cast< std::int64_t >( directory_size );
			for( const fs::path& part : parts ) {
				std::error_code           error;
				const fs::directory_entry entry{ part, error };
				const auto                size = entry.file_size( error );
				stamp                          = stamp * 31 + write_stamp( entry, error );
				stamp += static_cast< std::int64_t >( error ? 0 : size );
			}

			return stamp;
		}

		// a modpack's own VPK, as the game will see it: what it holds, and its vpk_stamp. error says why
		// the game can't mount it; it may still be read, as what it holds decides whether Run mode needs
		// the pack approved.
		bool read_pack_vpk( const std::string& pack, const pack_vpk_t& vpk, mount_t& mount, std::string& error ) {
			const std::string         name = vpk.m_file.filename( ).u8string( );
			std::string               bytes;
			vpk_header_t              header;
			std::vector< vpk_file_t > files;

			// only what the game itself can read.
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
			mount.m_stamp   = vpk_stamp( vpk, bytes.size( ) );

			// what it holds, in path order.
			for( const vpk_file_t& file : files )
				mount.m_files.push_back( { file.m_path, file.m_size, file.m_crc } );

			const auto by_path = []( const file_state_t& left, const file_state_t& right ) {
				return left.m_path < right.m_path;
			};
			std::sort( mount.m_files.begin( ), mount.m_files.end( ), by_path );

			return true;
		}

		// a copy, noted in made whether it worked or not.
		bool copy_noted( const fs::path& from, const std::string& to, std::vector< fs::path >& made ) {
			std::error_code error;
			made.push_back( fs::u8path( to ) );

			return fs::copy_file( from, made.back( ), fs::copy_options::overwrite_existing, error ) && !error;
		}

		// a VPK's files copied to base; false when one couldn't be.
		bool copy_files( const pack_vpk_t& vpk, const std::string& base, std::vector< fs::path >& made ) {
			if( vpk.m_single )
				return copy_noted( vpk.m_file, base + ".vpk", made );

			// "_000.vpk" and on, as the directory's tree numbers them.
			constexpr std::size_t number_length{ std::char_traits< char >::length( archive_suffix ) };
			bool                  copied = copy_noted( vpk.m_file, base + dir_suffix, made );
			for( const fs::path& archive : vpk.m_archives ) {
				const std::string name   = normalize_path( archive.filename( ).u8string( ).c_str( ) );
				const std::string number = name.substr( name.size( ) - number_length );
				copied                   = copied && copy_noted( archive, base + number, made );
			}

			return copied;
		}

		// where the scan writes a new VPK of a modpack.
		std::string cache_base( const scan_t& scan, const std::string& pack, std::int64_t number ) {
			return ( scan.m_cache / fs::u8path( pack + "_" + std::to_string( number ) ) ).generic_u8string( );
		}

		// a copy the client made of the same VPK, unchanged.
		bool same_copy( const mount_t& mounted, const mount_t& mount ) {
			const bool source = mounted.m_source == mount.m_source && mounted.m_stamp == mount.m_stamp;
			return mounted.m_built && source && mounted.m_pack == mount.m_pack;
		}

		// a modpack's own VPK is mounted from a copy in the cache: the file system keeps it open, so the
		// modpack's may change while the game runs. an unchanged VPK's copy is used again. false, with
		// error set and nothing left behind, when a file can't be copied.
		bool copy_pack_vpk( scan_t& scan, const pack_vpk_t& vpk, mount_t& mount, std::string& error ) {
			const std::vector< mount_t >& mounted = scan.m_job.m_mounted;

			const auto same = [ &mount ]( const mount_t& other ) { return same_copy( other, mount ); };

			const auto copied = std::find_if( mounted.begin( ), mounted.end( ), same );
			if( copied != mounted.end( ) ) {
				mount = *copied;
				return true;
			}

			// its files copied; a copy that fails half way leaves nothing.
			const std::string       base = cache_base( scan, mount.m_pack, ++scan.m_result.m_generation );
			std::vector< fs::path > made;
			mount.m_base  = vpk.m_single ? base + ".vpk" : base;
			mount.m_built = true;
			if( copy_files( vpk, base, made ) )
				return true;

			for( const fs::path& path : made )
				remove_file( path );

			error = vpk.m_file.filename( ).u8string( ) + " couldn't be copied into the cache folder";
			return false;
		}

		// -- the manifest --

		// a file's BLAKE3 hash, as hex: the last scan's while its size and write time are the same, else
		// read now. kept in the result for the next scan; empty when it can't be read.
		std::string cached_hash( scan_t& scan, const fs::path& file ) {
			std::error_code           error;
			const fs::directory_entry entry{ file, error };
			hashed_file_t             hashed;
			hashed.m_file  = file.generic_u8string( );
			hashed.m_size  = entry.file_size( error );
			hashed.m_stamp = write_stamp( entry, error );
			if( error )
				return { };

			// the last scan's, sorted by file.
			const std::vector< hashed_file_t >& known  = scan.m_job.m_hashes;
			const auto                          before = []( const hashed_file_t& left, const std::string& right ) {
                return left.m_file < right;
			};
			const auto found = std::lower_bound( known.begin( ), known.end( ), hashed.m_file, before );
			const bool same  = found != known.end( ) && found->m_file == hashed.m_file &&
			                  found->m_size == hashed.m_size && found->m_stamp == hashed.m_stamp;

			blake3_digest_t digest{ };
			if( same )
				hashed.m_hash = found->m_hash;
			else if( file_blake3( hashed.m_file, digest ) )
				hashed.m_hash = blake3_hex( digest );
			else
				return { };

			scan.m_result.m_hashes.push_back( hashed );
			return hashed.m_hash;
		}

		// a mounted modpack's manifest and whether it is approved.
		void check_approval( scan_t& scan, const pack_files_t& files, pack_info_t& info ) {
			for( const auto& [ path, where ] : files.m_all )
				info.m_manifest.push_back( { path, cached_hash( scan, where ) } );

			const auto by_path = []( const manifest_file_t& left, const manifest_file_t& right ) {
				return left.m_path < right.m_path;
			};
			std::sort( info.m_manifest.begin( ), info.m_manifest.end( ), by_path );

			const approved_pack_t* list = scan.m_job.m_approved_list;
			info.m_manifest_hash        = manifest_hash( info.m_manifest );
			info.m_approved             = approved( list ? list : approved_modpacks( ), info.m_name, info.m_manifest,
			                            info.m_approval );
		}

		// -- the cache --

		// a file in the cache belongs to a mount at base: base itself (a single file VPK), base_dir.vpk or
		// one of its archives.
		bool cache_file_of( const std::string& path, const std::string& base ) {
			if( path == base )
				return true;
			if( path.compare( 0, base.size( ), base ) != 0 )
				return false;

			const std::string rest = path.substr( base.size( ) );
			if( rest == dir_suffix )
				return true;

			return rest.size( ) == std::char_traits< char >::length( archive_suffix ) &&
			       archive_base( "x" + rest ) == "x";
		}

		bool used( const std::string& path, const std::vector< mount_t >& mounts ) {
			return std::any_of( mounts.begin( ), mounts.end( ), [ &path ]( const mount_t& mount ) {
				return mount.m_built && cache_file_of( path, mount.m_base );
			} );
		}

		// deletes the cache's files that belong to no mount, neither one mounted now nor a new one: VPKs
		// built for a state that is gone.
		void clean_cache( const scan_t& scan ) {
			std::error_code error;
			for( fs::directory_iterator it{ scan.m_cache, error }, end; !error && it != end; it.increment( error ) ) {
				const std::string path = it->path( ).generic_u8string( );
				if( !used( path, scan.m_job.m_mounted ) && !used( path, scan.m_result.m_mounts ) )
					remove_file( it->path( ) );
			}
		}
	}

	found_packs_t find_packs( const std::string& folder ) {
		std::vector< std::string > names;
		std::vector< std::string > files;
		std::error_code            error;
		for( fs::directory_iterator it{ fs::u8path( folder ), error }, end; !error && it != end;
		     it.increment( error ) ) {
			std::error_code   type_error;
			const std::string name = name_text( it->path( ) );
			if( it->is_directory( type_error ) )
				names.push_back( name );
			else if( it->is_regular_file( type_error ) )
				files.push_back( name );
		}

		// a VPK at the top is a modpack too, named as the file is.
		std::vector< std::string > top;
		for( const std::string& file : files )
			top.push_back( normalize_path( file.c_str( ) ) );

		for( std::size_t index = 0; index < files.size( ); ++index ) {
			if( vpk_pack( top[ index ], top ) )
				names.push_back( files[ index ] );
		}

		std::sort( names.begin( ), names.end( ) );

		// the names that can't be used. one that starts with a dot is hidden on purpose.
		found_packs_t found;
		for( const std::string& name : names ) {
			if( valid_pack_name( name ) )
				found.m_names.push_back( name );
			else if( name[ 0 ] != '.' )
				found.m_left_out.push_back( name );
		}

		return found;
	}

	// -- building a VPK --

	namespace {
		// every file's bytes, one after the other, and where each is.
		bool write_archive( const std::string& folder, const std::vector< loose_file_t >& files, const fs::path& path,
		                    std::vector< vpk_file_t >& entries, std::string& error ) {
			std::ofstream archive{ path, std::ios::binary | std::ios::trunc };
			if( !archive ) {
				error = "the cache folder can't be written";
				return false;
			}

			std::uint64_t offset{ };
			std::string   bytes;

			// one file after the other, each with its entry in the directory.
			for( const loose_file_t& file : files ) {
				if( !read_file( folder + "/" + file.m_source, bytes, max_loose_file ) ) {
					error = shown_path( file.m_source ) + " can't be read";
					return false;
				}

				if( offset + bytes.size( ) > std::numeric_limits< std::uint32_t >::max( ) ) {
					error = "its loose files are more than 4 GB";
					return false;
				}

				vpk_file_t entry;
				entry.m_path   = file.m_state.m_path;
				entry.m_crc    = crc32( bytes.data( ), bytes.size( ) );
				entry.m_size   = static_cast< std::uint32_t >( bytes.size( ) );
				entry.m_offset = static_cast< std::uint32_t >( offset );
				entries.push_back( std::move( entry ) );

				archive.write( bytes.data( ), static_cast< std::streamsize >( bytes.size( ) ) );
				offset += bytes.size( );
			}

			archive.flush( );
			if( !archive )
				error = "the cache folder can't be written";

			return !archive.fail( );
		}

		// build_vpk's two files; false, with error set, when one can't be written.
		bool write_vpk( const std::string& folder, const std::vector< loose_file_t >& files,
		                const fs::path& archive_path, const fs::path& directory_path, std::string& error ) {
			std::vector< vpk_file_t > entries;
			if( !write_archive( folder, files, archive_path, entries, error ) )
				return false;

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

		// nothing half written stays.
		remove_file( archive_path );
		remove_file( directory_path );

		return false;
	}

	// -- the scan --

	namespace {
		// the VPK the client built of a modpack's loose files, or of its loose sounds (streams).
		bool built_loose( const mount_t& mount, const std::string& pack, bool streams ) {
			const bool loose = mount.m_built && mount.m_source.empty( ) && mount.m_streams == streams;
			return loose && mount.m_pack == pack;
		}

		// the VPK the client builds from one modpack's loose files, its materials and models or its sounds
		// (streams); the one mounted now when they are unchanged.
		mount_t loose_mount( scan_t& scan, const fs::path& folder, const std::vector< loose_file_t >& files,
		                     bool streams, pack_info_t& info ) {
			const std::vector< mount_t >& mounted = scan.m_job.m_mounted;
			const auto                    same    = [ & ]( const mount_t& mount ) {
                return built_loose( mount, info.m_name, streams ) && same_files( mount.m_files, files );
			};

			// a VPK built from the same files is used again.
			const auto built = std::find_if( mounted.begin( ), mounted.end( ), same );
			if( built != mounted.end( ) )
				return *built;

			// else a new one.
			mount_t mount;
			mount.m_pack    = info.m_name;
			mount.m_built   = true;
			mount.m_streams = streams;
			mount.m_stamp   = ++scan.m_result.m_generation;
			mount.m_base    = cache_base( scan, info.m_name, mount.m_stamp );
			for( const loose_file_t& file : files )
				mount.m_files.push_back( file.m_state );

			if( !build_vpk( folder.generic_u8string( ), files, mount.m_base, info.m_error ) )
				mount.m_files.clear( );

			return mount;
		}

		void add_mount( scan_t& scan, mount_t mount, pack_info_t& info ) {
			for( const file_state_t& file : mount.m_files )
				info.m_bytes += file.m_size;

			scan.m_result.m_mounts.push_back( std::move( mount ) );
		}

		void mount_loose( scan_t& scan, const fs::path& folder, const std::vector< loose_file_t >& files, bool streams,
		                  pack_info_t& info ) {
			if( files.empty( ) )
				return;

			mount_t mount = loose_mount( scan, folder, files, streams, info );
			if( !mount.m_files.empty( ) )
				add_mount( scan, std::move( mount ), info );
		}

		// one of a pack's own VPKs that can be mounted.
		struct ready_vpk_t {
			std::size_t m_index;  // which of the pack's files it is
			mount_t     m_mount;
		};

		// its own VPKs, read for a pack that is off too: the page shows a refusal before the pack is
		// switched on.
		std::vector< ready_vpk_t > read_pack_vpks( const std::string& name, const pack_files_t& files, bool mounting,
		                                           pack_info_t& info ) {
			std::vector< ready_vpk_t > vpks;
			for( std::size_t index = 0; index < files.m_vpks.size( ); ++index ) {
				const pack_vpk_t& vpk = files.m_vpks[ index ];
				mount_t           mount;
				std::string       why;
				const bool        read = read_pack_vpk( name, vpk, mount, why );
				if( mounting && !why.empty( ) && info.m_error.empty( ) )
					info.m_error = why;

				// what it holds can't be vouched for.
				if( !read ) {
					note_file( info, normalize_path( vpk.m_file.filename( ).u8string( ).c_str( ) ) );
					continue;
				}

				for( const file_state_t& file : mount.m_files )
					note_file( info, file.m_path );

				if( why.empty( ) )
					vpks.push_back( { index, std::move( mount ) } );
			}

			return vpks;
		}

		// a switched-on pack's mounts. its loose files first: they win over its own VPKs, so a file being
		// edited shows over the packed one. the sounds in a VPK of their own, so an edited material never
		// takes out a VPK a sound may stream from.
		void mount_pack( scan_t& scan, const fs::path& folder, const pack_files_t& files,
		                 std::vector< ready_vpk_t >& vpks, pack_info_t& info ) {
			std::vector< mount_t >& mounts = scan.m_result.m_mounts;
			const std::size_t       first  = mounts.size( );
			mount_loose( scan, folder, files.m_loose, false, info );
			mount_loose( scan, folder, files.m_sounds, true, info );

			for( ready_vpk_t& vpk : vpks ) {
				std::string why;
				if( copy_pack_vpk( scan, files.m_vpks[ vpk.m_index ], vpk.m_mount, why ) )
					add_mount( scan, std::move( vpk.m_mount ), info );
				else if( info.m_error.empty( ) )
					info.m_error = why;
			}

			// what Run mode and the demos ask of each.
			for( std::size_t index = first; index < mounts.size( ); ++index ) {
				mounts[ index ].m_run_allowed   = run_allowed( info );
				mounts[ index ].m_run_refused   = !info.m_physics_file.empty( );
				mounts[ index ].m_manifest_hash = info.m_manifest_hash;
			}
		}

		// a pack's files read, and its mounts made when it is on.
		void scan_pack( scan_t& scan, const pack_order_t& pack ) {
			pack_info_t info;
			info.m_name    = pack.m_name;
			info.m_enabled = pack.m_enabled;

			// a folder, or one VPK at the top of the modpacks folder.
			const fs::path     folder = scan.m_packs / fs::u8path( pack.m_name );
			std::error_code    type_error;
			const bool         file  = fs::is_regular_file( folder, type_error );
			const pack_files_t files = file ? list_vpk_pack( scan.m_packs, folder, info ) : list_pack( folder, info );

			const bool                 mounting = pack.m_enabled && !scan.m_job.m_list_only;
			std::vector< ready_vpk_t > vpks     = read_pack_vpks( pack.m_name, files, mounting, info );
			if( mounting ) {
				check_approval( scan, files, info );
				mount_pack( scan, folder, files, vpks, info );
			}

			scan.m_result.m_packs.push_back( std::move( info ) );
		}
	}

	scan_result_t scan( const scan_job_t& job ) {
		scan_result_t result;
		result.m_generation = job.m_generation;
		scan_t scan{ job, result, fs::u8path( job.m_packs_folder ), fs::u8path( job.m_cache_folder ) };

		std::error_code error;
		fs::create_directories( scan.m_packs, error );
		fs::create_directories( scan.m_cache, error );
		if( error ) {
			result.m_error = "the modpacks folder can't be made: " + error.message( );
			return result;
		}

		// the modpacks there are, in the player's order.
		found_packs_t found = find_packs( job.m_packs_folder );
		result.m_order      = merge_order( job.m_order, found.m_names );
		result.m_left_out   = std::move( found.m_left_out );

		for( const pack_order_t& pack : result.m_order ) {
			// the game quits: nobody takes the result.
			if( job.m_stop && *job.m_stop )
				return result;

			scan_pack( scan, pack );
		}

		const auto by_file = []( const hashed_file_t& left, const hashed_file_t& right ) {
			return left.m_file < right.m_file;
		};
		std::sort( result.m_hashes.begin( ), result.m_hashes.end( ), by_file );

		// what is mounted now stays until the game thread takes it out.
		clean_cache( scan );
		return result;
	}
}
