#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/game_files.h"
#include "demos/stamp_summary.h"
#include "demos/stock_archives.h"
#include "files.h"
#include "folders_test_support.h"
#include "modpacks/vpk.h"
#include "test_support.h"
#include "tests.h"
#include "user_data.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// what a demo says of the game's files and VPKs: a made-up game folder is looked at, and the demo read back.
namespace p2sr::tests {
	namespace {
		namespace fs    = std::filesystem;
		namespace stamp = demos::stamp;

		using lines_t = std::vector< std::string >;

		std::uint32_t crc_of( const std::string& text ) {
			return crc32( text.data( ), text.size( ) );
		}

		std::string crc_text_of( const std::string& path ) {
			std::uint32_t crc{ };
			file_crc32( path, crc );

			return stamp::crc_text( crc );
		}

		// a game folder, the client's own data and a folder elsewhere, all of which the game looks in.
		struct game_t {
			game_t( ) {
				m_places.m_game_root     = m_game.path( );
				m_places.m_client_folder = m_client.path( );
				m_places.m_mounts_known  = true;
			}

			// a folder of the game's, mounted after the others.
			void mount( const std::string& folder ) {
				m_places.m_mounted.m_folders.push_back( folder );
			}

			// one look, as the worker does it.
			demos::content_scan_t look( ) {
				m_files.ask( );
				m_files.look( m_places, m_stop );

				return scan( );
			}

			demos::content_scan_t scan( ) const {
				demos::content_scan_t scan;
				m_files.visit( &copy_scan, &scan );

				return scan;
			}

			static void copy_scan( void* scan, const demos::content_scan_t& found ) {
				*static_cast< demos::content_scan_t* >( scan ) = found;
			}

			TempFolder              m_game{ "game_files" };
			TempFolder              m_client{ "game_files_client" };
			TempFolder              m_elsewhere{ "game_files_elsewhere" };
			demos::content_places_t m_places;
			demos::GameFiles        m_files;
			std::atomic_bool        m_stop{ };
		};

		// the lists as lines, to compare and to print.
		lines_t file_lines( const demos::content_scan_t& scan ) {
			lines_t lines;

			for( const demos::checked_file_t& file : scan.m_files )
				lines.push_back( file.m_name + ": " + ( file.m_problem ? file.m_problem : stamp::crc_text( file.m_crc ) ) );

			return lines;
		}

		lines_t unread_lines( const demos::content_scan_t& scan ) {
			lines_t lines;

			for( const demos::unread_t& unread : scan.m_unread )
				lines.push_back( std::string{ stamp::content_kind_name( unread.m_kind ) } + " " + unread.m_name + ": " +
				                 unread.m_problem );

			return lines;
		}

		lines_t mount_lines( const demos::content_places_t& places ) {
			lines_t lines;

			for( const stamp::mount_t& mount : places.mounts( ) )
				lines.push_back( std::string{ stamp::content_kind_name( mount.m_kind ) } + " " + mount.m_name );

			return lines;
		}

		lines_t archive_lines( const demos::content_scan_t& scan ) {
			lines_t lines;

			for( const stamp::archive_t& archive : scan.m_archives )
				lines.push_back( archive.m_name + ", " + std::to_string( archive.m_count ) + ", " + archive.m_result );

			return lines;
		}

		bool same( const char* what, const lines_t& found, const lines_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& line : found )
				std::printf( "    %s\n", line.c_str( ) );

			return false;
		}

		bool result_is( const demos::content_scan_t& scan, const std::string& expected ) {
			const bool as_expected = demos::scan_result( scan ) == expected;

			if( !as_expected )
				std::printf( "  the scan is %s\n", demos::scan_result( scan ) );

			return as_expected;
		}

		// -- the folders --

