// a modpack's files and folders the client can't list or read: they are passed over, and the page says so.

#include "modpacks_test_support.h"
#include "test_support.h"
#include "tests.h"

#include "linux_build.h"
#include "modpacks/modpack_files.h"
#include "modpacks/modpack_scan.h"
#include "modpacks/vpk.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		using modpacks::build_vpk;
		using modpacks::parse_order;
		using modpacks::scan;
		using modpacks::scan_job_t;
		using modpacks::write_vpk_directory;

		// a file in the modpacks folder with a path write_in can't take.
		bool write_wide( const TempFolder& folder, const wchar_t* name ) {
			const fs::path  file = fs::u8path( folder.file( "modpacks" ) ) / name;
			std::error_code error;
			fs::create_directories( file.parent_path( ), error );
			std::ofstream{ file } << "x";

			return fs::exists( file, error );
		}

		// Windows takes names no text can hold, here with half of a UTF-16 pair. a modpack with one is left out, shown
		// with a '?'; a modpack's file with one isn't loaded, only counted. the scan goes on.
		bool test_broken_names( ) {
			if( os::linux_build )
				return true;

			// a modpack in two files and one with a good file. such names next to them, and inside: a file's, a
			// folder's and a VPK's.
			const TempFolder folder{ "modpacks_broken_names" };

			bool ok = write_in( folder, "modpacks/pack_dir.vpk", write_vpk_directory( { { "a.vmt", 1, 3, 0 } } ) ) &&
			          write_in( folder, "modpacks/pack_000.vpk", "one" ) &&
			          write_in( folder, "modpacks/loose/materials/good.vmt", "good" );

			for( const wchar_t* name : { L"b\xD800.vpk", L"HD\xD800/a.vmt", L"loose/materials/bad\xD800.vmt",
			                             L"loose/materials/deep\xD800/inside.vmt", L"loose/own\xD800.vpk" } )
				ok = ok && write_wide( folder, name );

			scan_job_t job;
			job.m_packs_folder         = folder.file( "modpacks" );
			job.m_cache_folder         = folder.file( "cache" );
			job.m_order                = parse_order( "loose:1,pack_dir.vpk:0" );
			const scan_result_t result = scan( job );
			if( !ok || result.m_packs.size( ) != 2 || result.m_mounts.size( ) != 1 )
				return false;

			// the good file alone is mounted and in the manifest.
			const pack_info_t& loose = result.m_packs[ 0 ];

			return loose.m_error.empty( ) && loose.m_materials == 1 && loose.m_vpks == 0 && loose.m_unused == 3 &&
			       loose.m_manifest.size( ) == 1 && loose.m_manifest[ 0 ].m_path == "materials/good.vmt" &&
			       result.m_mounts[ 0 ].m_files.size( ) == 1 &&
			       result.m_left_out == std::vector< std::string >{ "HD?", "b?.vpk" };
		}

		// a folder in a modpack's materials that nobody can open. on Windows its path is longer than the 260 characters
		// it takes, which only this prefix gets around; on Linux it is without permission. false when it opens all the
		// same, as it does for the root user.
		bool make_closed_folder( const TempFolder& folder, const std::string& name, fs::path& closed ) {
			const fs::path path = fs::u8path( folder.file( "modpacks/partial/materials" ) ) / name;
			closed              = os::linux_build ? fs::path{ } : fs::path{ "\\\\?\\" };
			closed += fs::path{ path }.make_preferred( );

			std::error_code error;
			fs::create_directories( closed, error );
			std::ofstream{ closed / "inside.vmt" } << "x";
			if( os::linux_build )
				fs::permissions( closed, fs::perms::none, error );

			const fs::directory_iterator first{ path, error };
			return static_cast< bool >( error );
		}

		// so that the test's folder can be deleted.
		void delete_closed_folder( const fs::path& closed ) {
			std::error_code error;
			if( os::linux_build )
				fs::permissions( closed, fs::perms::owner_all, error );

			fs::remove_all( closed, error );
		}

		// a modpack with a folder that can't be opened: the row names it, and the files around it are loaded.
		bool test_closed_folder( ) {
			const TempFolder folder{ "modpacks_closed_folder" };

			const bool written = write_in( folder, "modpacks/partial/materials/a.vmt", "a" ) &&
			                     write_in( folder, "modpacks/partial/materials/z.vmt", "z" ) &&
			                     write_in( folder, "modpacks/partial/models/z.mdl", "z" );

			const std::string deep( 100, 'm' );
			fs::path          closed;
			if( !make_closed_folder( folder, os::linux_build ? "locked" : deep + "/" + deep, closed ) ) {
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
		    { "modpacks file that can't be read", &test_unread_file },
		};
	}

	test_table_t modpacks_unread_tests( ) noexcept {
		return make_table( tests );
	}
}
