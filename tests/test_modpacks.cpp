#include "tests.h"
#include "test_support.h"

#include "abi.h"
#include "assets/asset_mounts.h"
#include "config.h"
#include "engine_signatures.h"
#include "events.h"
#include "files.h"
#include "interfaces/filesystem.h"
#include "interfaces/materials.h"
#include "modpacks/level_reload.h"
#include "modpacks/modpack_approval.h"
#include "modpacks/modpack_files.h"
#include "modpacks/modpack_scan.h"
#include "modpacks/modpack_watch.h"
#include "modpacks/modpacks.h"
#include "modpacks/vpk.h"
#include "module.h"
#include "assets/sound_reload.h"
#include "text.h"
#include "vmt.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <thread>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace modpacks;
		namespace fs = std::filesystem;

		bool write_in( const TempFolder& folder, const char* name, const std::string& text ) {
			std::error_code error;
			fs::create_directories( fs::u8path( folder.file( name ) ).parent_path( ), error );

			return write_file( folder.file( name ), text );
		}

		mount_t make_mount( const char* pack, const char* base, std::int64_t stamp,
		                    std::vector< file_state_t > files ) {
			mount_t mount;
			mount.m_pack  = pack;
			mount.m_base  = base;
			mount.m_stamp = stamp;
			mount.m_built = true;
			mount.m_files = std::move( files );

			return mount;
		}

		// the zlib CRC-32 VPK entries carry; "123456789" is its check value.
		// a sound's name in the engine's table, with the characters
		// that pick how it mixes in front, as a file in the game's layout;
		// and what the header cache rebuilds it as.
		bool test_sound_names( ) {
			// mix characters in front of a name are dropped; no name, no path.
			const bool paths = sound_file_path( "player/Jump1.wav" ) == "sound/player/jump1.wav" &&
			                   sound_file_path( "*#)music\\A.MP3" ) == "sound/music/a.mp3" &&
			                   sound_file_path( "^}$!?@(><ambient/x.wav" ) == "sound/ambient/x.wav" &&
			                   sound_file_path( "*#" ).empty( ) && sound_file_path( "" ).empty( ) &&
			                   sound_file_path( nullptr ).empty( );

			// wav and mp3 are the types the engine builds.
			const bool types = sound_source_type( "sound/a.wav" ) == 1 && sound_source_type( "sound/a.mp3" ) == 2 &&
			                   sound_source_type( "sound/a.ogg" ) == 0;

			return paths && types;
		}

		bool test_crc( ) {
			// in one call or in two parts the same value.
			const char* text = "123456789";
			const auto  half = crc32( text, 4 );

			return crc32( text, 9 ) == 0xCBF43926u && crc32( text + 4, 5, half ) == 0xCBF43926u &&
			       crc32( text, 0 ) == 0;
		}

		// a written directory reads back with every path, CRC, size and
		// offset; anything cut short or not a VPK is refused.
		bool test_vpk_directory( ) {
			// four files, written and read back.
			const std::vector< vpk_file_t > files{
			    { "materials/a/b.vtf", 0x11111111u, 300, 0 },
			    { "materials/a/c.vmt", 0x22222222u, 40, 300 },
			    { "materials/d.vtf", 0x33333333u, 5, 340 },
			    { "readme", 0x44444444u, 1, 345 },
			};

			const std::string bytes = write_vpk_directory( files );

			std::vector< vpk_file_t > read;
			bool                      ok = read_vpk_directory( bytes, read ) && read.size( ) == files.size( );

			for( const vpk_file_t& file : files ) {
				bool found = false;

				for( const vpk_file_t& other : read )
					found = found || ( other.m_path == file.m_path && other.m_crc == file.m_crc &&
					                   other.m_size == file.m_size && other.m_offset == file.m_offset );

				ok = ok && found;
			}

			// cut short, not a VPK and bad paths are refused.
			std::vector< vpk_file_t > ignored;
			const bool                refused = !read_vpk_directory( bytes.substr( 0, bytes.size( ) - 3 ), ignored ) &&
			                     !read_vpk_directory( "not a vpk at all", ignored ) &&
			                     write_vpk_directory( { { "", 0, 0, 0 } } ).empty( ) &&
			                     write_vpk_directory( { { "materials/", 0, 0, 0 } } ).empty( );

			return ok && refused;
		}

		bool test_names_and_paths( ) {
			// which names a modpack may have, and how its paths are spelled.
			const bool names = valid_pack_name( "HD Textures_2.1-final" ) && !valid_pack_name( "" ) &&
			                   !valid_pack_name( ".hidden" ) && !valid_pack_name( "a/b" ) &&
			                   !valid_pack_name( "a:b" ) && !valid_pack_name( std::string( 49, 'a' ) );
			const bool paths = normalize_path( "./Materials\\Foo//Bar.VTF" ) == "materials/foo/bar.vtf" &&
			                   normalize_path( "/materials/x.vmt" ) == "materials/x.vmt" &&
			                   normalize_path( nullptr ).empty( );

			return names && paths;
		}

		// which loose files go into the built VPKs, and how a changed one
		// reaches the game: materials and textures in place, a model's
		// files through the model reload, sounds when first played, a
		// the rest later.
		bool test_classify( ) {
			// how each kind of file reloads.
			const bool kinds =
			    reload_kind( "materials/a.vtf" ) == reload_t::material &&
			    reload_kind( "materials/a/b.vmt" ) == reload_t::material &&
			    reload_kind( "materials/a.txt" ) == reload_t::later &&
			    reload_kind( "models/a/b.mdl" ) == reload_t::model &&
			    reload_kind( "models/a.dx90.vtx" ) == reload_t::model &&
			    reload_kind( "models/a.vvd" ) == reload_t::model && reload_kind( "models/a.ani" ) == reload_t::model &&
			    reload_kind( "models/a.phy" ) == reload_t::model && reload_kind( "models/a.txt" ) == reload_t::later &&
			    reload_kind( "sound/a.wav" ) == reload_t::sound &&
			    reload_kind( "sound/music/b.mp3" ) == reload_t::sound &&
			    reload_kind( "sound/a.txt" ) == reload_t::later && reload_kind( "a.wav" ) == reload_t::later &&
			    reload_kind( "a.mdl" ) == reload_t::later && reload_kind( "materials/a.mdl" ) == reload_t::later;

			// which loose files are packed.
			const bool packed = packed_loose( "materials/a.txt" ) && model_file( "models/a.phy" ) &&
			                    packed_loose( "models/x/y.sw.vtx" ) && model_file( "models/x/y.sw.vtx" ) &&
			                    !model_file( "materials/a.vtf" ) && !packed_loose( "models/readme.txt" ) &&
			                    !packed_loose( "sound/a.wav" ) && !packed_loose( "maps/a.bsp" ) &&
			                    !packed_loose( "modelsx/a.mdl" ) && sound_file( "sound/a/b.wav" ) &&
			                    sound_file( "sound/b.mp3" ) && !sound_file( "sound/a.txt" ) &&
			                    !sound_file( "soundx/a.wav" ) && !sound_file( "materials/a.wav" );

			// a set of changes is sorted by kind.
			const changes_t sorted =
			    sort_changes( { "models/a.mdl", "materials/b.vtf", "models/a.phy", "materials/a.vmt", "sound/b.wav",
			                    "sound/a.mp3", "models/a.vvd", "scripts/x.txt" } );
			const bool split =
			    sorted.m_materials == std::vector< std::string >{ "materials/a.vmt", "materials/b.vtf" } &&
			    sorted.m_models == 3 && sorted.m_sounds == std::vector< std::string >{ "sound/a.mp3", "sound/b.wav" } &&
			    sorted.m_later == 1;
			const changes_t none = sort_changes( { } );

			return kinds && packed && split && none.m_materials.empty( ) && none.m_models == 0 &&
			       none.m_sounds.empty( ) && none.m_later == 0;
		}

		// when a change of mounts may happen in a loaded map: nothing that
		// may stream a sound comes out, mounts only added at the head are
		// fine, and a model change needs the model reload. with no map,
		// anything goes.
		bool test_apply_wait( ) {
			mount_t materials   = make_mount( "one", "cache/one_1", 1, { { "materials/a.vtf", 10, 1 } } );
			mount_t sounds      = make_mount( "one", "cache/one_2", 2, { { "sound/a.wav", 10, 1 } } );
			sounds.m_streams    = true;
			mount_t own         = make_mount( "two", "two/pak01", 3, { { "sound/b.wav", 10, 1 } } );
			own.m_built         = false;
			own.m_streams       = true;
			mount_t edited      = make_mount( "one", "cache/one_4", 4, { { "materials/a.vtf", 12, 2 } } );
			mount_t new_sound   = make_mount( "one", "cache/one_5", 5, { { "sound/a.wav", 12, 2 } } );
			new_sound.m_streams = true;

			const changes_t some{ };
			changes_t       model;
			model.m_models = 1;

			// a material edit in front of a streaming VPK that stays.
			const bool edit = apply_wait( { materials, sounds }, { edited, sounds }, some, false, true, false ) ==
			                  wait_t::none;

			// the edited sounds: their VPK comes out.
			const bool sound = apply_wait( { materials, sounds }, { materials, new_sound }, some, false, true,
			                               false ) == wait_t::streaming &&
			                   apply_wait( { materials, sounds }, { materials, new_sound }, some, false, false,
			                               false ) == wait_t::none;

			// a modpack's own VPK switched on in front: only added; off: out.
			const bool added =
			    apply_wait( { materials }, { own, materials }, some, false, true, false ) == wait_t::none &&
			    apply_wait( { own, materials }, { materials }, some, false, true, false ) == wait_t::streaming;

			// a streaming VPK behind a changed one that must come out first.
			const bool behind = apply_wait( { sounds, materials }, { sounds, edited }, some, false, true, false ) ==
			                    wait_t::streaming;

			// models: in a map with the reload only as the level shuts down,
			// at once without a map; a streaming VPK that comes out
			// still waits for no map.
			const bool models =
			    apply_wait( { materials }, { edited }, model, false, true, false ) == wait_t::models &&
			    apply_wait( { materials }, { edited }, model, false, true, true ) == wait_t::level_end &&
			    apply_wait( { materials }, { edited }, model, false, false, false ) == wait_t::none &&
			    apply_wait( { materials }, { edited }, model, false, false, true ) == wait_t::none &&
			    apply_wait( { own, materials }, { edited }, model, false, true, true ) == wait_t::streaming;

			// nothing changes while a load runs, in a map or not, even
			// what would apply at once otherwise; it waits for the load.
			const bool loading = apply_wait( { materials }, { }, some, true, false, true ) == wait_t::loading &&
			                     apply_wait( { own, materials }, { }, some, true, true, true ) == wait_t::loading &&
			                     apply_wait( { materials }, { }, some, false, false, true ) == wait_t::none;

			return edit && sound && added && behind && models && loading;
		}

		// the saved order keeps what parses, once; the folders found decide
		// which are listed, new ones last and off.
		bool test_order( ) {
			// bad and repeated entries are dropped.
			const std::vector< pack_order_t > order = parse_order( "b:1,a:0,bad/name:1,b:0,c:x,,d:1" );
			const bool parsed = order.size( ) == 3 && order[ 0 ].m_name == "b" && order[ 0 ].m_enabled &&
			                    order[ 1 ].m_name == "a" && !order[ 1 ].m_enabled && order[ 2 ].m_name == "d" &&
			                    format_order( order ) == "b:1,a:0,d:1" && parse_order( nullptr ).empty( );

			// a missing folder leaves the list; a new one is last and off.
			const std::vector< pack_order_t > merged = merge_order( order, { "a", "c", "d" } );
			const bool kept = merged.size( ) == 3 && merged[ 0 ].m_name == "a" && merged[ 1 ].m_name == "d" &&
			                  merged[ 1 ].m_enabled && merged[ 2 ].m_name == "c" && !merged[ 2 ].m_enabled;

			return parsed && kept;
		}

		// only the paths the game would now read from elsewhere, or whose
		// file changed, reload; the mounts at the end that stay are kept.
		bool test_changes( ) {
			const mount_t first  = make_mount( "one", "cache/one_1", 1,
			                                   { { "materials/a.vtf", 10, 1 }, { "materials/b.vmt", 5, 1 } } );
			const mount_t second = make_mount( "two", "cache/two_2", 2,
			                                   { { "materials/a.vtf", 20, 7 }, { "materials/c.vtf", 3, 1 } } );
			const mount_t edited = make_mount( "one", "cache/one_3", 3,
			                                   { { "materials/a.vtf", 10, 1 }, { "materials/b.vmt", 6, 2 } } );

			// one switched on in front of two: a.vtf comes from one now, b.vmt is new.
			const auto on = changed_paths( { second }, { first, second } );

			// one's b.vmt edited: only it.
			const auto edit = changed_paths( { first, second }, { edited, second } );

			// everything out.
			const auto off = changed_paths( { first, second }, { } );

			// the paths that reload.
			const bool paths = on == std::vector< std::string >{ "materials/a.vtf", "materials/b.vmt" } &&
			                   edit == std::vector< std::string >{ "materials/b.vmt" } &&
			                   off == std::vector< std::string >{ "materials/a.vtf", "materials/b.vmt",
			                                                      "materials/c.vtf" } &&
			                   changed_paths( { first }, { first } ).empty( );

			// how many mounts at the end stay.
			const bool tails = kept_tail( { second }, { first, second } ) == 1 &&
			                   kept_tail( { first, second }, { second, first } ) == 0 &&
			                   kept_tail( { first, second }, { edited, second } ) == 1 &&
			                   kept_tail( { }, { first } ) == 0 && same_mount( first, first ) &&
			                   !same_mount( first, edited );

			return paths && tails;
		}

		// a modpack's loose materials and models are built into a VPK in the
		// cache, its loose sounds into another that may stream; each is used
		// again while its files are unchanged and rebuilt when one changes;
		// its other loose files are only counted; a modpack's own VPK mounts
		// where it is and may stream; the cache keeps only what is mounted.
		bool test_scan( ) {
			// a modpack with a file of each kind, and a hidden one that doesn't count.
			const TempFolder folder{ "modpacks" };
			bool             ok = write_in( folder, "modpacks/alpha/materials/X/Y.vmt", "\"LightmappedGeneric\" {}" ) &&
			          write_in( folder, "modpacks/alpha/materials/x/z.vtf", std::string( 1000, 'z' ) ) &&
			          write_in( folder, "modpacks/alpha/models/m.mdl", "model" ) &&
			          write_in( folder, "modpacks/alpha/sound/s.wav", "sound" ) &&
			          write_in( folder, "modpacks/alpha/readme.txt", "hello" ) &&
			          write_in( folder, "modpacks/.hidden/materials/a.vmt", "x" );

			// beta's own VPK, built the same way, from a folder outside modpacks.
			std::string     error;
			std::error_code made;
			fs::create_directories( fs::u8path( folder.file( "modpacks/beta" ) ), made );
			ok = ok && write_in( folder, "source/materials/beta.vtf", "beta" ) &&
			     build_vpk( folder.file( "source" ), { { "materials/beta.vtf", { "materials/beta.vtf", 4, 0 } } },
			                folder.file( "modpacks/beta/pak01" ), error );

			// scan with alpha on.
			scan_job_t job;
			job.m_packs_folder = folder.file( "modpacks" );
			job.m_cache_folder = folder.file( "cache" );
			job.m_order        = parse_order( "alpha:1" );

			ok = ok && write_in( folder, "modpacks/alpha/scripts/x.txt", "script" );

			// each pack's files and hashes, and the hash over them.
			const scan_result_t first = scan( job );

			ok = ok && first.m_error.empty( ) && format_order( first.m_order ) == "alpha:1,beta:0" &&
			     first.m_packs.size( ) == 2 && first.m_packs[ 0 ].m_materials == 2 &&
			     first.m_packs[ 0 ].m_models == 1 && first.m_packs[ 0 ].m_sounds == 1 &&
			     first.m_packs[ 0 ].m_unused == 1 && first.m_packs[ 1 ].m_vpks == 1 && first.m_mounts.size( ) == 2 &&
			     first.m_mounts[ 0 ].m_built && !first.m_mounts[ 0 ].m_streams && first.m_mounts[ 1 ].m_built &&
			     first.m_mounts[ 1 ].m_streams && first.m_mounts[ 1 ].m_files.size( ) == 1 &&
			     first.m_mounts[ 1 ].m_files[ 0 ].m_path == "sound/s.wav" && first.m_generation == 2;
			if( !ok )
				return false;

			// the built VPK holds the materials and the models at their game
			// paths, CRCs right.
			const mount_t&            built = first.m_mounts[ 0 ];
			std::string               directory;
			std::string               archive;
			std::vector< vpk_file_t > files;
			ok = read_file( built.m_base + "_dir.vpk", directory ) && read_file( built.m_base + "_000.vpk", archive ) &&
			     read_vpk_directory( directory, files ) && files.size( ) == 3 &&
			     archive.size( ) == 1000 + std::strlen( "\"LightmappedGeneric\" {}" ) + std::strlen( "model" );

			for( const vpk_file_t& file : files )
				ok = ok &&
				     ( file.m_path == "materials/x/y.vmt" || file.m_path == "materials/x/z.vtf" ||
				       file.m_path == "models/m.mdl" ) &&
				     file.m_offset + file.m_size <= archive.size( ) &&
				     crc32( archive.data( ) + file.m_offset, file.m_size ) == file.m_crc;

			// unchanged: the same VPK.
			job.m_mounted              = first.m_mounts;
			job.m_generation           = first.m_generation;
			const scan_result_t second = scan( job );
			ok = ok && second.m_mounts.size( ) == 2 && same_mount( second.m_mounts[ 0 ], built ) &&
			     same_mount( second.m_mounts[ 1 ], first.m_mounts[ 1 ] ) && second.m_generation == 2;

			// one texture changed: a new VPK of the materials, the sounds' kept,
			// and only that path differs.
			ok = ok && write_in( folder, "modpacks/alpha/materials/x/z.vtf", std::string( 1200, 'w' ) );
			const scan_result_t third = scan( job );
			ok = ok && third.m_mounts.size( ) == 2 && !same_mount( third.m_mounts[ 0 ], built ) &&
			     same_mount( third.m_mounts[ 1 ], first.m_mounts[ 1 ] ) && third.m_generation == 3 &&
			     changed_paths( first.m_mounts, third.m_mounts ) == std::vector< std::string >{ "materials/x/z.vtf" };

			// beta on, in front: its own VPK, from a copy in the cache;
			// the first build's VPK, mounted no more, leaves the cache.
			job.m_mounted              = third.m_mounts;
			job.m_generation           = third.m_generation;
			job.m_order                = parse_order( "beta:1,alpha:1" );
			const scan_result_t fourth = scan( job );
			ok = ok && fourth.m_mounts.size( ) == 3 && fourth.m_mounts[ 0 ].m_built && fourth.m_mounts[ 0 ].m_streams &&
			     fourth.m_mounts[ 0 ].m_source ==
			         fs::u8path( folder.file( "modpacks/beta/pak01_dir.vpk" ) ).generic_u8string( ) &&
			     fourth.m_mounts[ 0 ].m_base == fs::u8path( folder.file( "cache/beta_4" ) ).generic_u8string( ) &&
			     fourth.m_mounts[ 0 ].m_files.size( ) == 1 &&
			     fourth.m_mounts[ 0 ].m_files[ 0 ].m_path == "materials/beta.vtf" &&
			     same_mount( fourth.m_mounts[ 1 ], third.m_mounts[ 0 ] ) &&
			     same_mount( fourth.m_mounts[ 2 ], third.m_mounts[ 1 ] );
			std::error_code exists_error;
			ok = ok && !fs::exists( fs::u8path( built.m_base + "_dir.vpk" ), exists_error ) &&
			     fs::exists( fs::u8path( third.m_mounts[ 0 ].m_base + "_000.vpk" ), exists_error ) &&
			     fs::exists( fs::u8path( third.m_mounts[ 1 ].m_base + "_dir.vpk" ), exists_error ) &&
			     fs::exists( fs::u8path( fourth.m_mounts[ 0 ].m_base + "_dir.vpk" ), exists_error ) &&
			     fs::exists( fs::u8path( fourth.m_mounts[ 0 ].m_base + "_000.vpk" ), exists_error );

			// a list-only read builds and mounts nothing.
			job.m_list_only            = true;
			const scan_result_t listed = scan( job );

			return ok && listed.m_mounts.empty( ) && listed.m_packs.size( ) == 2 && listed.m_packs[ 0 ].m_vpks == 1;
		}

		// a version 2 directory of the same files: the header grows by the
		// four sizes version 2 adds.
		std::string version_2( const std::string& version_1 ) {
			std::string bytes = version_1.substr( 0, 4 );
			bytes.append( "\x02\0\0\0", 4 );
			bytes.append( version_1, 8, 4 );
			bytes.append( 16, '\0' );
			bytes.append( version_1, 12, std::string::npos );

			return bytes;
		}

		// a modpack's own VPKs are the .vpk files at its top: a
		// directory file with its numbered archives, or a single file VPK
		// (an archive without its directory file is one too). each mounts
		// from a copy in the cache, the same copy while it is unchanged; a
		// version 2 VPK, which the game can't read, says so and doesn't
		// mount, though what it holds still counts for Run mode.
		bool test_pack_vpks( ) {
			// packs with a single VPK, a directory with archives, and version 2 ones.
			const TempFolder                folder{ "modpacks_vpks" };
			const std::vector< vpk_file_t > one{ { "materials/one.vmt", 1, 3, 0 } };
			const std::vector< vpk_file_t > two{ { "materials/two.vtf", 2, 4, 0 }, { "models/two.mdl", 3, 5, 4 } };
			bool ok = write_in( folder, "modpacks/single/Keel.VPK", write_vpk_directory( one ) + "one" ) &&
			          write_in( folder, "modpacks/single/readme.txt", "hi" ) &&
			          write_in( folder, "modpacks/single/deep/inner.vpk", write_vpk_directory( two ) ) &&
			          write_in( folder, "modpacks/set/pak01_dir.vpk", write_vpk_directory( two ) ) &&
			          write_in( folder, "modpacks/set/PAK01_000.vpk", "twooo" ) &&
			          write_in( folder, "modpacks/set/pak01_001.vpk", "more" ) &&
			          write_in( folder, "modpacks/set/stray_000.vpk", write_vpk_directory( one ) ) &&
			          write_in( folder, "modpacks/newer/new.vpk", version_2( write_vpk_directory( one ) ) ) &&
			          write_in( folder, "modpacks/newphy/new_dir.vpk",
			                    version_2( write_vpk_directory( { { "models/x.phy", 1, 1, 0 } } ) ) );

			// scan them all on.
			scan_job_t job;
			job.m_packs_folder        = folder.file( "modpacks" );
			job.m_cache_folder        = folder.file( "cache" );
			job.m_order               = parse_order( "single:1,set:1,newer:1,newphy:1" );
			const scan_result_t first = scan( job );
			const auto          find  = []( const scan_result_t& result, const char* name ) -> const pack_info_t& {
                return *std::find_if( result.m_packs.begin( ), result.m_packs.end( ),
				                                [ name ]( const pack_info_t& pack ) { return pack.m_name == name; } );
			};

			const std::string cache = fs::u8path( folder.file( "cache" ) ).generic_u8string( );
			std::error_code   error;
			const auto        exists = [ &error ]( const std::string& path ) {
                return fs::exists( fs::u8path( path ), error );
			};

			// single: Keel.VPK alone (the nested VPK isn't one of its own);
			// set: pak01 with both archives, and stray_000.vpk alone.
			ok = ok && first.m_packs.size( ) == 4 && find( first, "single" ).m_vpks == 1 &&
			     find( first, "single" ).m_unused == 1 && find( first, "set" ).m_vpks == 2 &&
			     first.m_mounts.size( ) == 3 && first.m_mounts[ 0 ].m_pack == "single" &&
			     first.m_mounts[ 0 ].m_base == cache + "/single_1.vpk" && first.m_mounts[ 0 ].m_built &&
			     first.m_mounts[ 0 ].m_streams && first.m_mounts[ 0 ].m_files.size( ) == 1 &&
			     first.m_mounts[ 0 ].m_files[ 0 ].m_path == "materials/one.vmt" &&
			     first.m_mounts[ 1 ].m_base == cache + "/set_2" && first.m_mounts[ 1 ].m_files.size( ) == 2 &&
			     first.m_mounts[ 2 ].m_base == cache + "/set_3.vpk" && exists( cache + "/single_1.vpk" ) &&
			     exists( cache + "/set_2_dir.vpk" ) && exists( cache + "/set_2_000.vpk" ) &&
			     exists( cache + "/set_2_001.vpk" ) && exists( cache + "/set_3.vpk" );

			// the game reads version 1 only: version 2 doesn't mount, and says
			// why; what it holds still names the first file that isn't an
			// allowed texture.
			ok = ok && find( first, "newer" ).m_error == "new.vpk is a version 2 VPK: the game reads version 1 only" &&
			     find( first, "newer" ).m_unlisted == "materials/one.vmt" &&
			     find( first, "newphy" ).m_unlisted == "models/x.phy";
			if( !ok )
				return false;

			// unchanged: the same copies.
			job.m_mounted              = first.m_mounts;
			job.m_generation           = first.m_generation;
			const scan_result_t second = scan( job );
			ok = ok && second.m_mounts.size( ) == 3 && same_mount( second.m_mounts[ 0 ], first.m_mounts[ 0 ] ) &&
			     same_mount( second.m_mounts[ 1 ], first.m_mounts[ 1 ] ) &&
			     same_mount( second.m_mounts[ 2 ], first.m_mounts[ 2 ] ) && second.m_generation == first.m_generation;

			// an archive of the set changed: a new copy of the set; the old
			// one leaves the cache once nothing mounts it.
			ok                        = ok && write_in( folder, "modpacks/set/pak01_001.vpk", "more and more" );
			const scan_result_t third = scan( job );
			ok = ok && third.m_mounts.size( ) == 3 && same_mount( third.m_mounts[ 0 ], first.m_mounts[ 0 ] ) &&
			     third.m_mounts[ 1 ].m_base == cache + "/set_4" && exists( cache + "/set_2_dir.vpk" ) &&
			     exists( cache + "/set_4_001.vpk" );
			job.m_mounted             = third.m_mounts;
			job.m_generation          = third.m_generation;
			const scan_result_t after = scan( job );

			return ok && after.m_mounts.size( ) == 3 && !exists( cache + "/set_2_dir.vpk" ) &&
			       !exists( cache + "/set_2_000.vpk" ) && exists( cache + "/set_4_dir.vpk" ) &&
			       exists( cache + "/set_4_000.vpk" ) && exists( cache + "/single_1.vpk" );
		}

		// a VPK straight in the modpacks folder is a modpack of its own,
		// named as the file is: a single file, or a directory file with its
		// archives (which aren't modpacks themselves). they list, order and
		// mount like a folder's VPKs.
		bool test_top_vpks( ) {
			// VPKs and one folder straight in the modpacks folder.
			const TempFolder                folder{ "modpacks_top_vpks" };
			const std::vector< vpk_file_t > one{ { "materials/one.vmt", 1, 3, 0 } };
			const std::vector< vpk_file_t > two{ { "materials/two.vtf", 2, 4, 0 }, { "models/two.mdl", 3, 5, 4 } };
			bool ok = write_in( folder, "modpacks/Hats.VPK", write_vpk_directory( one ) + "one" ) &&
			          write_in( folder, "modpacks/pack_dir.vpk", write_vpk_directory( two ) ) &&
			          write_in( folder, "modpacks/pack_000.vpk", "twooo" ) &&
			          write_in( folder, "modpacks/pack_001.vpk", "more" ) &&
			          write_in( folder, "modpacks/lost_000.vpk", write_vpk_directory( one ) ) &&
			          write_in( folder, "modpacks/readme.txt", "hi" ) &&
			          write_in( folder, "modpacks/bad.vpk", write_vpk_directory( { { "models/x.phy", 1, 1, 0 } } ) ) &&
			          write_in( folder, "modpacks/loose/materials/l.vmt", "\"LightmappedGeneric\" {}" );

			// the folder and every VPK modpack; pack's archives aren't, an
			// archive without its directory file is, other files aren't.
			const std::vector< std::string > names = find_packs( folder.file( "modpacks" ) );
			ok                                     = ok &&
			     names == std::vector< std::string >{ "Hats.VPK", "bad.vpk", "loose", "lost_000.vpk", "pack_dir.vpk" };

			// scan with all but lost on.
			scan_job_t job;
			job.m_packs_folder        = folder.file( "modpacks" );
			job.m_cache_folder        = folder.file( "cache" );
			job.m_order               = parse_order( "Hats.VPK:1,pack_dir.vpk:1,lost_000.vpk:0,bad.vpk:1,loose:1" );
			const scan_result_t first = scan( job );
			const auto          find  = []( const scan_result_t& result, const char* name ) -> const pack_info_t& {
                return *std::find_if( result.m_packs.begin( ), result.m_packs.end( ),
				                                [ name ]( const pack_info_t& pack ) { return pack.m_name == name; } );
			};

			const std::string cache = fs::u8path( folder.file( "cache" ) ).generic_u8string( );
			std::error_code   error;
			const auto        exists = [ &error ]( const std::string& path ) {
                return fs::exists( fs::u8path( path ), error );
			};

			// in their order: Hats.VPK, then pack with both archives, then
			// bad (more than allowed textures, which Practice mode loads),
			// then the folder's loose file; lost is off.
			ok = ok && first.m_packs.size( ) == 5 && find( first, "Hats.VPK" ).m_vpks == 1 &&
			     find( first, "pack_dir.vpk" ).m_vpks == 1 && find( first, "lost_000.vpk" ).m_vpks == 1 &&
			     find( first, "bad.vpk" ).m_unlisted == "models/x.phy" && first.m_mounts.size( ) == 4 &&
			     first.m_mounts[ 2 ].m_pack == "bad.vpk" && !first.m_mounts[ 2 ].m_run_allowed &&
			     first.m_mounts[ 0 ].m_pack == "Hats.VPK" && first.m_mounts[ 0 ].m_files.size( ) == 1 &&
			     first.m_mounts[ 0 ].m_source == fs::u8path( folder.file( "modpacks/Hats.VPK" ) ).generic_u8string( ) &&
			     exists( first.m_mounts[ 0 ].m_base ) && first.m_mounts[ 1 ].m_pack == "pack_dir.vpk" &&
			     first.m_mounts[ 1 ].m_files.size( ) == 2 && exists( first.m_mounts[ 1 ].m_base + "_dir.vpk" ) &&
			     exists( first.m_mounts[ 1 ].m_base + "_000.vpk" ) &&
			     exists( first.m_mounts[ 1 ].m_base + "_001.vpk" ) && first.m_mounts[ 3 ].m_pack == "loose" &&
			     first.m_mounts[ 0 ].m_base.compare( 0, cache.size( ), cache ) == 0;
			if( !ok )
				return false;

			// unchanged: the same copies.
			job.m_mounted              = first.m_mounts;
			job.m_generation           = first.m_generation;
			const scan_result_t second = scan( job );

			return second.m_mounts.size( ) == 4 && same_mount( second.m_mounts[ 0 ], first.m_mounts[ 0 ] ) &&
			       same_mount( second.m_mounts[ 1 ], first.m_mounts[ 1 ] ) && second.m_generation == first.m_generation;
		}

		// the rules' allowed textures, by exact path as normalize_path
		// spells it; .vtf only.
		bool test_allowed_textures( ) {
			// listed textures only, spelled as normalized.
			return allowed_texture( "materials/models/props/metal_box.vtf" ) &&
			       allowed_texture( "materials/models/weapons/v_models/v_portalgun/potatos_vmodel.vtf" ) &&
			       allowed_texture( "materials/vgui/spinner.vtf" ) &&
			       allowed_texture( "materials/skybox/moon_card_1a.vtf" ) &&
			       allowed_texture( "materials/models/props_underground/underground_weighted_cube.vtf" ) &&
			       !allowed_texture( "materials/models/props/metal_box.vmt" ) &&
			       !allowed_texture( "materials/models/props/metal_box" ) &&
			       !allowed_texture( "models/props/metal_box.vtf" ) &&
			       !allowed_texture( "materials/models/props/metal_box.vtf2" ) &&
			       !allowed_texture( "materials/models/props/Metal_Box.vtf" ) && !allowed_texture( "" );
		}

		// a modpack loads in Run mode without approval only while
		// every file it supplies is an allowed texture: its loose files in
		// the game's layout, mounted or not, and the files in its VPKs,
		// together; a VPK that can't be read can't be vouched for. files at
		// its top (a readme) aren't game content. each pack names its first
		// other file; the mounts carry whether Run mode allows their pack
		// (an approved one's too), and every one mounts. a pack that gains another file is marked at the next
		// scan, a list-only read too.
		bool test_run_allowed( ) {
			// packs of allowed textures, of other files, and of both, loose and in VPKs.
			const TempFolder folder{ "modpacks_run_allowed" };
			std::string      error;
			std::error_code  made;
			fs::create_directories( fs::u8path( folder.file( "modpacks/packed" ) ), made );
			fs::create_directories( fs::u8path( folder.file( "modpacks/mixed" ) ), made );
			bool ok = write_in( folder, "modpacks/textures/Materials/Models/Props/Metal_Box.VTF", "x" ) &&
			          write_in( folder, "modpacks/textures/materials/signage/coop_animals.vtf", "x" ) &&
			          write_in( folder, "modpacks/textures/readme.txt", "x" ) &&
			          write_in( folder, "modpacks/vmt/materials/models/props/metal_box.vtf", "x" ) &&
			          write_in( folder, "modpacks/vmt/materials/models/props/metal_box.vmt", "x" ) &&
			          write_in( folder, "modpacks/unlisted/materials/other/wall.vtf", "x" ) &&
			          write_in( folder, "modpacks/stray/scripts/a.nut", "x" ) &&
			          write_in( folder, "modpacks/broken/bad.vpk", "not a vpk" ) &&
			          write_in( folder, "modpacks/mixed/materials/vgui/portal2logo.vtf", "x" ) &&
			          write_in( folder, "source/materials/vgui/spinner.vtf", "x" ) &&
			          write_in( folder, "source/models/c.phy", "x" ) &&
			          build_vpk( folder.file( "source" ),
			                     { { "materials/vgui/spinner.vtf", { "materials/vgui/spinner.vtf", 1, 0 } } },
			                     folder.file( "modpacks/packed/pak01" ), error ) &&
			          build_vpk( folder.file( "source" ),
			                     { { "materials/vgui/spinner.vtf", { "materials/vgui/spinner.vtf", 1, 0 } },
			                       { "models/c.phy", { "models/c.phy", 1, 0 } } },
			                     folder.file( "modpacks/mixed/pak01" ), error );

			scan_job_t job;
			job.m_packs_folder = folder.file( "modpacks" );
			job.m_cache_folder = folder.file( "cache" );
			job.m_order        = parse_order( "textures:1,vmt:1,unlisted:1,packed:1,mixed:1,stray:1,broken:1" );
			const auto find    = []( const scan_result_t& result, const char* name ) -> const pack_info_t& {
                return *std::find_if( result.m_packs.begin( ), result.m_packs.end( ),
				                         [ name ]( const pack_info_t& pack ) { return pack.m_name == name; } );
			};

			// the mounted packs' names, "+" on those Run mode allows.
			const auto packs = []( const std::vector< mount_t >& mounts ) {
				std::string names;

				for( const mount_t& mount : mounts ) {
					if( names.find( mount.m_pack + ( mount.m_run_allowed ? "+" : "" ) + "," ) == std::string::npos )
						names += mount.m_pack + ( mount.m_run_allowed ? "+" : "" ) + ",";
				}

				return names;
			};

			// all that hold something mount; only textures and packed are
			// allowed (stray and broken mount nothing).
			const scan_result_t first = scan( job );

			ok = ok && first.m_packs.size( ) == 7 && find( first, "textures" ).m_unlisted.empty( ) &&
			     run_allowed( find( first, "textures" ) ) &&
			     find( first, "vmt" ).m_unlisted == "materials/models/props/metal_box.vmt" &&
			     find( first, "unlisted" ).m_unlisted == "materials/other/wall.vtf" &&
			     find( first, "packed" ).m_unlisted.empty( ) && find( first, "mixed" ).m_unlisted == "models/c.phy" &&
			     find( first, "stray" ).m_unlisted == "scripts/a.nut" &&
			     find( first, "broken" ).m_unlisted == "bad.vpk" && !run_allowed( find( first, "broken" ) ) &&
			     packs( first.m_mounts ) == "textures+,vmt,unlisted,packed+,mixed," &&
			     find( first, "mixed" ).m_physics_file == "models/c.phy" &&
			     find( first, "textures" ).m_physics_file.empty( );
			if( !ok )
				return false;

			// an approved pack is allowed as well.
			std::vector< approved_file_t > files;

			for( const manifest_file_t& file : find( first, "unlisted" ).m_manifest )
				files.push_back( { file.m_path.c_str( ), file.m_hash.c_str( ) } );

			const approved_pack_t list[]{ { "unlisted", files.data( ), files.size( ) }, { nullptr, nullptr, 0 } };
			job.m_approved_list         = list;
			const scan_result_t approve = scan( job );
			ok                          = ok && run_allowed( find( approve, "unlisted" ) ) &&
			     packs( approve.m_mounts ) == "textures+,vmt,unlisted+,packed+,mixed,";

			// a mounted pack that gains another file is marked at the next scan.
			job.m_approved_list = nullptr;
			job.m_mounted       = first.m_mounts;
			ok          = ok && write_in( folder, "modpacks/textures/materials/models/props/metal_box.vmt", "x" );
			job.m_order = parse_order( "textures:1" );
			const scan_result_t gained = scan( job );
			ok = ok && find( gained, "textures" ).m_unlisted == "materials/models/props/metal_box.vmt" &&
			     packs( gained.m_mounts ) == "textures,";

			// a list-only read finds it too.
			job.m_list_only            = true;
			const scan_result_t listed = scan( job );

			return ok && find( listed, "textures" ).m_unlisted == "materials/models/props/metal_box.vmt" &&
			       listed.m_mounts.empty( );
		}

		// the IFileList the material system's ReloadFilesInList calls through
		// its vtable: IsFileInList is slot 0.
		bool test_file_list( ) {
			struct asked_t {
				std::string m_name;
			} asked;

			// a list whose callback records the name asked about.
			sdk::FileList list{ []( void* context, const char* name ) {
				                   static_cast< asked_t* >( context )->m_name = name;
				                   return std::strcmp( name, "materials/a.vtf" ) == 0;
			                   },
			                    &asked };
			const bool    yes = call_virtual< bool, const char* >( &list, 0, "materials/a.vtf" );
			const bool    no  = call_virtual< bool, const char* >( &list, 0, "materials/b.vtf" );
			call_virtual< void >( &list, 1 );

			return yes && !no && asked.m_name == "materials/b.vtf";
		}

		// a stand-in for VMaterialSystem080 and its materials: slot 131
		// ReloadFilesInList asks the list about one material and two loaded
		// textures; slots 84 to 87 walk three materials, whose slot 87
		// (ReportVarChanged) counts; slots 79 and 80 are ReloadTextures and
		// ReloadMaterials. every call is logged in order.
		struct fake_materials_t {
			void** m_vmt;

			static inline std::string                log;
			static inline std::vector< std::string > listed;
			static inline int                        marked[ 3 ]{ };

			struct material_t {
				void** m_vmt;
				int    m_index;
			};

			static void P2SR_THISCALL_HOOK ReportVarChanged( void* self P2SR_EDX, void* ) {
				++marked[ static_cast< material_t* >( self )->m_index ];
				log += 'm';
			}

			static inline void*      material_vmt[ 88 ]{ };
			static inline material_t materials[ 3 ]{ { material_vmt, 0 }, { material_vmt, 1 }, { material_vmt, 2 } };

			static void P2SR_THISCALL_HOOK ReloadFiles( void* P2SR_EDX, void* list ) {
				log += 'r';

				for( const char* name :
				     { "materials/wall.vmt", "materials/p2sr_test/solid.vtf", "materials/other.vtf" } ) {
					if( call_virtual< bool, const char* >( list, 0, name ) )
						listed.emplace_back( name );
				}
			}

			static void P2SR_THISCALL_HOOK ReloadTextures( void* P2SR_EDX ) {
				log += 't';
			}

			static void P2SR_THISCALL_HOOK ReloadMaterials( void* P2SR_EDX, const char* ) {
				log += 'a';
			}

			static std::uint16_t P2SR_THISCALL_HOOK First( void* P2SR_EDX ) {
				log += 'w';
				return 0;
			}

			static std::uint16_t P2SR_THISCALL_HOOK Next( void* P2SR_EDX, std::uint16_t handle ) {
				return static_cast< std::uint16_t >( handle + 1 );
			}

			static std::uint16_t P2SR_THISCALL_HOOK Invalid( void* P2SR_EDX ) {
				return 3;
			}

			static void* P2SR_THISCALL_HOOK Get( void* P2SR_EDX, std::uint16_t handle ) {
				return &materials[ handle ];
			}

			static void reset( ) {
				log.clear( );
				listed.clear( );

				for( int& count : marked )
					count = 0;

				material_vmt[ 87 ] = reinterpret_cast< void* >( &ReportVarChanged );
			}
		};

		// a reloaded texture gets new handles that a material's
		// command buffers don't know, so every material is marked changed
		// right after the reload; where that mark isn't known on the OS, a
		// loaded texture isn't reloaded at all, only counted. a material's
		// own file always reloads, and alone marks nothing.
		bool test_texture_reload_rule( ) {
			// the fake's slots, and signatures without and with the mark's.
			void* table[ 132 ]{ };
			table[ 79 ]  = reinterpret_cast< void* >( &fake_materials_t::ReloadTextures );
			table[ 80 ]  = reinterpret_cast< void* >( &fake_materials_t::ReloadMaterials );
			table[ 84 ]  = reinterpret_cast< void* >( &fake_materials_t::First );
			table[ 85 ]  = reinterpret_cast< void* >( &fake_materials_t::Next );
			table[ 86 ]  = reinterpret_cast< void* >( &fake_materials_t::Invalid );
			table[ 87 ]  = reinterpret_cast< void* >( &fake_materials_t::Get );
			table[ 131 ] = reinterpret_cast< void* >( &fake_materials_t::ReloadFiles );
			fake_materials_t material_system{ table };
			auto*            materials   = reinterpret_cast< sdk::IMaterialSystem* >( &material_system );
			auto*            file_system = reinterpret_cast< sdk::IFileSystem* >( &material_system );

			game::engine_signatures_t signatures{ };
			signatures.file_system_add_vpk_file_slot      = 110;
			signatures.file_system_remove_vpk_file_slot   = 111;
			signatures.file_system_async_finish_all_slot  = 44;
			signatures.material_system_reload_files_slot  = 131;
			game::engine_signatures_t marking             = signatures;
			marking.material_system_first_material_slot   = 84;
			marking.material_system_next_material_slot    = 85;
			marking.material_system_invalid_material_slot = 86;
			marking.material_system_get_material_slot     = 87;
			marking.material_report_var_changed_slot      = 87;

			// the wall's material and the solid texture changed; "other" didn't.
			std::vector< std::string > changed{ "materials/p2sr_test/solid.vtf", "materials/wall.vmt" };
			const auto                 contains = []( void* context, const char* name ) {
                const auto& paths = *static_cast< const std::vector< std::string >* >( context );
                return std::find( paths.begin( ), paths.end( ), name ) != paths.end( );
			};

			bool ok = true;
			{
				AssetMounts mounts;
				fake_materials_t::reset( );
				ok = ok && mounts.install( file_system, materials, nullptr, Module{ }, marking ) &&
				     mounts.textures_reload( );

				// reloads both, then marks every material once, after.
				const std::vector< std::string > both{ "materials/wall.vmt", "materials/p2sr_test/solid.vtf" };
				ok = ok && mounts.reload_files( contains, &changed ) == 0 && fake_materials_t::log == "rwmmm" &&
				     fake_materials_t::listed == both && fake_materials_t::marked[ 0 ] == 1 &&
				     fake_materials_t::marked[ 1 ] == 1 && fake_materials_t::marked[ 2 ] == 1;

				// only a material's file: nothing to mark.
				fake_materials_t::reset( );
				std::vector< std::string > material_only{ "materials/wall.vmt" };
				ok = ok && mounts.reload_files( contains, &material_only ) == 0 && fake_materials_t::log == "r";

				// the full reload: materials, then textures, then the mark.
				fake_materials_t::reset( );
				mounts.reload_all( );
				ok = ok && fake_materials_t::log == "atwmmm";
				mounts.remove( );
			}

			{
				AssetMounts mounts;
				fake_materials_t::reset( );
				ok = ok && mounts.install( file_system, materials, nullptr, Module{ }, signatures ) &&
				     !mounts.textures_reload( );

				// the material reloads; the loaded texture stays, counted.
				ok = ok && mounts.reload_files( contains, &changed ) == 1 && fake_materials_t::log == "r" &&
				     fake_materials_t::listed.size( ) == 1 && fake_materials_t::listed[ 0 ] == "materials/wall.vmt";

				// the full reload leaves the textures too.
				fake_materials_t::reset( );
				mounts.reload_all( );
				ok = ok && fake_materials_t::log == "a";
				mounts.remove( );
			}

			return ok;
		}

		// a burst of changes reloads once, half a second after the last;
		// nothing before reset counts, and a quiet watch never reloads.
		bool test_watch_debounce( ) {
			using std::chrono::milliseconds;
			const watch_clock_t::time_point start{ };
			WatchDebounce                   debounce;
			debounce.reset( 7 );

			if( debounce.active( 7 ) || debounce.update( 7, start + milliseconds{ 5000 } ) )
				return false;

			// three saves 200 ms apart, then the quiet.
			const bool burst = !debounce.update( 8, start ) && !debounce.update( 9, start + milliseconds{ 200 } ) &&
			                   !debounce.update( 11, start + milliseconds{ 400 } );
			const bool early = !debounce.update( 11, start + milliseconds{ 899 } );
			const bool once  = debounce.update( 11, start + milliseconds{ 900 } ) &&
			                  !debounce.update( 11, start + milliseconds{ 2000 } );

			return burst && early && once && !debounce.active( 11 ) && debounce.active( 12 );
		}

		// after a change applied in a map, the level restarts the way
		// the mode offers: a chamber through the Restart key, single player
		// with restart_level, a coop host for both players; never in the
		// menu, during a load or a demo, and a coop guest leaves it to the host.
		bool test_level_reload( ) {
			game_state_t state{ };
			const bool   menu = level_reload( state ) == level_reload_t::none;
			copy_text( state.m_map, "sp_a1_intro3" );
			const bool level = level_reload( state ) == level_reload_t::level &&
			                   text_is( level_reload_command( level_reload( state ) ), "restart_level" );

			// no restart while loading or in a demo.
			state.m_loading       = true;
			const bool loading    = level_reload( state ) == level_reload_t::none;
			state.m_loading       = false;
			state.m_demo_playback = true;
			const bool demo       = level_reload( state ) == level_reload_t::none;
			state.m_demo_playback = false;

			// a chamber restarts by key, coop by the host only.
			state.m_challenge_mode = true;
			const bool chamber     = level_reload( state ) == level_reload_t::chamber &&
			                     !level_reload_command( level_reload_t::chamber );
			state.m_coop_role       = coop_role_t::host;
			const bool coop_chamber = level_reload( state ) == level_reload_t::chamber;
			state.m_challenge_mode  = false;
			copy_text( state.m_map, "mp_coop_doors" );
			const bool coop = level_reload( state ) == level_reload_t::coop &&
			                  text_is( level_reload_command( level_reload( state ) ), "mp_restart_level" );
			state.m_coop_role = coop_role_t::guest;
			const bool guest  = level_reload( state ) == level_reload_t::guest &&
			                   !level_reload_command( level_reload_t::guest );

			return menu && level && loading && demo && chamber && coop_chamber && coop && guest;
		}

		// Modpacks with an engine that mounts nothing,
		// its scans on the worker, fed frames until it is idle.
		struct reload_rig_t {
			Config                     m_config;
			Events                     m_events;
			AssetMounts                m_mounts;
			Modpacks                   m_modpacks;
			game_state_t               m_state{ };
			std::vector< std::string > m_commands;
			std::size_t                m_restarts{ };
			bool                       m_run_going{ };
			const approved_pack_t*     m_approved_list{ };

			bool install( const char* folder ) {
				modpacks_sources_t sources{ };
				sources.m_approved_list = m_approved_list;
				sources.m_config        = &m_config;
				sources.m_events        = &m_events;
				sources.m_user_data     = folder;
				sources.m_mounts  = []( void* context ) { return &static_cast< reload_rig_t* >( context )->m_mounts; };
				sources.m_context = this;
				sources.m_restart = []( void* context ) {
					++static_cast< reload_rig_t* >( context )->m_restarts;
					return true;
				};

				sources.m_run = []( void* context, const char* command ) {
					static_cast< reload_rig_t* >( context )->m_commands.emplace_back( command );
					return true;
				};

				sources.m_run_going = []( void* context ) {
					return static_cast< reload_rig_t* >( context )->m_run_going;
				};

				return m_config.load( folder ) && m_modpacks.install( sources );
			}

			// frames until the scan came back and its change applied.
			bool settle( ) {
				for( int frame = 0; frame < 5000; ++frame ) {
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

					if( !m_modpacks.busy( ) )
						return true;

					std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
				}

				return false;
			}

			std::size_t reloads( ) const noexcept {
				return m_commands.size( ) + m_restarts;
			}

			// frames until the state says this; false if it never does.
			bool until_state( const char* text ) {
				for( int frame = 0; frame < 5000; ++frame ) {
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

					if( m_modpacks.state_text( ).find( text ) != std::string::npos )
						return true;

					std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
				}

				return false;
			}
		};

		// BLAKE3 of the files the tests write, worked out apart from
		// the client's BLAKE3: "\"UnlitGeneric\" {}" and "hello".
		constexpr const char* unlit_vmt_blake3{ "d002b109d2b57efe4d136ba6bc0540169b5c60ca13bd4418adf1130fdca8981c" };
		constexpr const char* hello_blake3{ "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f" };

		// a manifest holds every physical file with its BLAKE3 hash, a
		// split VPK's directory file and each archive once, and its hash is
		// BLAKE3 of "<path> <hash>\n" in path order. every value here was
		// worked out apart from the client's BLAKE3. an edit changes the
		// manifest; a rescan of unchanged files, cached or not, gives it again.
		bool test_manifest_blake3( ) {
			const TempFolder folder{ "modpacks_blake3" };
			bool             ok = write_in( folder, "modpacks/loose/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			          write_in( folder, "modpacks/loose/readme.txt", "hello" ) &&
			          write_in( folder, "modpacks/hats.vpk",
			                    write_vpk_directory( { { "materials/one.vmt", 1, 3, 0 } } ) + "one" ) &&
			          write_in( folder, "modpacks/set_dir.vpk",
			                    write_vpk_directory( { { "materials/two.vtf", 2, 4, 0 } } ) ) &&
			          write_in( folder, "modpacks/set_000.vpk", "twooo" ) &&
			          write_in( folder, "modpacks/set_001.vpk", "more" );

			// a folder pack, a single VPK and a split VPK, all on.
			scan_job_t job;
			job.m_packs_folder = folder.file( "modpacks" );
			job.m_cache_folder = folder.file( "cache" );
			job.m_order        = parse_order( "loose:1,hats.vpk:1,set_dir.vpk:1" );
			const auto find    = []( const scan_result_t& result, const char* name ) -> const pack_info_t& {
                return *std::find_if( result.m_packs.begin( ), result.m_packs.end( ),
				                         [ name ]( const pack_info_t& pack ) { return pack.m_name == name; } );
			};

			const auto lines = []( const pack_info_t& pack ) {
				std::string out;

				for( const manifest_file_t& file : pack.m_manifest )
					out += file.m_path + " " + file.m_hash + "\n";

				return out;
			};

			const scan_result_t first = scan( job );

			ok = ok && first.m_packs.size( ) == 3 && first.m_hashes.size( ) == 6 &&
			     lines( find( first, "loose" ) ) ==
			         std::string{ "materials/a.vmt " } + unlit_vmt_blake3 + "\nreadme.txt " + hello_blake3 + "\n" &&
			     find( first, "loose" ).m_manifest_hash ==
			         "1088896cd466acde1d9596820d0528977df5b25f863c0cf831a7bd24994e1b1f" &&
			     lines( find( first, "hats.vpk" ) ) ==
			         "hats.vpk 3ebfede470ff0c8b39a7fe4569554df25e1edff0d64d65cac8aaf84d7f94e55b\n" &&
			     find( first, "hats.vpk" ).m_manifest_hash ==
			         "8c8132b2b7ef1298d756e5e80950504040b13b072419b7575ef4ca27101d0618" &&
			     lines( find( first, "set_dir.vpk" ) ) ==
			         "set_000.vpk b8e72dedf9de24eb511c3356e59612c4c42bc33eccbbc0504469201aaf77f970\n"
			         "set_001.vpk 4acef841778fe6beaa09c57aab8bbc18dc3a3614934627f24bec7934d52fb23b\n"
			         "set_dir.vpk da677ac0d8def71c9b013d5a6d4ca8749d513d2e5d94d0b3ad9acdc0f3399166\n" &&
			     find( first, "set_dir.vpk" ).m_manifest_hash ==
			         "b4d4785e680f78cc17e6399b39c6b7aae1d03f0eeec7b64ce055ae5918115e01";
			if( !ok )
				return false;

			// unchanged: the same manifests, from the cache and read afresh.
			job.m_hashes               = first.m_hashes;
			const scan_result_t cached = scan( job );
			job.m_hashes.clear( );
			const scan_result_t fresh   = scan( job );
			const auto          same_as = [ & ]( const scan_result_t& result ) {
                return std::all_of( first.m_packs.begin( ), first.m_packs.end( ), [ & ]( const pack_info_t& pack ) {
                    return find( result, pack.m_name.c_str( ) ).m_manifest_hash == pack.m_manifest_hash;
                } );
			};

			ok = ok && same_as( cached ) && same_as( fresh );

			// an edit: a new manifest for that modpack only.
			ok                         = ok && write_in( folder, "modpacks/loose/readme.txt", "hello again" );
			job.m_hashes               = first.m_hashes;
			const scan_result_t edited = scan( job );

			return ok &&
			       find( edited, "loose" ).m_manifest_hash ==
			           "76817995612fc9faec96d9a94276fb9103ad85a8b6d19e0923c8ae570cccf412" &&
			       find( edited, "set_dir.vpk" ).m_manifest_hash == find( first, "set_dir.vpk" ).m_manifest_hash;
		}

		// a modpack is approved by its content: every file's path and
		// hash exactly as on the list, whatever its name. the reason names
		// the first file that differs from an approved one of its name.
		bool test_approval( ) {
			// an approved list with one pack of two files.
			const manifest_t      manifest{ { "materials/a.vmt", "11" }, { "materials/b.vtf", "22" } };
			const approved_file_t files[]{ { "materials/a.vmt", "11" }, { "materials/b.vtf", "22" } };
			const approved_pack_t list[]{ { "textures", files, 2 }, { nullptr, nullptr, 0 } };
			const approved_pack_t empty[]{ { nullptr, nullptr, 0 } };
			std::string           why;
			const bool            same    = approved( list, "renamed", manifest, why ) && why.empty( );
			const bool            unknown = !approved( empty, "textures", manifest, why ) &&
			                     why == "it isn't on the approved list";

			// an edited, added, missing or unread file is refused, named.
			manifest_t changed  = manifest;
			changed[ 1 ].m_hash = "33";
			const bool edited   = !approved( list, "textures", changed, why ) &&
			                    why == "materials/b.vtf differs from the approved version" &&
			                    !approved( list, "other", changed, why ) && why == "it isn't on the approved list";
			manifest_t added = manifest;
			added.push_back( { "readme.txt", "44" } );
			const bool more = !approved( list, "textures", added, why ) &&
			                  why == "readme.txt isn't in the approved version";
			const bool missing = !approved( list, "textures", { manifest[ 1 ] }, why ) &&
			                     why == "materials/a.vmt is missing from the approved version";
			manifest_t unread = manifest;
			unread[ 0 ].m_hash.clear( );
			const bool unreadable = !approved( list, "textures", unread, why ) &&
			                        why == "materials/a.vmt couldn't be read";

			// the hash names the content: BLAKE3 of "materials/a.vmt 11\nmaterials/b.vtf 22\n"
			// (worked out apart from the client's BLAKE3); the list entry pastes back.
			const bool hashed = manifest_hash( manifest ) ==
			                        "2f5318e0bac7e5376e7a1a5eebfaac48cd87c457e55d7b0794b992d1dd706b7d" &&
			                    manifest_hash( manifest ) != manifest_hash( changed );
			const std::vector< std::string > entry = approved_entry( "My pack", manifest );
			const bool pasted = entry.size( ) == 7 && entry[ 1 ] == "constexpr approved_file_t pack_my_pack_files[]{" &&
			                    entry[ 2 ] == "    { \"materials/a.vmt\", \"11\" }," &&
			                    entry[ 6 ] == "{ \"My pack\", pack_my_pack_files, std::size( pack_my_pack_files ) },";

			// the client's own list is a valid, ended list.
			const bool shipped = approved_modpacks( ) != nullptr &&
			                     !approved( approved_modpacks( ), "textures", manifest, why );

			return same && unknown && edited && more && missing && unreadable && hashed && pasted && shipped;
		}

		// a change that only takes mounts out takes just those out, in
		// a map at once for those that don't stream.
		bool test_removal( ) {
			// four mounts, the third one streaming.
			mount_t one     = make_mount( "alpha", "cache/alpha_1", 1, { { "materials/a.vtf", 10, 1 } } );
			mount_t two     = make_mount( "beta", "cache/beta_2", 2, { { "materials/b.vtf", 10, 1 } } );
			mount_t three   = make_mount( "beta", "cache/beta_3", 3, { { "sound/b.wav", 10, 1 } } );
			three.m_streams = true;
			mount_t four    = make_mount( "gamma", "cache/gamma_4", 4, { { "materials/c.vtf", 10, 1 } } );
			const std::vector< mount_t > all{ one, two, three, four };

			// which changes only take mounts out, and which leave.
			const bool only = removal_only( all, { one, four } ) && removal_only( all, all ) &&
			                  removal_only( all, { } ) && !removal_only( all, { four, one } ) &&
			                  !removal_only( { one }, { one, two } );
			const bool out = leaving( all, { one, four } ) == std::vector< std::size_t >{ 1, 2 } &&
			                 leaving( all, all ).empty( ) &&
			                 leaving( { one, two }, { four, two } ) == std::vector< std::size_t >{ 0 };

			// a middle mount comes out alone: the one in front stays.
			const changes_t some{ };
			const bool middle = apply_wait( all, { one, three, four }, some, false, true, false ) == wait_t::none &&
			                    apply_wait( all, { one, four }, some, false, true, false ) == wait_t::streaming;
			const std::vector< mount_t > now = removal_now( all, { one, four } );
			const bool partial = now.size( ) == 3 && same_mount( now[ 0 ], one ) && same_mount( now[ 1 ], three ) &&
			                     same_mount( now[ 2 ], four ) && removal_now( { one }, { two } ).size( ) == 1;

			return only && out && middle && partial;
		}

		// a mounted modpack's manifest is every file in its folder
		// with its hash, read again only when a file changed; it is approved
		// only while it is exactly as on the list.
		bool test_scan_approval( ) {
			const TempFolder folder{ "modpacks_approval" };
			bool             ok = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			          write_in( folder, "modpacks/alpha/readme.txt", "hello" ) &&
			          write_in( folder, "modpacks/beta/materials/b.vmt", "beta" );

			// two packs, alpha as on the list.
			const approved_file_t files[]{ { "materials/a.vmt", unlit_vmt_blake3 }, { "readme.txt", hello_blake3 } };
			const approved_pack_t list[]{ { "alpha", files, 2 }, { nullptr, nullptr, 0 } };

			// scan both: only alpha is approved.
			scan_job_t job;
			job.m_packs_folder        = folder.file( "modpacks" );
			job.m_cache_folder        = folder.file( "cache" );
			job.m_order               = parse_order( "alpha:1,beta:1" );
			job.m_approved_list       = list;
			const scan_result_t first = scan( job );
			ok                        = ok && first.m_packs.size( ) == 2 && first.m_packs[ 0 ].m_approved &&
			     first.m_packs[ 0 ].m_manifest.size( ) == 2 &&
			     first.m_packs[ 0 ].m_manifest_hash == manifest_hash( first.m_packs[ 0 ].m_manifest ) &&
			     !first.m_packs[ 1 ].m_approved && first.m_packs[ 1 ].m_approval == "it isn't on the approved list" &&
			     first.m_mounts.size( ) == 2 && first.m_mounts[ 0 ].m_run_allowed &&
			     !first.m_mounts[ 1 ].m_run_allowed && first.m_hashes.size( ) == 3;

			// a pack that is off isn't read, nor approved.
			job.m_order                  = parse_order( "alpha:1,beta:0" );
			job.m_hashes                 = first.m_hashes;
			const scan_result_t switched = scan( job );
			ok = ok && switched.m_packs[ 0 ].m_approved && switched.m_packs[ 1 ].m_manifest.empty( ) &&
			     !switched.m_packs[ 1 ].m_approved && switched.m_hashes.size( ) == 2;

			// the readme changed: no longer the approved modpack.
			ok                         = ok && write_in( folder, "modpacks/alpha/readme.txt", "hello again" );
			job.m_hashes               = switched.m_hashes;
			const scan_result_t edited = scan( job );

			return ok && !edited.m_packs[ 0 ].m_approved &&
			       edited.m_packs[ 0 ].m_approval == "readme.txt differs from the approved version" &&
			       !edited.m_mounts[ 0 ].m_run_allowed;
		}

		// every modpack stays mounted in
		// Run mode, and the one that isn't approved and holds more than allowed
		// textures is named by unapproved_mounted (the badge's unverified
		// reason) and warned (run_warned), in Practice too. an approved
		// one and one of allowed textures only aren't named.
		bool test_run_mode_modpacks( ) {
			const TempFolder folder{ "modpacks_run_mode" };
			bool             ok = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			          write_in( folder, "modpacks/beta/materials/b.vmt", "beta" ) &&
			          write_in( folder, "modpacks/beta/sound/b.wav", "sound" ) &&
			          write_in( folder, "modpacks/beta/b.phy", "collision" ) &&
			          write_in( folder, "modpacks/gamma/materials/models/props/metal_box.vtf", "gamma" );

			// alpha approved, beta with a collision file, gamma only an allowed texture.
			const approved_file_t files[]{ { "materials/a.vmt", unlit_vmt_blake3 } };
			const approved_pack_t list[]{ { "alpha", files, 1 }, { nullptr, nullptr, 0 } };
			reload_rig_t          rig;
			rig.m_approved_list = list;

			ok = ok && rig.install( folder.path( ) );
			if( !ok )
				return false;

			// Practice, in a map: all on and mounted, beta not approved.
			rig.m_modpacks.set_enabled( true );
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );
			ok = rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) &&
			     rig.m_modpacks.set_pack_enabled( "gamma", true ) && rig.settle( ) &&
			     rig.m_modpacks.set_pack_enabled( "beta", true ) && rig.settle( ) &&
			     rig.m_modpacks.unapproved_mounted( ) == "beta";
			const std::size_t first_reloads = rig.reloads( );

			// Run mode: nothing is taken out or reloaded; beta is noted.
			rig.m_modpacks.set_approved_only( true );

			for( int frame = 0; frame < 10; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &rig.m_state } );

			const bool kept = ok && rig.reloads( ) == first_reloads && !rig.m_modpacks.busy( ) &&
			                  rig.m_modpacks.mounted( ) && rig.m_modpacks.unapproved_mounted( ) == "beta";

			// beta is warned in Run mode and in Practice alike; alpha (approved) and gamma
			// (allowed textures) never.
			const auto warned = [ &rig ]( ) {
				std::string names;

				for( const pack_info_t& pack : rig.m_modpacks.packs( ) )
					if( run_warned( pack ) )
						names += pack.m_name + ",";

				return names;
			};

			const bool note = warned( ) == "beta,";

			// a reload in Run mode keeps beta mounted.
			const bool again = kept && note && rig.m_modpacks.reload( ) && rig.settle( ) &&
			                   rig.m_modpacks.unapproved_mounted( ) == "beta";

			// Practice again: still mounted and still warned.
			rig.m_modpacks.set_approved_only( false );
			ok = again && rig.m_modpacks.unapproved_mounted( ) == "beta" && warned( ) == "beta,";
			if( !ok )
				std::printf( "    modpacks run mode: reloads %d kept %d note %d again %d, unapproved %s, %d reloads\n",
				             static_cast< int >( first_reloads ), kept, note, again,
				             rig.m_modpacks.unapproved_mounted( ).c_str( ), static_cast< int >( rig.reloads( ) ) );

			rig.m_modpacks.remove( );
			return ok;
		}

		// a modpack with a collision file isn't mounted in Run mode,
		// approved or not, and loads again in Practice; its row says why in Run
		// mode only. the other packs stay.
		bool test_run_refuses_physics( ) {
			const TempFolder folder{ "modpacks_physics" };
			bool             ok = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			          write_in( folder, "modpacks/delta/models/d.mdl", "model" ) &&
			          write_in( folder, "modpacks/delta/models/props/d.phy", "collision" );

			// alpha approved, delta with a collision file.
			const approved_file_t files[]{ { "materials/a.vmt", unlit_vmt_blake3 } };
			const approved_pack_t list[]{ { "alpha", files, 1 }, { nullptr, nullptr, 0 } };
			reload_rig_t          rig;
			rig.m_approved_list = list;

			ok = ok && rig.install( folder.path( ) );
			if( !ok )
				return false;

			// what is mounted, and what delta's row says.
			const auto mounted = [ &rig ]( ) {
				static std::string names;
				names.clear( );
				rig.m_modpacks.visit_mounted(
				    []( void*, const std::string& name, const std::string& ) { names += name + ","; }, nullptr );

				return names;
			};

			const auto refusal = [ &rig ]( ) {
				for( const pack_info_t& pack : rig.m_modpacks.packs( ) )
					if( pack.m_name == "delta" )
						return pack.m_run_refusal;

				return std::string{ "missing" };
			};

			// Practice: both mount.
			rig.m_modpacks.set_enabled( true );
			ok = rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) &&
			     rig.m_modpacks.set_pack_enabled( "delta", true ) && rig.settle( ) && mounted( ) == "alpha,delta," &&
			     refusal( ).empty( );

			// Run mode: delta is out, alpha stays, and the row says why.
			rig.m_modpacks.set_approved_only( true );
			ok = ok && rig.settle( ) && mounted( ) == "alpha," &&
			     refusal( ) ==
			         "Not loaded in Run mode: changes physics (models/props/d.phy). It loads in Practice mode.";

			// a reload in Run mode keeps it out; Practice mounts it again.
			ok = ok && rig.m_modpacks.reload( ) && rig.settle( ) && mounted( ) == "alpha,";
			rig.m_modpacks.set_approved_only( false );

			ok = ok && rig.settle( ) && mounted( ) == "alpha,delta," && refusal( ).empty( );
			if( !ok )
				std::printf( "    modpacks physics: mounted %s refusal %s\n", mounted( ).c_str( ),
				             refusal( ).c_str( ) );

			rig.m_modpacks.remove( );
			return ok;
		}

		// one apply that changes several files restarts the level once, in a
		// map only; an apply that changed nothing restarts nothing.
		bool test_apply_reloads_level( ) {
			const TempFolder folder{ "modpacks_reload" };
			bool             ok = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			          write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 100, 'a' ) );

			// one pack of a material and a texture.
			reload_rig_t rig;

			ok = ok && rig.install( folder.path( ) );
			if( !ok )
				return false;

			// switched on in the menu: the list is read, nothing mounted yet.
			rig.m_modpacks.set_enabled( true );
			ok = rig.settle( ) && rig.reloads( ) == 0;

			// in a single player map, the modpack goes on: two files, one restart.
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );
			ok = ok && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) && rig.m_modpacks.mounted( ) &&
			     rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "restart_level" && rig.m_restarts == 0 &&
			     rig.m_modpacks.state_text( ).find( "Restarted the level" ) != std::string::npos;

			// Reload with nothing changed: no restart.
			ok = ok && rig.m_modpacks.reload( ) && rig.settle( ) && rig.reloads( ) == 1;

			// both files changed in a chamber: the Restart key's path, once.
			rig.m_state.m_challenge_mode = true;
			ok = ok && write_in( folder, "modpacks/alpha/materials/a.vmt", "\"LightmappedGeneric\" {}" ) &&
			     write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 200, 'b' ) ) &&
			     rig.m_modpacks.reload( ) && rig.settle( ) && rig.m_restarts == 1 && rig.m_commands.size( ) == 1;

			// a coop guest: the host restarts it, the state says so.
			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_coop_role      = coop_role_t::guest;
			ok = ok && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 300, 'c' ) ) &&
			     rig.m_modpacks.reload( ) && rig.settle( ) && rig.reloads( ) == 2 &&
			     rig.m_modpacks.state_text( ).find( "host restarts the level" ) != std::string::npos;

			// in the menu: a change and switching it off restart nothing.
			rig.m_state = { };
			ok          = ok && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 400, 'd' ) ) &&
			     rig.m_modpacks.reload( ) && rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", false ) &&
			     rig.settle( ) && !rig.m_modpacks.mounted( ) && rig.reloads( ) == 2;
			rig.m_modpacks.remove( );

			return ok;
		}

		// a change "Apply changes on their own" finds while a run's
		// timer goes never restarts the level: it waits for the next load and
		// applies then, without a restart. the player's own Reload still
		// restarts it, and without a run the watch's change does too.
		bool test_watch_waits_for_load( ) {
			const TempFolder folder{ "modpacks_run" };
			bool             ok = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			          write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 100, 'a' ) );

			// alpha on in a map: one restart.
			reload_rig_t rig;

			ok = ok && rig.install( folder.path( ) );
			if( !ok )
				return false;

			rig.m_modpacks.set_enabled( true );
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );
			ok = ok && rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) &&
			     rig.reloads( ) == 1;

			// a run goes: the watch's change waits, nothing restarts.
			rig.m_run_going = true;
			ok              = ok && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 200, 'b' ) );
			rig.m_modpacks.reload_changed( );
			const bool held = ok && rig.until_state( "Applies at the next load" ) && rig.m_modpacks.busy( ) &&
			                  rig.reloads( ) == 1;

			// still waiting a while later, the run still going.
			for( int frame = 0; frame < 30; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &rig.m_state } );

			const bool waits = held && rig.m_modpacks.busy( ) && rig.reloads( ) == 1;

			// the next map loads: the change applies once it is in, without a restart.
			rig.m_state.m_loading = true;
			rig.m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &rig.m_state } );
			rig.m_state.m_loading = false;
			copy_text( rig.m_state.m_map, "sp_a1_intro4" );
			const bool applied = waits && rig.settle( ) && rig.reloads( ) == 1 &&
			                     rig.m_modpacks.state_text( ).find( "Reloaded" ) != std::string::npos &&
			                     rig.m_modpacks.state_text( ).find( "Restarted" ) == std::string::npos;

			// the player's own Reload during the run restarts the level, as ever.
			ok = applied && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 300, 'c' ) ) &&
			     rig.m_modpacks.reload( ) && rig.settle( ) && rig.reloads( ) == 2;

			// no run: the watch's change restarts the level at once.
			rig.m_run_going = false;
			ok              = ok && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 400, 'd' ) );
			rig.m_modpacks.reload_changed( );
			ok = ok && rig.settle( ) && rig.reloads( ) == 3;
			rig.m_modpacks.remove( );

			return ok;
		}

		const test_t tests[]{
		    { "modpacks sound names", &test_sound_names },
		    { "modpacks crc32", &test_crc },
		    { "modpacks vpk directory", &test_vpk_directory },
		    { "modpacks own vpks", &test_pack_vpks },
		    { "modpacks vpks in the modpacks folder", &test_top_vpks },
		    { "modpacks names and paths", &test_names_and_paths },
		    { "modpacks file kinds", &test_classify },
		    { "modpacks apply rule", &test_apply_wait },
		    { "modpacks order", &test_order },
		    { "modpacks changed paths", &test_changes },
		    { "modpacks scan and build", &test_scan },
		    { "modpacks allowed textures", &test_allowed_textures },
		    { "modpacks allowed in Run mode", &test_run_allowed },
		    { "modpacks refuse physics in Run mode", &test_run_refuses_physics },
		    { "modpacks file list", &test_file_list },
		    { "modpacks texture reload rule", &test_texture_reload_rule },
		    { "modpacks watch debounce", &test_watch_debounce },
		    { "modpacks level reload rule", &test_level_reload },
		    { "modpacks apply reloads the level once", &test_apply_reloads_level },
		    { "modpacks watch waits for the next load in a run", &test_watch_waits_for_load },
		    { "modpacks approval", &test_approval },
		    { "modpacks manifest blake3", &test_manifest_blake3 },
		    { "modpacks removal", &test_removal },
		    { "modpacks scan approval", &test_scan_approval },
		    { "modpacks run mode", &test_run_mode_modpacks },
		};
	}

	test_table_t modpacks_tests( ) noexcept {
		return make_table( tests );
	}
}