		// base, update, three DLCs, the client's folder and one elsewhere, in the game's order. the same path in two of them
		// is two files, one with capitals is found, and a DLC that isn't mounted is there too.
		bool test_game_folders( ) {
			game_t game;

			const bool written = put_file( game.m_game.file( "portal2/scripts/vscripts/a.nut" ), "base" ) &&
			                     put_file( game.m_game.file( "portal2/cfg/config.cfg" ), "private" ) &&
			                     put_file( game.m_game.file( "update/scripts/vscripts/a.nut" ), "update" ) &&
			                     put_file( game.m_game.file( "portal2_dlc1/scripts/talker/chell.txt" ), "one" ) &&
			                     put_file( game.m_game.file( "portal2_dlc2/scripts/b.nut" ), "two" ) &&
			                     put_file( game.m_game.file( "portal2_dlc10/Scripts/VScripts/Mixed.NUT" ), "ten" ) &&
			                     put_file( game.m_game.file( "portal2_dlc3/scripts/late.nut" ), "three" ) &&
			                     put_file( game.m_client.file( "modpacks/new/scripts/c.nut" ), "client" ) &&
			                     put_file( game.m_elsewhere.file( "scripts/d.nut" ), "elsewhere" );

			game.mount( game.m_client.file( "modpacks/new" ) );
			game.mount( game.m_game.file( "portal2_dlc10" ) );
			game.mount( game.m_game.file( "update/" ) );
			game.mount( game.m_game.file( "PORTAL2_dlc2" ) );
			game.mount( game.m_game.file( "portal2_dlc1" ) );
			game.mount( game.m_game.file( "portal2" ) );
			game.mount( game.m_elsewhere.path( ) );

			// a name's case is the disk's own on Linux.
			if( os::linux_build )
				game.m_places.m_mounted.m_folders[ 3 ] = game.m_game.file( "portal2_dlc2" );

			const std::string dlc2 = os::linux_build ? "portal2_dlc2" : "PORTAL2_dlc2";

			const lines_t mounts{ "folder client/modpacks/new", "folder portal2_dlc10", "folder update", "folder " + dlc2,
			                      "folder portal2_dlc1", "folder portal2", "folder outside 7" };

			lines_t files{
			    dlc2 + "/scripts/b.nut: " + stamp::crc_text( crc_of( "two" ) ),
			    "client/modpacks/new/scripts/c.nut: " + stamp::crc_text( crc_of( "client" ) ),
			    "outside 7/scripts/d.nut: " + stamp::crc_text( crc_of( "elsewhere" ) ),
			    "portal2/scripts/vscripts/a.nut: " + stamp::crc_text( crc_of( "base" ) ),
			    "portal2_dlc1/scripts/talker/chell.txt: " + stamp::crc_text( crc_of( "one" ) ),
			    "portal2_dlc10/Scripts/VScripts/Mixed.NUT: " + stamp::crc_text( crc_of( "ten" ) ),
			    "portal2_dlc3/scripts/late.nut: " + stamp::crc_text( crc_of( "three" ) ),
			    "update/scripts/vscripts/a.nut: " + stamp::crc_text( crc_of( "update" ) ),
			};
			std::sort( files.begin( ), files.end( ) );

			const demos::content_scan_t scan = game.look( );

			return written && same( "mounts", mount_lines( game.m_places ), mounts ) &&
			       same( "files", file_lines( scan ), files ) && same( "unread", unread_lines( scan ), { } ) &&
			       result_is( scan, "complete" ) && game.m_files.finished( );
		}

