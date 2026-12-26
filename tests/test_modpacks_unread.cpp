// a modpack's files and folders the client can't list or read: they are passed over, and the page says so.

#include "folders_test_support.h"
#include "modpacks_test_support.h"
#include "test_support.h"
#include "tests.h"

#include "modpacks/modpack_files.h"
#include "modpacks/modpack_scan.h"
#include "modpacks/vpk.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		using modpacks::build_vpk;
		using modpacks::parse_order;
		using modpacks::scan;
		using modpacks::scan_job_t;
		using modpacks::write_vpk_directory;

		// Windows takes names no text can hold, here with half of a UTF-16 pair. a modpack with one is left out, shown
		// with a '?'; a modpack's file with one isn't loaded, only counted. the scan goes on.
		bool test_broken_names( ) {
			if( os::linux_build )
				return true;

			// a modpack in two files and one with a good file. such names next to them, and inside: a file's, a
			// folder's and a VPK's.
			const TempFolder folder{ "modpacks_broken_names" };

			bool passed = write_in( folder, "modpacks/pack_dir.vpk", write_vpk_directory( { { "a.vmt", 1, 3, 0 } } ) ) &&
			              write_in( folder, "modpacks/pack_000.vpk", "one" ) &&
			              write_in( folder, "modpacks/loose/materials/good.vmt", "good" );

			for( const wchar_t* name : { L"b\xD800.vpk", L"HD\xD800/a.vmt", L"loose/materials/bad\xD800.vmt",
			                             L"loose/materials/deep\xD800/inside.vmt", L"loose/own\xD800.vpk" } )
				passed = passed && write_unnamed( fs::u8path( folder.file( "modpacks" ) ), name );

			// and one in the client's own cache, which holds nothing but what it built: it goes.
			const fs::path cache = fs::u8path( folder.file( "cache" ) );
			passed               = passed && write_unnamed( cache, L"old\xD800.vpk" );

			scan_job_t job;
			job.m_packs_folder         = folder.file( "modpacks" );
			job.m_cache_folder         = folder.file( "cache" );
			job.m_order                = parse_order( "loose:1,pack_dir.vpk:0" );
			const scan_result_t result = scan( job );
			if( !passed || result.m_packs.size( ) != 2 || result.m_mounts.size( ) != 1 || fs::exists( cache / L"old\xD800.vpk" ) )
				return false;

			// the good file alone is mounted and in the manifest.
			const pack_info_t& loose = result.m_packs[ 0 ];

			return loose.m_error.empty( ) && loose.m_materials == 1 && loose.m_vpks == 0 && loose.m_unused == 3 &&
			       loose.m_manifest.size( ) == 1 && loose.m_manifest[ 0 ].m_path == "materials/good.vmt" &&
			       result.m_mounts[ 0 ].m_files.size( ) == 1 &&
			       result.m_left_out == std::vector< std::string >{ "HD?", "b?.vpk" };
		}

		// a modpack with a folder that can't be opened: the row names it, and the files around it are loaded.
		bool test_closed_folder( ) {
			const TempFolder folder{ "modpacks_closed_folder" };

			const bool written = write_in( folder, "modpacks/partial/materials/a.vmt", "a" ) &&
			                     write_in( folder, "modpacks/partial/materials/z.vmt", "z" ) &&
			                     write_in( folder, "modpacks/partial/models/z.mdl", "z" );

			const std::string deep( 100, 'm' );
			const fs::path    materials = fs::u8path( folder.file( "modpacks/partial/materials" ) );
			fs::path          closed;
			if( !make_closed_folder( materials / ( os::linux_build ? "locked" : deep + "/" + deep ), "inside.vmt", closed ) ) {
				delete_closed_folder( closed );
				return os::linux_build;
			}

			scan_job_t job;
			job.m_packs_folder         = folder.file( "modpacks" );
			job.m_cache_folder         = folder.file( "cache" );
			job.m_order                = parse_order( "partial:1" );
			const scan_result_t result = scan( job );
			delete_closed_folder( closed );
			if( !written || result.m_packs.size( ) != 1 || result.m_mounts.size( ) != 1 )
				return false;

			// a long path is cut after 159 bytes.
			const std::string cut        = "materials/" + deep + "/" + deep.substr( 0, 48 ) + "\xE2\x80\xA6";
			const std::string on_linux   = "the folder materials/locked isn't loaded: the client has no access to it";
			const std::string on_windows = "the folder " + cut + " isn't loaded: its path may be too long";

			const pack_info_t& pack = result.m_packs[ 0 ];
			const bool         line = text_is( pack.m_error.c_str( ), ( os::linux_build ? on_linux : on_windows ).c_str( ) );

			return line && pack.m_materials == 2 && pack.m_models == 1 && result.m_mounts[ 0 ].m_files.size( ) == 3;
		}

		// one that can't be opened and has no name either: the row shows what it can of it.
		bool test_closed_unnamed_folder( ) {
			if( os::linux_build )
				return true;

			const TempFolder  folder{ "modpacks_closed_unnamed" };
			const bool        written = write_in( folder, "modpacks/partial/materials/a.vmt", "a" );
			const std::string deep( 100, 'm' );

			fs::path path = fs::u8path( folder.file( "modpacks/partial/materials" ) ) / deep / deep;
			fs::path closed;
			path += L"\xD800";
			const bool made = make_closed_folder( path, "inside.vmt", closed );

			scan_job_t job;
			job.m_packs_folder         = folder.file( "modpacks" );
			job.m_cache_folder         = folder.file( "cache" );
			job.m_order                = parse_order( "partial:1" );
			const scan_result_t result = scan( job );
			delete_closed_folder( closed );

			const std::string line = "the folder " + deep + "? isn't loaded: its path may be too long";
			return written && made && result.m_packs.size( ) == 1 && result.m_packs[ 0 ].m_materials == 1 &&
			       text_is( result.m_packs[ 0 ].m_error.c_str( ), line.c_str( ) );
		}

		// a loose file that can't be read: the row names it, and cuts a long path so that the reason still fits.
		bool test_unread_file( ) {
			const TempFolder  folder{ "modpacks_unread_file" };
			const std::string deep = "materials/" + std::string( 300, 'm' ) + ".vtf";

			const std::pair< std::string, std::string > cases[]{
			    { "materials/a.vtf", "materials/a.vtf can't be read" },
			    { deep, deep.substr( 0, 159 ) + "\xE2\x80\xA6 can't be read" },
			};

			for( const auto& [ path, line ] : cases ) {
				std::string error;
				if( build_vpk( folder.path( ), { { path, { path, 1, 0 } } }, folder.file( "pak01" ), error ) ||
				    !text_is( error.c_str( ), line.c_str( ) ) )
					return false;
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "modpacks names that are no text", &test_broken_names },
		    { "modpacks folder that can't be opened", &test_closed_folder },
		    { "modpacks folder that can't be opened or named", &test_closed_unnamed_folder },
		    { "modpacks file that can't be read", &test_unread_file },
		};
	}

	test_table_t modpacks_unread_tests( ) noexcept {
		return make_table( tests );
	}
}
