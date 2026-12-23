#include "modpacks_test_support.h"
#include "test_support.h"
#include "tests.h"

#include "abi.h"
#include "assets/asset_mounts.h"
#include "engine_signatures.h"
#include "files.h"
#include "interfaces/filesystem.h"
#include "interfaces/materials.h"
#include "modpacks/modpack_files.h"
#include "modpacks/modpack_scan.h"
#include "modpacks/modpacks.h"
#include "module.h"
#include "assets/sound_reload.h"
#include "text.h"
#include "vmt.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using modpacks::apply_wait;
		using modpacks::build_vpk;
		using modpacks::changed_paths;
		using modpacks::changes_t;
		using modpacks::find_packs;
		using modpacks::format_order;
		using modpacks::kept_tail;
		using modpacks::level_reload;
		using modpacks::level_reload_command;
		using modpacks::level_reload_t;
		using modpacks::merge_order;
		using modpacks::model_file;
		using modpacks::normalize_path;
		using modpacks::pack_order_t;
		using modpacks::packed_loose;
		using modpacks::parse_order;
		using modpacks::read_vpk_directory;
		using modpacks::reload_kind;
		using modpacks::reload_t;
		using modpacks::same_mount;
		using modpacks::scan;
		using modpacks::scan_job_t;
		using modpacks::sort_changes;
		using modpacks::sound_file;
		using modpacks::valid_pack_name;
		using modpacks::vpk_file_t;
		using modpacks::wait_t;
		using modpacks::watch_clock_t;
		using modpacks::WatchDebounce;
		using modpacks::write_vpk_directory;

		// a sound's name in the engine's table, with the characters that pick how it mixes in front,
		// as a file in the game's layout; and what the header cache rebuilds it as.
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

		// the zlib CRC-32 VPK entries carry; "123456789" is its check value.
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

		// which loose files go into the built VPKs, and how a changed one reaches the game: materials and
		// textures in place, a model's files through the model reload, sounds when first played, the rest later.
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

		// when a change of mounts may happen in a loaded map: nothing that may stream a sound comes out,
		// mounts only added at the head are fine, a model change needs the model reload. with no map, anything goes.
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

		bool file_exists( const std::string& path ) {
			std::error_code error;
			return fs::exists( fs::u8path( path ), error );
		}

		// alpha has a file of each kind, a hidden pack that doesn't count, and beta its own VPK.
		bool write_scan_packs( const TempFolder& folder ) {
			bool ok = write_in( folder, "modpacks/alpha/materials/X/Y.vmt", "\"LightmappedGeneric\" {}" ) &&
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

			return ok;
		}

		bool first_scan_lists_both_packs( const scan_result_t& first ) {
			bool ok = true;

			// each pack's files, what gets built from them and the generation.
			ok = ok && first.m_error.empty( ) && format_order( first.m_order ) == "alpha:1,beta:0" &&
			     first.m_packs.size( ) == 2 && first.m_packs[ 0 ].m_materials == 2 &&
			     first.m_packs[ 0 ].m_models == 1 && first.m_packs[ 0 ].m_sounds == 1 &&
			     first.m_packs[ 0 ].m_unused == 1 && first.m_packs[ 1 ].m_vpks == 1 && first.m_mounts.size( ) == 2 &&
			     first.m_mounts[ 0 ].m_built && !first.m_mounts[ 0 ].m_streams && first.m_mounts[ 1 ].m_built &&
			     first.m_mounts[ 1 ].m_streams && first.m_mounts[ 1 ].m_files.size( ) == 1 &&
			     first.m_mounts[ 1 ].m_files[ 0 ].m_path == "sound/s.wav" && first.m_generation == 2;

			return ok;
		}

		// the built VPK holds the materials and the models at their game paths, CRCs right.
		bool built_vpk_holds_materials_and_models( const mount_t& built ) {
			std::string               directory;
			std::string               archive;
			std::vector< vpk_file_t > files;

			bool ok = read_file( built.m_base + "_dir.vpk", directory ) &&
			          read_file( built.m_base + "_000.vpk", archive ) && read_vpk_directory( directory, files ) &&
			          files.size( ) == 3 &&
			          archive.size( ) == 1000 + std::strlen( "\"LightmappedGeneric\" {}" ) + std::strlen( "model" );

			for( const vpk_file_t& file : files )
				ok = ok &&
				     ( file.m_path == "materials/x/y.vmt" || file.m_path == "materials/x/z.vtf" ||
				       file.m_path == "models/m.mdl" ) &&
				     file.m_offset + file.m_size <= archive.size( ) &&
				     crc32( archive.data( ) + file.m_offset, file.m_size ) == file.m_crc;

			return ok;
		}

		// unchanged files keep their VPK; a changed texture rebuilds only the materials'.
		bool rescans_rebuild_what_changed( const TempFolder& folder, scan_job_t& job, const scan_result_t& first,
		                                   scan_result_t& third ) {
			const mount_t& built = first.m_mounts[ 0 ];
			bool           ok    = true;

			job.m_mounted              = first.m_mounts;
			job.m_generation           = first.m_generation;
			const scan_result_t second = scan( job );
			ok = ok && second.m_mounts.size( ) == 2 && same_mount( second.m_mounts[ 0 ], built ) &&
			     same_mount( second.m_mounts[ 1 ], first.m_mounts[ 1 ] ) && second.m_generation == 2;

			// one texture changed: a new VPK of the materials, the sounds' kept,
			// and only that path differs.
			ok    = ok && write_in( folder, "modpacks/alpha/materials/x/z.vtf", std::string( 1200, 'w' ) );
			third = scan( job );
			ok    = ok && third.m_mounts.size( ) == 2 && !same_mount( third.m_mounts[ 0 ], built ) &&
			     same_mount( third.m_mounts[ 1 ], first.m_mounts[ 1 ] ) && third.m_generation == 3 &&
			     changed_paths( first.m_mounts, third.m_mounts ) == std::vector< std::string >{ "materials/x/z.vtf" };

			return ok;
		}

		// beta on, in front: its own VPK, from a copy in the cache; the first build's VPK leaves the cache.
		bool beta_mounts_in_front( const TempFolder& folder, scan_job_t& job, const mount_t& built,
		                           const scan_result_t& third ) {
			bool ok = true;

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

			ok = ok && !file_exists( built.m_base + "_dir.vpk" ) &&
			     file_exists( third.m_mounts[ 0 ].m_base + "_000.vpk" ) &&
			     file_exists( third.m_mounts[ 1 ].m_base + "_dir.vpk" ) &&
			     file_exists( fourth.m_mounts[ 0 ].m_base + "_dir.vpk" ) &&
			     file_exists( fourth.m_mounts[ 0 ].m_base + "_000.vpk" );

			return ok;
		}

		// a modpack's loose materials and models are built into a VPK in the cache, its loose sounds into
		// another that may stream; each is reused while unchanged. a pack's own VPK mounts too.
		bool test_scan( ) {
			// the packs on disk.
			const TempFolder folder{ "modpacks" };
			bool             ok = write_scan_packs( folder );

			// scan with alpha on.
			scan_job_t job;
			job.m_packs_folder = folder.file( "modpacks" );
			job.m_cache_folder = folder.file( "cache" );
			job.m_order        = parse_order( "alpha:1" );

			ok = ok && write_in( folder, "modpacks/alpha/scripts/x.txt", "script" );

			// each pack's files and hashes, and the hash over them.
			const scan_result_t first = scan( job );

			ok = ok && first_scan_lists_both_packs( first );

			if( !ok )
				return false;

			const mount_t& built = first.m_mounts[ 0 ];
			scan_result_t  third;
			ok = built_vpk_holds_materials_and_models( built ) &&
			     rescans_rebuild_what_changed( folder, job, first, third ) &&
			     beta_mounts_in_front( folder, job, built, third );

			// a list-only read builds and mounts nothing.
			job.m_list_only            = true;
			const scan_result_t listed = scan( job );

			// a game that quits doesn't wait for the modpacks still to read.
			const std::atomic_bool stop{ true };
			job.m_stop = &stop;
			ok         = ok && scan( job ).m_packs.empty( );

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

		// packs with a single VPK, a directory with archives, and version 2 ones.
		bool write_vpk_packs( const TempFolder& folder ) {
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

			return ok;
		}

		// single: Keel.VPK alone (the nested VPK isn't one of its own); set: pak01 with both archives,
		// and stray_000.vpk alone.
		bool own_vpks_mount_from_copies( const scan_result_t& first, const std::string& cache ) {
			bool ok = true;

			ok = ok && first.m_packs.size( ) == 4 && find_pack( first, "single" ).m_vpks == 1 &&
			     find_pack( first, "single" ).m_unused == 1 && find_pack( first, "set" ).m_vpks == 2 &&
			     first.m_mounts.size( ) == 3 && first.m_mounts[ 0 ].m_pack == "single" &&
			     first.m_mounts[ 0 ].m_base == cache + "/single_1.vpk" && first.m_mounts[ 0 ].m_built &&
			     first.m_mounts[ 0 ].m_streams && first.m_mounts[ 0 ].m_files.size( ) == 1 &&
			     first.m_mounts[ 0 ].m_files[ 0 ].m_path == "materials/one.vmt" &&
			     first.m_mounts[ 1 ].m_base == cache + "/set_2" && first.m_mounts[ 1 ].m_files.size( ) == 2 &&
			     first.m_mounts[ 2 ].m_base == cache + "/set_3.vpk" && file_exists( cache + "/single_1.vpk" ) &&
			     file_exists( cache + "/set_2_dir.vpk" ) && file_exists( cache + "/set_2_000.vpk" ) &&
			     file_exists( cache + "/set_2_001.vpk" ) && file_exists( cache + "/set_3.vpk" );

			return ok;
		}

		// the game reads version 1 only: version 2 doesn't mount and says why; what it holds still names
		// the first file that isn't an allowed texture.
		bool version_2_is_reported( const scan_result_t& first ) {
			bool ok = true;

			ok = ok &&
			     find_pack( first, "newer" ).m_error == "new.vpk is a version 2 VPK: the game reads version 1 only" &&
			     find_pack( first, "newer" ).m_unlisted == "materials/one.vmt" &&
			     find_pack( first, "newphy" ).m_unlisted == "models/x.phy";

			return ok;
		}

		// an unchanged VPK keeps its copy; a changed one gets a new copy and the old one leaves the cache.
		bool vpk_copies_follow_changes( const TempFolder& folder, scan_job_t& job, const scan_result_t& first,
		                                const std::string& cache ) {
			bool ok = true;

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
			     third.m_mounts[ 1 ].m_base == cache + "/set_4" && file_exists( cache + "/set_2_dir.vpk" ) &&
			     file_exists( cache + "/set_4_001.vpk" );
			job.m_mounted             = third.m_mounts;
			job.m_generation          = third.m_generation;
			const scan_result_t after = scan( job );

			return ok && after.m_mounts.size( ) == 3 && !file_exists( cache + "/set_2_dir.vpk" ) &&
			       !file_exists( cache + "/set_2_000.vpk" ) && file_exists( cache + "/set_4_dir.vpk" ) &&
			       file_exists( cache + "/set_4_000.vpk" ) && file_exists( cache + "/single_1.vpk" );
		}

		// a modpack's own VPKs are the .vpk files at its top: a directory file with its archives, or a
		// single file VPK. each mounts from a copy in the cache; a version 2 one doesn't mount.
		bool test_pack_vpks( ) {
			const TempFolder folder{ "modpacks_vpks" };
			bool             ok = write_vpk_packs( folder );

			// scan them all on.
			scan_job_t job;
			job.m_packs_folder        = folder.file( "modpacks" );
			job.m_cache_folder        = folder.file( "cache" );
			job.m_order               = parse_order( "single:1,set:1,newer:1,newphy:1" );
			const scan_result_t first = scan( job );

			const std::string cache = fs::u8path( folder.file( "cache" ) ).generic_u8string( );
			ok = ok && own_vpks_mount_from_copies( first, cache ) && version_2_is_reported( first );

			if( !ok )
				return false;

			return vpk_copies_follow_changes( folder, job, first, cache );
		}

		// a VPK straight in the modpacks folder is a modpack of its own, named as the file is (a single
		// file, or a directory file with its archives). they list, order and mount like a folder's VPKs.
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

			const std::string cache = fs::u8path( folder.file( "cache" ) ).generic_u8string( );

			// in their order: Hats.VPK, then pack with both archives, then
			// bad (more than allowed textures, which Practice mode loads),
			// then the folder's loose file; lost is off.
			ok = ok && first.m_packs.size( ) == 5 && find_pack( first, "Hats.VPK" ).m_vpks == 1 &&
			     find_pack( first, "pack_dir.vpk" ).m_vpks == 1 && find_pack( first, "lost_000.vpk" ).m_vpks == 1 &&
			     find_pack( first, "bad.vpk" ).m_unlisted == "models/x.phy" && first.m_mounts.size( ) == 4 &&
			     first.m_mounts[ 2 ].m_pack == "bad.vpk" && !first.m_mounts[ 2 ].m_run_allowed &&
			     first.m_mounts[ 0 ].m_pack == "Hats.VPK" && first.m_mounts[ 0 ].m_files.size( ) == 1 &&
			     first.m_mounts[ 0 ].m_source == fs::u8path( folder.file( "modpacks/Hats.VPK" ) ).generic_u8string( ) &&
			     file_exists( first.m_mounts[ 0 ].m_base ) && first.m_mounts[ 1 ].m_pack == "pack_dir.vpk" &&
			     first.m_mounts[ 1 ].m_files.size( ) == 2 && file_exists( first.m_mounts[ 1 ].m_base + "_dir.vpk" ) &&
			     file_exists( first.m_mounts[ 1 ].m_base + "_000.vpk" ) &&
			     file_exists( first.m_mounts[ 1 ].m_base + "_001.vpk" ) && first.m_mounts[ 3 ].m_pack == "loose" &&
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

		// the IFileList the material system's ReloadFilesInList calls through
		// its vtable: IsFileInList is slot 0.
		struct asked_t {
			std::string m_name;
		};

		bool record_asked( void* context, const char* name ) {
			static_cast< asked_t* >( context )->m_name = name;
			return std::strcmp( name, "materials/a.vtf" ) == 0;
		}

		bool test_file_list( ) {
			// a list whose callback records the name asked about.
			asked_t       asked;
			sdk::FileList list{ &record_asked, &asked };
			const bool    yes = call_virtual< bool, const char* >( &list, 0, "materials/a.vtf" );
			const bool    no  = call_virtual< bool, const char* >( &list, 0, "materials/b.vtf" );
			call_virtual< void >( &list, 1 );

			return yes && !no && asked.m_name == "materials/b.vtf";
		}

		// a stand-in for VMaterialSystem080, logging every call in order: 131 ReloadFilesInList, 84 to 87
		// walk three materials whose slot 87 (ReportVarChanged) counts, 79 and 80 reload textures, materials.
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

		// whether the path is one of the changed ones.
		bool in_list( void* context, const char* name ) {
			const auto& paths = *static_cast< const std::vector< std::string >* >( context );
			return std::find( paths.begin( ), paths.end( ), name ) != paths.end( );
		}

		// the fake material system as the mounts get it; it stands in for the file system too.
		struct fake_engine_t {
			void*                 m_table[ 132 ]{ };
			fake_materials_t      m_material_system{ m_table };
			sdk::IMaterialSystem* m_materials   = reinterpret_cast< sdk::IMaterialSystem* >( &m_material_system );
			sdk::IFileSystem*     m_file_system = reinterpret_cast< sdk::IFileSystem* >( &m_material_system );

			fake_engine_t( ) {
				m_table[ 79 ]  = reinterpret_cast< void* >( &fake_materials_t::ReloadTextures );
				m_table[ 80 ]  = reinterpret_cast< void* >( &fake_materials_t::ReloadMaterials );
				m_table[ 84 ]  = reinterpret_cast< void* >( &fake_materials_t::First );
				m_table[ 85 ]  = reinterpret_cast< void* >( &fake_materials_t::Next );
				m_table[ 86 ]  = reinterpret_cast< void* >( &fake_materials_t::Invalid );
				m_table[ 87 ]  = reinterpret_cast< void* >( &fake_materials_t::Get );
				m_table[ 131 ] = reinterpret_cast< void* >( &fake_materials_t::ReloadFiles );
			}
		};

		// the signatures without the material mark's slots.
		game::engine_signatures_t unmarked_signatures( ) {
			game::engine_signatures_t signatures{ };
			signatures.file_system_add_vpk_file_slot     = 110;
			signatures.file_system_remove_vpk_file_slot  = 111;
			signatures.file_system_async_finish_all_slot = 44;
			signatures.material_system_reload_files_slot = 131;

			return signatures;
		}

		game::engine_signatures_t marking_signatures( ) {
			game::engine_signatures_t marking             = unmarked_signatures( );
			marking.material_system_first_material_slot   = 84;
			marking.material_system_next_material_slot    = 85;
			marking.material_system_invalid_material_slot = 86;
			marking.material_system_get_material_slot     = 87;
			marking.material_report_var_changed_slot      = 87;

			return marking;
		}

		// where the mark is known: a changed texture reloads and every material is marked after.
		bool reload_marks_materials( fake_engine_t& engine, std::vector< std::string >& changed ) {
			sdk::IMaterialSystem* materials   = engine.m_materials;
			sdk::IFileSystem*     file_system = engine.m_file_system;

			const game::engine_signatures_t marking = marking_signatures( );
			AssetMounts                     mounts;
			fake_materials_t::reset( );
			bool ok = mounts.install( file_system, materials, nullptr, Module{ }, marking ) &&
			          mounts.textures_reload( );

			// reloads both, then marks every material once, after.
			const std::vector< std::string > both{ "materials/wall.vmt", "materials/p2sr_test/solid.vtf" };
			ok = ok && mounts.reload_files( &in_list, &changed ) == 0 && fake_materials_t::log == "rwmmm" &&
			     fake_materials_t::listed == both && fake_materials_t::marked[ 0 ] == 1 &&
			     fake_materials_t::marked[ 1 ] == 1 && fake_materials_t::marked[ 2 ] == 1;

			// only a material's file: nothing to mark.
			fake_materials_t::reset( );
			std::vector< std::string > material_only{ "materials/wall.vmt" };
			ok = ok && mounts.reload_files( &in_list, &material_only ) == 0 && fake_materials_t::log == "r";

			// the full reload: materials, then textures, then the mark.
			fake_materials_t::reset( );
			mounts.reload_all( );
			ok = ok && fake_materials_t::log == "atwmmm";
			mounts.remove( );

			return ok;
		}

		// where it isn't: a loaded texture stays and is only counted.
		bool reload_without_mark_keeps_textures( fake_engine_t& engine, std::vector< std::string >& changed ) {
			sdk::IMaterialSystem* materials   = engine.m_materials;
			sdk::IFileSystem*     file_system = engine.m_file_system;

			const game::engine_signatures_t signatures = unmarked_signatures( );
			AssetMounts                     mounts;
			fake_materials_t::reset( );
			bool ok = mounts.install( file_system, materials, nullptr, Module{ }, signatures ) &&
			          !mounts.textures_reload( );

			// the material reloads; the loaded texture stays, counted.
			ok = ok && mounts.reload_files( &in_list, &changed ) == 1 && fake_materials_t::log == "r" &&
			     fake_materials_t::listed.size( ) == 1 && fake_materials_t::listed[ 0 ] == "materials/wall.vmt";

			// the full reload leaves the textures too.
			fake_materials_t::reset( );
			mounts.reload_all( );
			ok = ok && fake_materials_t::log == "a";
			mounts.remove( );

			return ok;
		}

		// a reloaded texture gets new handles, so every material is marked changed right after; a
		// material's own file always reloads, and alone marks nothing.
		bool test_texture_reload_rule( ) {
			fake_engine_t engine;

			// the wall's material and the solid texture changed; "other" didn't.
			std::vector< std::string > changed{ "materials/p2sr_test/solid.vtf", "materials/wall.vmt" };

			const bool marked = reload_marks_materials( engine, changed );
			const bool kept   = reload_without_mark_keeps_textures( engine, changed );

			return marked && kept;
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

		// a change applied in a map restarts the level as the mode offers: a chamber by the Restart key, single
		// player with restart_level, a coop host for both; never in the menu, a load or a demo, nor a coop guest.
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

		constexpr test_t tests[]{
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
		    { "modpacks file list", &test_file_list },
		    { "modpacks texture reload rule", &test_texture_reload_rule },
		    { "modpacks watch debounce", &test_watch_debounce },
		    { "modpacks level reload rule", &test_level_reload },
		};
	}

	test_table_t modpacks_tests( ) noexcept {
		return make_table( tests );
	}
}