		// what can't be opened is named with its reason, and everything else is still there.
		bool test_unread_content( ) {
			game_t     game;
			const bool written = put_file( game.m_game.file( "portal2/scripts/a.nut" ), "a" ) &&
			                     put_file( game.m_game.file( "portal2/scripts/z.nut" ), "z" );

			const fs::path    scripts = fs::u8path( game.m_game.file( "portal2/scripts" ) );
			const std::string deep    = os::linux_build ? "deep" : std::string( 220, 'm' );
			fs::path          folder, file;

			const bool made = make_closed_folder( scripts / deep, "inside.nut", folder ) &&
			                  make_closed_file( scripts, "closed", ".nut", file );

			game.mount( game.m_game.file( "portal2_dlc4" ) );
			game.mount( game.m_game.file( "portal2" ) );

			const demos::content_scan_t scan = game.look( );
			delete_closed_folder( folder );
			delete_closed_folder( file );

			// the root user of a Linux machine can open them all.
			if( !made )
				return os::linux_build;

			const lines_t files{ "portal2/scripts/a.nut: " + stamp::crc_text( crc_of( "a" ) ),
			                     "portal2/scripts/" + path_text( file.filename( ) ) + ": the file couldn't be read",
			                     "portal2/scripts/z.nut: " + stamp::crc_text( crc_of( "z" ) ) };
			const lines_t unread{ "root folder portal2_dlc4: the folder isn't on disk",
			                      "folder portal2/scripts/" + deep + ": the folder couldn't be opened" };

			return written && same( "files", file_lines( scan ), files ) && same( "unread", unread_lines( scan ), unread ) &&
			       result_is( scan, "incomplete" );
		}

		// a folder that is a link is looked into, and one that leads back isn't twice.
		bool test_linked_folders( ) {
			game_t          game;
			std::error_code error;

			const bool written = put_file( game.m_game.file( "portal2/scripts/a.nut" ), "a" ) &&
			                     put_file( game.m_elsewhere.file( "b.nut" ), "b" );

			const fs::path scripts = fs::u8path( game.m_game.file( "portal2/scripts" ) );
			fs::create_directory_symlink( fs::u8path( game.m_elsewhere.path( ) ), scripts / "linked", error );

			if( !error )
				fs::create_directory_symlink( fs::u8path( game.m_game.file( "portal2" ) ), scripts / "round", error );

			if( !error )
				fs::create_symlink( scripts / "gone", scripts / "lost.nut", error );

			// Windows makes a link only with extra rights: without them this is skipped.
			if( error ) {
				std::printf( "    game files linked folders: skipped (%s)\n", error.message( ).c_str( ) );
				return !os::linux_build;
			}

			game.mount( game.m_game.file( "portal2" ) );
			const demos::content_scan_t scan = game.look( );

			lines_t unread = unread_lines( scan );
			std::sort( unread.begin( ), unread.end( ) );

			return written &&
			       same( "files", file_lines( scan ),
			             { "portal2/scripts/a.nut: " + stamp::crc_text( crc_of( "a" ) ),
			               "portal2/scripts/linked/b.nut: " + stamp::crc_text( crc_of( "b" ) ) } ) &&
			       same( "unread", unread,
			             { "file portal2/scripts/lost.nut: a link to a file that isn't on disk",
			               "folder portal2/scripts/round: a link to a folder that is listed already" } );
		}

		// a look that was cut short says what it didn't come to, and the next one has only what changed to read.
		bool test_unfinished_look( ) {
			game_t     game;
			const bool written = put_file( game.m_game.file( "portal2/scripts/a.nut" ), "a" );
			game.mount( game.m_game.file( "portal2" ) );

			game.m_stop                      = true;
			const demos::content_scan_t half = game.look( );

			const bool open = same( "open", file_lines( half ), { "portal2/scripts/a.nut: not read yet" } ) &&
			                  result_is( half, "unfinished" ) && !game.m_files.finished( );

			// the first look was asked for and never ended: the next two end both.
			game.m_stop = false;
			game.m_files.look( game.m_places, game.m_stop );
			const bool put = put_file( game.m_game.file( "portal2/scripts/a.nut" ), "changed" );

			const demos::content_scan_t whole = game.look( );

			return written && open && put && result_is( whole, "complete" ) &&
			       same( "read again", file_lines( whole ),
			             { "portal2/scripts/a.nut: " + stamp::crc_text( crc_of( "changed" ) ) } );
		}

		// -- the VPKs --

