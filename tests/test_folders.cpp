// files and folders that can't be named or opened, next to good ones: every listing passes over them and goes on.

#include "fake_game/mods_client.h"
#include "folders_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "trigger_test_support.h"
#include "update_test_support.h"
#include "viewsnaps_test_support.h"

#include "boot_update.h"
#include "client.h"
#include "config.h"
#include "config_file.h"
#include "content_files.h"
#include "demos/game_files.h"
#include "demos/setting_stamps.h"
#include "events.h"
#include "folders.h"
#include "fullgame/fullgame_menu_view.h"
#include "hud/crosshair.h"
#include "hud/crosshair_pictures.h"
#include "hud/share_code.h"
#include "import/sar_files.h"
#include "triggers/triggers_page.h"
#include "viewsnaps/viewsnaps_base.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* first_commit{ "1111111111111111111111111111111111111111" };
		constexpr const char* later_commit{ "2222222222222222222222222222222222222222" };

		// a folder below a test's own.
		fs::path inside( const TempFolder& folder, const char* name ) {
			return fs::u8path( folder.file( name ) );
		}

		bool test_names( ) {
			const fs::path named = fs::u8path( "maps/caf\xC3\xA9.bsp" );
			const bool     text  = path_text( named ) == "maps/caf\xC3\xA9.bsp" && shown_name( named ) == "caf\xC3\xA9.bsp";
			if( os::linux_build )
				return text;

			const fs::path unnamed = fs::path{ L"C:/maps" } / L"b\xD800.bsp";
			return text && path_text( unnamed ).empty( ) && shown_name( unnamed ) == "b?.bsp" &&
			       path_text( unnamed.parent_path( ) ) == "C:/maps";
		}

		// the game's files a demo lists, found at every start: also those after a folder that can't be opened.
		bool test_game_files( ) {
			const TempFolder folder{ "folders_game" };
			put_file( folder.file( "portal2/scripts/a.nut" ), "x" );
			put_file( folder.file( "portal2/scripts/vscripts/z.nut" ), "x" );
			put_file( folder.file( "update/scripts/u.nut" ), "x" );

			bool passed = true;
			for( const wchar_t* name : { L"portal2\xD800/scripts/x.nut", L"portal2/scripts/bad\xD800.nut",
			                             L"portal2/scripts/deep\xD800/inside.nut" } )
				passed = passed && write_unnamed( fs::u8path( folder.path( ) ), name );

			const std::string deep( 100, 'm' );
			fs::path          closed;
			passed = make_closed_folder( inside( folder, "portal2/scripts" ) / deep / deep, "inside.nut", closed ) && passed;

			demos::file_list_t             listed;
			std::vector< demos::unread_t > unread;
			demos::content_places_t        places;
			places.m_game_root = folder.path( );
			demos::list_folders( places, listed, unread );
			delete_closed_folder( closed );

			std::vector< std::string > files;
			for( const auto& [ name, path ] : listed )
				files.push_back( name );

			for( const std::string& file : files )
				std::printf( "%s", files.size( ) == 3 ? "" : ( "  " + file + "\n" ).c_str( ) );

			return passed && files == std::vector< std::string >{ "portal2/scripts/a.nut", "portal2/scripts/vscripts/z.nut",
			                                                      "update/scripts/u.nut" };
		}

		// a mod's folder without a name is passed over. a content mod with such a file in it loads as one with a file
		// that can't be read does: unverified, since the file can't be part of the hash.
		bool test_mod_folders( ) {
			const TempFolder  user{ "folders_mods" };
			const std::string manifest =
			    R"({ "id": "theme", "name": "x", "version": "1.0.0", "author": "a", "api_version": "1.0", )"
			    R"("platforms": ["windows", "linux"], "run_status": "allowed" })";
			put_file( user.file( "mods/theme/mod.json" ), manifest );
			put_file( user.file( "mods/theme/accent.rcss" ), "body { }" );
			const bool beside = write_unnamed( inside( user, "mods" ), L"bad\xD800/mod.json" );

			ModsClient             client;
			const mods::ModLoader& loader = client.loader( );

			const bool started = client.load( user.path( ) );
			const bool hashed  = loader.mods( ).size( ) == 1 && !loader.mods( )[ 0 ].m_content_hash.empty( );
			client.stop( );

			// now one of the mod's own.
			const bool within = write_unnamed( inside( user, "mods/theme" ), L"art/panel\xD800.png" );
			const bool again  = client.load( user.path( ) );
			const bool loaded = loader.mods( ).size( ) == 1 && loader.mods( )[ 0 ].m_loaded;
			const bool counts = loaded && !loader.unapproved_content_loaded( );
			const bool whole  = loaded && !loader.mods( )[ 0 ].m_content_hash.empty( );
			client.stop( );

			const std::string problem = mods::read_content( user.file( "mods/theme" ), manifest ).m_problem;
			const char*       wanted  = os::linux_build ? "" : "the name of one of its files can't be read";

			return beside && started && hashed && within && again && loaded && !counts && whole == os::linux_build &&
			       text_is( problem.c_str( ), wanted );
		}

		// the file of the chosen crosshair, which a demo lists, after one without a name.
		bool test_recorded_picture( ) {
			const TempFolder folder{ "folders_crosshair" };
			put_file( folder.file( "crosshairs/Dot.PNG" ), "x" );
			const bool written = write_unnamed( inside( folder, "crosshairs" ), L"a\xD800.png" );

			// nothing goes online.
			put_file( folder.file( settings_file_name ),
			          "version = 3\ntriggers_base_updates = 0\nviewsnaps_base_updates = 0\n" );

			Client client;
			if( !client.startup( { folder.path( ), false } ) )
				return false;

			Config&    config = client.config( );
			const bool chosen = config.set_text( config.find( crosshair::style_setting ), "picture:Dot" );

			const auto pictures =
			    demos::picture_messages( client.get< crosshair::Crosshair >( ), crosshair::style_setting );
			client.shutdown( );

			if( !written || !chosen || pictures.size( ) != 1 )
				return false;

			// the message has the file's name in it.
			const std::string text{ reinterpret_cast< const char* >( pictures[ 0 ].data( ) ), pictures[ 0 ].size( ) };
			return text.find( "Dot.PNG" ) != std::string::npos;
		}

		// a crosshair picture and a picture set without a name are left out, and shown with a '?'.
		bool test_pictures( ) {
			const TempFolder folder{ "folders_pictures" };
			put_file( folder.file( "mine.png" ), "x" );
			const bool written = write_unnamed( fs::u8path( folder.path( ) ), L"b\xD800.png" ) &&
			                     write_unnamed( fs::u8path( folder.path( ) ), L"set\xD800/blue_empty.png" );

			crosshair::picture_names_t files, sets;
			crosshair::scan_pictures( folder.path( ), files, sets );

			const bool listed = files.m_count == 1 && text_is( files.m_names[ 0 ].data( ), "mine" ) && sets.m_count == 0;
			if( os::linux_build )
				return written && listed;

			return written && listed &&
			       text_is( files.m_left_out.c_str( ),
			                "Not listed: b?.png (a name can only have A-Z, 0-9, spaces, dots, - and _)" ) &&
			       sets.m_left_out.rfind( "Not listed: set? (", 0 ) == 0;
		}

		bool test_shared_codes( ) {
			const TempFolder root{ "folders_shared" };
			std::string      saved;
			const bool       written = share::save_file( root.path( ), share::kind_t::hud_layout, "Run", "p2sr.hud.1.a.b", saved ) &&
			                     write_unnamed( fs::u8path( saved ).parent_path( ), L"Run\xD800.p2sr-hud.txt" );

			const std::vector< share::file_t > files = share::list_files( root.path( ), share::kind_t::hud_layout, 6 );
			return written && files.size( ) == 1 && files[ 0 ].m_name == "Run";
		}

		// split triggers: the page's list, the base set's install, and the community's files it is made from.
		bool test_trigger_sets( ) {
			const TempFolder root{ "folders_triggers" };
			put_file( root.file( "triggers/user/sp_mine.triggers.json" ), "x" );
			const bool beside = write_unnamed( inside( root, "triggers/user" ), L"sp\xD800.triggers.json" );
			const bool listed = triggers::list_sets( root.path( ) ).size( ) == 1;

			// a shipped set with one map, installed where such a file lies already.
			triggers::trigger_set_t set;
			std::string             error;
			std::error_code         ignored;
			const bool              imported = import_fixture( "doors.cfg", set );
			set.m_source                     = { triggers::base_upstream, first_commit, "doors.cfg" };
			fs::create_directories( inside( root, "shipped" ), ignored );
			fs::create_directories( inside( root, "triggers/base" ), ignored );
			const bool written = triggers::write_base( { set }, { first_commit, 1 }, root.file( "shipped" ), error ) &&
			                     write_unnamed( inside( root, "shipped" ), L"sp\xD800.triggers.json" ) &&
			                     write_unnamed( inside( root, "triggers/base" ), L"sp\xD800.triggers.json" );

			triggers::base_install_t result;
			const bool               installed = triggers::install_base( root.file( "shipped" ).c_str( ), root.path( ), result ) &&
			                       result.m_sets == 1 && result.m_updated == 1;

			// then a later one came online: it stays.
			const bool later = triggers::write_base( { set }, { later_commit, 2 }, root.file( "triggers/base" ), error );
			const bool kept  = triggers::install_base( root.file( "shipped" ).c_str( ), root.path( ), result ) &&
			                  result.m_sets == 1 && result.m_kept_newer;

			// the community's files, as the importer reads them.
			put_file( root.file( "upstream/doors.cfg" ), read_text( trigger_fixture( "doors.cfg" ) ) );
			std::vector< triggers::trigger_set_t > sets;
			const bool                             converted = write_unnamed( inside( root, "upstream" ), L"b\xD800.cfg" ) &&
			                       triggers::import_upstream( root.file( "upstream" ).c_str( ), first_commit, sets, error ) &&
			                       sets.size( ) == 1;

			return beside && listed && imported && written && installed && later && kept && converted;
		}

		// viewsnap routes: the player's own files, and the base set, which has nothing to do for such a file.
		bool test_routes( ) {
			const TempFolder root{ "folders_routes" };
			put_file( root.file( "own/sp_mine.viewsnaps.json" ), viewsnaps::route_file_text( { }, "" ) );
			const bool beside = write_unnamed( inside( root, "own" ), L"sp\xD800.viewsnaps.json" );
			const bool read   = viewsnaps::read_route_files( root.file( "own" ), false ).size( ) == 1;

			const std::string   shipped = root.file( "shipped" );
			upstream::install_t first, second;
			const bool          installed = viewsnaps::write_base( srconfigs_routes( ), { first_commit, 1 }, shipped ) &&
			                       viewsnaps::install_base( shipped.c_str( ), root.path( ), first ) && first.m_updated > 0;

			const bool stray = write_unnamed( inside( root, "viewsnaps/base" ), L"sp\xD800.viewsnaps.json" );
			const bool again = viewsnaps::install_base( shipped.c_str( ), root.path( ), second ) && second.m_updated == 0;

			return beside && read && installed && stray && again;
		}

		// the cfg files a SAR import offers, and the newest save.
		bool test_game_folders( ) {
			const TempFolder folder{ "folders_cfg" };
			put_file( folder.file( "cfg/mine.cfg" ), "sar_hud_text 1" );
			put_file( folder.file( "SAVE/quick.sav" ), "x" );

			std::error_code error;
			fs::last_write_time( inside( folder, "SAVE/quick.sav" ),
			                     fs::file_time_type::clock::now( ) - std::chrono::minutes{ 5 }, error );
			const bool written = write_unnamed( inside( folder, "cfg" ), L"b\xD800.cfg" ) &&
			                     write_unnamed( inside( folder, "SAVE" ), L"b\xD800.sav" );

			const std::vector< sar_import::cfg_file_t > files = sar_import::find_cfg_files( folder.file( "cfg" ) );
			const fullgame::save_t                      save  = fullgame::newest_save( folder.file( "SAVE" ).c_str( ) );

			return written && files.size( ) == 1 && files[ 0 ].m_name == "mine.cfg" && save.m_found &&
			       text_is( save.m_name, "quick" );
		}

		// a settings file with a bad line: its copy is made once, also next to a copy without a name.
		bool test_settings_copy( ) {
			const TempFolder folder{ "folders_settings" };
			put_file( folder.file( settings_file_name ), "version = 3\nthis is not a setting\n" );
			const bool written = write_unnamed( fs::u8path( folder.path( ) ), L"settings.ini.bad-\xD800" );

			for( int start = 0; start < 2; ++start ) {
				Config config;
				if( !config.load( folder.path( ) ) )
					return false;
			}

			// a copy's name has the time it was made at.
			return written && folder.count( "settings.ini.bad-" ) == 1;
		}

		// an update with such files next to its own is installed.
		bool test_update( ) {
			const TempFolder  client{ "folders_update" };
			const std::string folder{ client.path( ) };
			install_old( folder, client_files( "0.2.0" ) );
			const fs::path staged  = fs::u8path( boot::staged_folder( folder ) );
			const bool     written = write_unnamed( staged, L"b\xD800.txt" ) &&
			                     write_unnamed( staged, L"mods/m\xD800/mod.json" );

			std::string version, problem;
			return written && boot::mark_staged( folder, "0.2.0" ) &&
			       boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::applied &&
			       read_text( folder + "/p2sr.exe" ) == "boot 0.2.0" &&
			       read_text( folder + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0";
		}

		constexpr test_t tests[]{
		    { "folders names that are no text", &test_names },
		    { "folders the game's files", &test_game_files },
		    { "folders mods", &test_mod_folders },
		    { "folders a demo's crosshair", &test_recorded_picture },
		    { "folders crosshair pictures", &test_pictures },
		    { "folders shared codes", &test_shared_codes },
		    { "folders split triggers", &test_trigger_sets },
		    { "folders viewsnap routes", &test_routes },
		    { "folders cfg files and saves", &test_game_folders },
		    { "folders settings copies", &test_settings_copy },
		    { "folders update", &test_update },
		};
	}

	const add_tests_t add{ tests };
}