		// two packs: the second has another version of one entry, and one more.
		bool write_packs( const game_t& game ) {
			const std::vector< modpacks::vpk_file_t > known{ { "scripts/vscripts/glados.nut", 0x11111111, 1, 0 },
			                                                 { "maps/sp_a1_intro1.bsp", 0x22222222, 2, 1 } };
			const std::vector< modpacks::vpk_file_t > changed{ { "scripts/vscripts/glados.nut", 0x33333333, 1, 0 },
			                                                   { "maps/sp_a1_intro1.bsp", 0x22222222, 2, 1 },
			                                                   { "scripts/vscripts/added.nut", 0x44444444, 1, 3 } };

			return put_file( game.m_game.file( "portal2_dlc3/pak01_dir.vpk" ), modpacks::write_vpk_directory( known ) ) &&
			       put_file( game.m_game.file( "portal2_dlc3/pak02_dir.vpk" ), modpacks::write_vpk_directory( changed ) );
		}

		// "<CRC-32> <path>", in the directory's order.
		lines_t entry_lines( const stamp::archive_t& archive ) {
			lines_t lines;

			for( const stamp::archive_file_t& file : archive.m_files )
				lines.push_back( stamp::crc_text( file.m_crc ) + " " + file.m_path );

			return lines;
		}

		// every entry of both, in the order the packs are mounted in.
		bool test_archives( ) {
			game_t            game;
			const std::string first = game.m_game.file( "portal2_dlc3/pak01_dir.vpk" );
			const std::string next  = game.m_game.file( "portal2_dlc3/pak02_dir.vpk" );

			if( !write_packs( game ) )
				return false;

			game.m_places.m_mounted.m_archives = { first, next };
			const demos::content_scan_t scan   = game.look( );

			// what a moderator compares: the same path with another CRC-32, and the added one.
			const bool entries = scan.m_archives.size( ) == 2 &&
			                     same( "the known one", entry_lines( scan.m_archives[ 0 ] ),
			                           { "22222222 maps/sp_a1_intro1.bsp", "11111111 scripts/vscripts/glados.nut" } ) &&
			                     same( "the changed one", entry_lines( scan.m_archives[ 1 ] ),
			                           { "22222222 maps/sp_a1_intro1.bsp", "33333333 scripts/vscripts/glados.nut",
			                             "44444444 scripts/vscripts/added.nut" } );

			blake3_digest_t hash{ };
			const bool      identity = file_blake3( first, hash ) && hash == scan.m_archives[ 0 ].m_hash;

			// the other way round.
			game.m_places.m_mounted.m_archives = { next, first };
			const lines_t reverse{ "portal2_dlc3/pak02_dir.vpk, 3, every entry is listed",
			                       "portal2_dlc3/pak01_dir.vpk, 2, every entry is listed" };

			return entries && identity && result_is( scan, "complete" ) &&
			       same( "reverse", archive_lines( game.look( ) ), reverse ) &&
			       same( "reverse mounts", mount_lines( game.m_places ),
			             { "archive portal2_dlc3/pak02_dir.vpk", "archive portal2_dlc3/pak01_dir.vpk" } );
		}

		// the mounts change after a look has listed everything: what it reads from there on goes nowhere, whether that is a
		// VPK or a file, and the next look has what is mounted now.
		bool overtaken_look( bool with_packs ) {
			game_t            game;
			const std::string first = game.m_game.file( "portal2_dlc3/pak01_dir.vpk" );
			const std::string next  = game.m_game.file( "portal2_dlc3/pak02_dir.vpk" );

			if( !write_packs( game ) || !put_file( game.m_game.file( "portal2/scripts/a.nut" ), "a" ) )
				return false;

			game.mount( game.m_game.file( "portal2" ) );

			if( with_packs )
				game.m_places.m_mounted.m_archives = { first, next };

			game.m_files.ask( );
			const demos::GameFiles::listing_t listing = game.m_files.list( game.m_places );
			const bool                        listed  = !game.scan( ).m_files.empty( );

			// the first pack goes.
			game.m_places.m_mounted.m_archives = { next };
			game.m_files.ask( );
			game.m_files.read( listing, game.m_stop );

			const demos::content_scan_t between = game.scan( );
			const bool                  open    = result_is( between, "unfinished" ) && !game.m_files.finished( ) && between.m_files.empty( ) &&
			                  between.m_archives.empty( ) &&
			                  same( "between", unread_lines( between ), { "mounts of the game: not listed yet" } );

			// the worker comes to the second one.
			game.m_files.look( game.m_places, game.m_stop );
			const demos::content_scan_t whole = game.scan( );

			return listed && open && result_is( whole, "complete" ) &&
			       same( "the packs now", archive_lines( whole ),
			             { "portal2_dlc3/pak02_dir.vpk, 3, every entry is listed" } ) &&
			       same( "the files now", file_lines( whole ),
			             { "portal2/scripts/a.nut: " + stamp::crc_text( crc_of( "a" ) ),
			               "portal2_dlc3/pak01_dir.vpk: " + crc_text_of( first ),
			               "portal2_dlc3/pak02_dir.vpk: " + crc_text_of( next ) } );
		}

		bool test_overtaken_look( ) {
			return overtaken_look( true ) && overtaken_look( false );
		}

		// a damaged directory, a file that is no VPK, and one that is mounted and gone. each is named, with what there is.
		bool test_broken_archives( ) {
			game_t      game;
			std::string bytes;

			if( !write_packs( game ) || !read_file( game.m_game.file( "portal2_dlc3/pak02_dir.vpk" ), bytes ) )
				return false;

			// one that ends before its tree does, and one whose tree ends within its last entry.
			constexpr std::size_t tree_size_at{ 8 };
			bytes.resize( bytes.size( ) - 12 );
			const bool cut        = put_file( game.m_game.file( "portal2_dlc3/pak03_dir.vpk" ), bytes );
			bytes[ tree_size_at ] = static_cast< char >( bytes[ tree_size_at ] - 12 );

			const bool written = cut && put_file( game.m_game.file( "portal2_dlc3/pak02_dir.vpk" ), bytes ) &&
			                     put_file( game.m_game.file( "portal2_dlc3/pak04_dir.vpk" ), "no VPK" );

			for( const char* name : { "pak02_dir.vpk", "pak03_dir.vpk", "pak04_dir.vpk", "pak05_dir.vpk" } )
				game.m_places.m_mounted.m_archives.push_back( game.m_game.file( "portal2_dlc3/" ) + name );

			const demos::content_scan_t scan = game.look( );

			return written &&
			       same( "archives", archive_lines( scan ),
			             { "portal2_dlc3/pak02_dir.vpk, 2, MALFORMED, not every entry is listed",
			               "portal2_dlc3/pak03_dir.vpk, 0, MALFORMED, not every entry is listed",
			               "portal2_dlc3/pak04_dir.vpk, 0, MALFORMED, not every entry is listed",
			               "portal2_dlc3/pak05_dir.vpk, 0, the file isn't on disk" } ) &&
			       scan.m_archives[ 0 ].m_files.size( ) == 2 && result_is( scan, "incomplete" ) &&
			       demos::count_files( scan ).m_archives_unread == 4;
		}

		// more entries than a demo lists: the first ones are, and it says that some aren't.
		bool test_many_entries( ) {
			game_t                              game;
			std::vector< modpacks::vpk_file_t > files;

			for( std::uint32_t index = 0; index < demos::GameFiles::max_entries - 1; ++index )
				files.push_back( { "materials/" + std::to_string( index ) + ".vmt", index, 1, index } );

			const bool written =
			    write_packs( game ) &&
			    put_file( game.m_game.file( "portal2_dlc3/pak09_dir.vpk" ), modpacks::write_vpk_directory( files ) );

			for( const char* name : { "pak09_dir.vpk", "pak01_dir.vpk", "pak02_dir.vpk" } )
				game.m_places.m_mounted.m_archives.push_back( game.m_game.file( "portal2_dlc3/" ) + name );

			const lines_t archives{
			    "portal2_dlc3/pak09_dir.vpk, " + std::to_string( files.size( ) ) + ", every entry is listed",
			    "portal2_dlc3/pak01_dir.vpk, 2, INCOMPLETE, the first 1 entries are listed",
			    "portal2_dlc3/pak02_dir.vpk, 3, INCOMPLETE, the first 0 entries are listed",
			};

			return written && same( "archives", archive_lines( game.look( ) ), archives );
		}

		// the game doesn't say what it looks in: the VPKs of its folders are listed, and it isn't taken for everything.
		bool test_unknown_mounts( ) {
			game_t     game;
			const bool written           = write_packs( game );
			game.m_places.m_mounts_known = false;

			const demos::content_scan_t scan = game.look( );

			return written && same( "mounts", mount_lines( game.m_places ), { } ) && scan.m_archives.size( ) == 2 &&
			       same( "unread", unread_lines( scan ), { "mounts of the game: the game didn't say what is mounted" } ) &&
			       result_is( scan, "incomplete" );
		}

		// each of the game's own VPKs is known by its hash, and any other isn't.
		bool test_stock_archives( ) {
			for( const demos::stock_archive_t& stock : demos::stock_archives ) {
				blake3_digest_t hash{ };

				if( !parse_hex( stock.m_blake3, std::strlen( stock.m_blake3 ), hash.data( ), hash.size( ) ) ||
				    demos::stock_file( blake3_hex( hash ) ) != stock.m_file )
					return false;

				hash[ 0 ] ^= 1;

				if( demos::stock_file( blake3_hex( hash ) ) )
					return false;
			}

			return true;
		}

		// -- in a demo --

		const game_t*    g_game;           // what the stamps are told of
		std::atomic_bool g_game_known{ };  // the client knows the game folder
		bool             g_pack_gone{ };   // the last pack isn't mounted any more

		std::string game_root( ) {
			return g_game_known ? g_game->m_places.m_game_root : std::string{ };
		}

		bool game_mounts( void*, mounted_content_t& content ) {
			content = g_game->m_places.m_mounted;

			if( g_pack_gone )
				content.m_archives.pop_back( );

			return true;
		}

		std::string hash_of( const std::string& path ) {
			blake3_digest_t hash{ };
			file_blake3( path, hash );

			return blake3_hex( hash );
		}

		// the lines p2sr_demo_verify prints that start with one of these, without the tick.
		lines_t verify_lines( const std::string& path ) {
			stamp::report_t report;
			lines_t         lines, wanted;

			if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
				return { "the demo doesn't read" };

			demos::print_report( report, &collect_line, &lines );

			for( const std::string& line : lines ) {
				const std::size_t text = starts_with( line, "start, tick" ) ? line.find( ": " ) + 2 : 0;

				for( const char* start : { "mounted ", "VPK ", "file ", "not read: ", "game files: " } ) {
					if( starts_with( line.substr( text ), start ) )
						wanted.push_back( line.substr( text ) );
				}
			}

			return wanted;
		}

		// a demo that closed before the look ended says what it had, and the next one has everything. another mount during a
		// recording gets a look of its own.
		bool test_files_in_demos( ) {
			game_t game;
			g_game       = &game;
			g_game_known = false;
			g_pack_gone  = false;

			const std::string first = game.m_game.file( "portal2_dlc3/pak01_dir.vpk" );
			const std::string next  = game.m_game.file( "portal2_dlc3/pak02_dir.vpk" );

			if( !write_packs( game ) || !put_file( game.m_game.file( "portal2/scripts/a.nut" ), "a" ) )
				return false;

			game.mount( game.m_game.file( "portal2" ) );
			game.m_places.m_mounted.m_archives = { first, next };

			Events                  events;
			FakeSink                sink;
			demos::DemoStamps       stamps;
			demos::stamps_sources_t sources = stamp_sources( events, sink );
			sources.m_game_root             = &game_root;
			sources.m_mounted               = &game_mounts;

			if( !stamps.install( sources ) )
				return false;

			// the worker waits for the game folder all the while.
			const std::string early = game.m_client.file( "early.dem" ), late = game.m_client.file( "late.dem" );
			sink.m_tick = 2;
			sink.open( );
			sink.close( early, false );

			// a recording it is through with, over which one of the packs goes.
			g_game_known = true;
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			stamps.flush_hashes( );
			sink.open( );
			g_pack_gone = true;
			stamps.modpacks_changed( );
			stamps.flush_hashes( );
			sink.close( late, false );
			stamps.remove( );

			const lines_t in_early{
			    "game files: unfinished: 0 files with a checksum and 0 without, 1 folders not listed, 0 VPKs with a whole "
			    "list and 0 without",
			    "not read: mounts of the game = not listed yet",
			};

			// what is so at the start, then all of it again without the second pack.
			const std::string whole = " entries, directory ", listed = ", every entry is listed";
			const std::string script     = "file " + stamp::crc_text( crc_of( "a" ) ) + " portal2/scripts/a.nut";
			const std::string first_file = "file " + crc_text_of( first ) + " portal2_dlc3/pak01_dir.vpk";
			const std::string next_file  = "file " + crc_text_of( next ) + " portal2_dlc3/pak02_dir.vpk";
			const std::string first_pack = "VPK portal2_dlc3/pak01_dir.vpk = 2" + whole + hash_of( first ) + listed;
			const std::string next_pack  = "VPK portal2_dlc3/pak02_dir.vpk = 3" + whole + hash_of( next ) + listed;

			const lines_t in_late{
			    "game files: complete: 3 files with a checksum and 0 without, 0 folders not listed, 1 VPKs with a whole "
			    "list and 0 without",
			    "mounted archive portal2_dlc3/pak01_dir.vpk",
			    "mounted archive portal2_dlc3/pak02_dir.vpk",
			    "mounted folder portal2",
			    first_pack,
			    "VPK entry 22222222 maps/sp_a1_intro1.bsp",
			    "VPK entry 11111111 scripts/vscripts/glados.nut",
			    next_pack,
			    "VPK entry 22222222 maps/sp_a1_intro1.bsp",
			    "VPK entry 33333333 scripts/vscripts/glados.nut",
			    "VPK entry 44444444 scripts/vscripts/added.nut",
			    script,
			    first_file,
			    next_file,
			    "mounted archive portal2_dlc3/pak01_dir.vpk",
			    "mounted folder portal2",
			    first_pack,
			    "VPK entry 22222222 maps/sp_a1_intro1.bsp",
			    "VPK entry 11111111 scripts/vscripts/glados.nut",
			    script,
			    first_file,
			    next_file,
			};

			return same( "early", verify_lines( early ), in_early ) && same( "late", verify_lines( late ), in_late );
		}

		// the game's file functions give a VPK's path in lowercase, which names nothing on Linux.
		bool test_path_capitals( ) {
			const TempFolder folder{ "capitals" };
			const bool       written = put_file( folder.file( "Portal 2/Portal2/pak01_dir.vpk" ), "vpk" );
			const auto       found   = fs::u8path( os::path_from_game( folder.file( "portal 2/portal2/pak01_dir.vpk" ) ) );
			const auto       missing = folder.file( "portal 2/portal2/pak02_dir.vpk" );

			return written && fs::exists( found ) && !fs::exists( fs::u8path( os::path_from_game( missing ) ) );
		}

		constexpr test_t tests[]{
		    { "game files path capitals", test_path_capitals },
		    { "game files folders", test_game_folders },
		    { "game files unread", test_unread_content },
		    { "game files linked folders", test_linked_folders },
		    { "game files unfinished look", test_unfinished_look },
		    { "game files VPKs", test_archives },
		    { "game files overtaken look", test_overtaken_look },
		    { "game files broken VPKs", test_broken_archives },
		    { "game files many VPK entries", test_many_entries },
		    { "game files unknown mounts", test_unknown_mounts },
		    { "game files stock VPKs", test_stock_archives },
		    { "game files in demos", test_files_in_demos },
		};
	}

	// tests of what a demo says of the game's files go here, in this file only.
	const add_tests_t add{ tests };
}
