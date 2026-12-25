#include "config.h"
#include "files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps_panel_test_support.h"
#include "viewsnaps_test_support.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

// the player's own viewsnap files: when they are read again, written and deleted, what happens to a map's pick with
// them, and the names of workshop maps.
namespace p2sr::tests {
	namespace {
		// a map with one route of the community's, for challenge mode, and one without any.
		constexpr const char* community_map{ "sp_a2_bts3" };
		constexpr const char* empty_map{ "sp_a1_intro1" };

		constexpr const char* unread_text{ "Your file for this map couldn't be read, so it stays as it is." };
		constexpr const char* changed_text{ "Your file for this map has changed and was read again. Try once more." };

		// a file of the player's with a route of each name, a snap in each.
		std::string file_of( const names_t& names, const char* map = community_map ) {
			std::vector< snap_route_t > routes;

			for( const std::string& name : names ) {
				routes.push_back( page_route( name.c_str( ), 1, false ) );
				routes.back( ).m_places.m_maps = { map };
			}

			return route_file_text( routes, { } );
		}

		bool put_file( const std::string& path, const std::string& text ) {
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ) );
			return write_file( path, text );
		}

		// the names in the player's file for a map.
		names_t saved_names( const panel_rig_t& rig, const char* map ) {
			std::vector< snap_route_t > routes;
			parse_route_file( rig.own_text( map ), routes );

			names_t names;
			for( const snap_route_t& route : routes )
				names.push_back( route.m_name );

			return names;
		}

		// the last thing the player was told.
		bool told( const recorder_rig_t& rig, const char* text ) {
			return !rig.m_toasts.empty( ) && rig.m_toasts.back( ) == text;
		}

		// Reset to community, whose first press only asks.
		bool resets( panel_rig_t& rig ) {
			return !rig.m_panel.ask_reset( ) && rig.m_panel.ask_reset( );
		}

		// Use on the page, on a route of the map loaded.
		bool uses( panel_rig_t& rig, std::size_t row ) {
			rig.m_page.refresh( );
			return rig.m_page.use( row ) && rig.in_use( row );
		}

		// -- a file that can't be read --

		// the player's files that can't be read, and what is said of each.
		struct broken_case_t {
			const char* m_map;
			const char* m_text;  // null: a folder of that name, which can't be opened as a file
			const char* m_said;
		};

		constexpr broken_case_t broken_cases[]{
		    { "sp_a1_intro1", "{ \"version\": 3, \"routes\": [",
		      "sp_a1_intro1.viewsnaps.json can't be read, so it isn't used: not valid JSON (unexpected end at offset 27)." },
		    { "sp_a1_intro2", "[ ]",
		      "sp_a1_intro2.viewsnaps.json can't be read, so it isn't used: the file must hold one object." },
		    { "sp_a1_intro3", nullptr,
		      "sp_a1_intro3.viewsnaps.json can't be read, so it isn't used: the file can't be opened." },
		    { "sp_a2_bts3", "{ \"version\": 4, \"routes\": [ ] }",
		      "sp_a2_bts3.viewsnaps.json can't be read, so it isn't used: made by a newer client (version 4)." },
		    { "sp_a3_crazy_box", "{ \"version\": 3, \"route\": [ ] }",
		      "sp_a3_crazy_box.viewsnaps.json can't be read, so it isn't used: it has no list of routes." },
		    { "sp_a3_jump_intro",
		      "{ \"version\": 3, \"routes\": [ { \"name\": \"Mine\", \"maps\": [ \"sp_a3_jump_intro\" ] }, "
		      "{ \"name\": \"\", \"maps\": [ \"sp_a3_jump_intro\" ] } ] }",
		      "sp_a3_jump_intro.viewsnaps.json can't be read, so it isn't used: a route or a snap in it can't be read." },
		    { "sp_a3_speed_ramp",
		      "{ \"version\": 3, \"routes\": [ { \"name\": \"Mine\", \"maps\": [ \"sp_a3_speed_ramp\" ], "
		      "\"steps\": [ { \"kind\": \"snap\" }, { \"kind\": \"snpa\" } ] } ] }",
		      "sp_a3_speed_ramp.viewsnaps.json can't be read, so it isn't used: a route or a snap in it can't be read." },
		};

		bool put_broken( const panel_rig_t& rig, const broken_case_t& each ) {
			const std::string path = rig.own_path( each.m_map );
			if( each.m_text )
				return put_file( path, each.m_text );

			return std::filesystem::create_directories( std::filesystem::u8path( path ) );
		}

		bool as_put( const panel_rig_t& rig, const broken_case_t& each ) {
			if( each.m_text )
				return rig.own_text( each.m_map ) == each.m_text;

			return std::filesystem::is_directory( std::filesystem::u8path( rig.own_path( each.m_map ) ) );
		}

		// the log and the page name all of them by map, each with the reason.
		bool names_broken( panel_rig_t& rig ) {
			rig.m_page.refresh( );
			const std::vector< broken_file_t >& broken = rig.m_snaps.broken_files( );
			if( broken.size( ) != std::size( broken_cases ) || rig.m_page.broken_count( ) != broken.size( ) )
				return false;

			for( std::size_t index = 0; index < broken.size( ); ++index ) {
				const broken_case_t& expected = broken_cases[ index ];
				const broken_row_t&  shown    = rig.m_page.broken( )[ index ];
				const std::string    title    = settings::map_label( expected.m_map );

				if( !( text_is( broken_text( broken[ index ] ).c_str( ), expected.m_said ) &&
				       text_is( shown.m_text, expected.m_said ) && text_is( shown.m_map, expected.m_map ) &&
				       text_is( shown.m_title, title.c_str( ) ) ) )
					return false;
			}

			return true;
		}

		// a file of the player's own that can't be read is named with the reason, and its map has the community's routes.
		bool test_broken_files( ) {
			panel_rig_t rig;
			for( const broken_case_t& each : broken_cases ) {
				if( !put_broken( rig, each ) )
					return false;
			}

			if( !rig.start( community_map ) || !names_broken( rig ) || !rig.m_snaps.route( ) ||
			    !rig.m_snaps.route( )->m_builtin )
				return false;

			// an edit reads the first one again, which keeps its place.
			rig.load( broken_cases[ 0 ].m_map );
			if( rig.m_panel.add( ) || !names_broken( rig ) )
				return false;

			// a file put right is gone from the page when it opens again.
			if( !put_file( rig.own_path( "sp_a1_intro2" ), file_of( { "Mine" }, "sp_a1_intro2" ) ) )
				return false;

			rig.m_page.refresh( );
			return rig.m_page.broken_count( ) == std::size( broken_cases ) - 1;
		}

		// New route, Record snap and the edits of a route change nothing and say why.
		bool refuses_edits( panel_rig_t& rig ) {
			if( rig.m_panel.add( ) || !told( rig, unread_text ) )
				return false;

			// the start of a snap is still kept, to record it once the file is put right.
			if( !rig.m_panel.record( ) || rig.m_panel.record( ) || !rig.m_snaps.recording( ) || !told( rig, unread_text ) )
				return false;

			if( rig.m_panel.row_count( ) == 0 )
				return true;

			return rig.open_row( 0 ) && !rig.m_panel.rename( "Mine" ) && !rig.delete_route( 0 );
		}

		// nor do Reset to community, Revert and Make it yours touch the file.
		bool refuses_the_rest( panel_rig_t& rig, const char* map ) {
			if( resets( rig ) || rig.m_snaps.reset_to_base( map ) )
				return false;

			// the page's first row is the community's route for the map, where it has one.
			rig.m_page.refresh( );
			if( rig.m_panel.row_count( ) > 0 && rig.m_page.make_yours( 0 ) )
				return false;

			std::string error;
			return !rig.m_snaps.make_yours( map, error ) && !error.empty( );
		}

		// a file that can't be read stays as it is under every button but Import, and so do the map's routes.
		bool test_broken_stays( ) {
			for( const broken_case_t& each : broken_cases ) {
				panel_rig_t rig;
				if( !put_broken( rig, each ) || !rig.start( each.m_map ) )
					return false;

				const names_t before = rig.names( );
				const bool    kept   = refuses_edits( rig ) && refuses_the_rest( rig, each.m_map );
				if( kept && as_put( rig, each ) && rig.names( ) == before )
					continue;

				std::printf( "\n  %s: kept=%d as_put=%d\n", each.m_map, kept, as_put( rig, each ) );
				return false;
			}

			return true;
		}

		// the editor says so where it names the routes' origin.
		bool test_unread_origin( ) {
			panel_rig_t rig;
			if( !put_broken( rig, broken_cases[ 0 ] ) || !rig.start( broken_cases[ 0 ].m_map ) ||
			    !text_is( rig.m_panel.origin( ), "Your file for this map can't be read, so edits aren't kept. "
			                                     "Settings > Viewsnaps says why." ) )
				return false;

			rig.load( community_map );
			return text_is( rig.m_panel.origin( ), "The community routes: an edit makes them your own" );
		}

		// -- a file that changes while the client runs --

		// one that another program held while the client started is read before the first edit. it has routes the player
		// hasn't seen, so that edit only shows them, and the next one joins them.
		bool test_held_at_the_start( ) {
			panel_rig_t       rig;
			const std::string path = rig.own_path( community_map );

			// a folder of its name doesn't open, as a file that is held doesn't.
			std::filesystem::create_directories( std::filesystem::u8path( path ) );
			if( !rig.start( community_map ) || rig.m_snaps.broken_files( ).size( ) != 1 )
				return false;

			const std::string mine = file_of( { "First", "Second" } );
			std::filesystem::remove( std::filesystem::u8path( path ) );
			if( !put_file( path, mine ) )
				return false;

			if( rig.m_panel.add( ) || !told( rig, changed_text ) || rig.own_text( community_map ) != mine ||
			    rig.names( ) != names_t{ "First", "Second" } )
				return false;

			return rig.m_panel.add( ) && rig.names( ) == names_t{ "First", "Second", "My route" } &&
			       saved_names( rig, community_map ) == rig.names( );
		}

		// one that is held while it is edited stays as it is, and so do the routes the client has of it. the next edit is
		// saved.
		bool test_held_for_a_moment( ) {
			panel_rig_t rig;
			const auto  path = std::filesystem::u8path( rig.own_path( empty_map ) );
			if( !rig.start( empty_map ) || !rig.new_route( 90.0f ) )
				return false;

			// again a folder of its name.
			const std::string mine = rig.own_text( empty_map );
			std::filesystem::remove( path );
			std::filesystem::create_directories( path );
			if( rig.m_panel.add( ) || !told( rig, unread_text ) || rig.names( ) != names_t{ "My route" } )
				return false;

			// the file is back.
			std::filesystem::remove( path );
			return put_file( rig.own_path( empty_map ), mine ) && rig.m_panel.add( ) &&
			       saved_names( rig, empty_map ) == names_t{ "My route", "My route 2" };
		}

		// the player puts another file in its place, breaks it or deletes it: neither an edit nor Reset to community acts
		// on routes that aren't those of the file any more.
		bool test_changed_meanwhile( ) {
			panel_rig_t       rig;
			const std::string path = rig.own_path( community_map );
			if( !rig.start( community_map ) || !rig.new_route( 90.0f ) )
				return false;

			const names_t     community = names_t{ rig.names( ).front( ) };
			const std::string theirs    = file_of( { "Theirs" } );
			if( !put_file( path, theirs ) || rig.m_panel.add( ) || !told( rig, changed_text ) ||
			    rig.own_text( community_map ) != theirs || rig.names( ) != names_t{ "Theirs" } )
				return false;

			const std::string again = file_of( { "Again" } );
			if( !put_file( path, again ) || resets( rig ) || rig.own_text( community_map ) != again ||
			    rig.names( ) != names_t{ "Again" } )
				return false;

			// broken: the community's routes are back, and the file stays.
			if( !put_file( path, "{" ) || rig.m_panel.add( ) || !told( rig, unread_text ) ||
			    rig.own_text( community_map ) != "{" || rig.names( ) != community )
				return false;

			// deleted: the next edit makes a new one of them.
			std::filesystem::remove( std::filesystem::u8path( path ) );
			return rig.m_panel.add( ) && rig.names( ) == names_t{ community.front( ), "My route" } &&
			       saved_names( rig, community_map ) == rig.names( );
		}

		// the page reads the files again when it opens, so it shows and picks what is there.
		bool test_page_reads_again( ) {
			panel_rig_t rig;
			if( !rig.start( community_map ) || !put_file( rig.own_path( community_map ), file_of( { "First", "Second" } ) ) )
				return false;

			return uses( rig, 1 ) && rig.names( ) == names_t{ "First", "Second" };
		}

		// routes that can't be saved are used until the game closes, also after the page was open. the next edit that can
		// be saved saves them too.
		bool test_unsaved_set( ) {
			// a file stands where their folder goes.
			panel_rig_t       rig;
			const std::string in_the_way = rig.m_folder.file( "viewsnaps" );
			if( !write_file( in_the_way, "" ) || !rig.start( empty_map ) || !rig.new_route( 90.0f ) ||
			    !told( rig, "Snap 1 added to My route." ) )
				return false;

			const std::string unsaved = "Your viewsnap routes couldn't be saved.";
			if( std::find( rig.m_toasts.begin( ), rig.m_toasts.end( ), unsaved ) == rig.m_toasts.end( ) )
				return false;

			rig.m_page.refresh( );
			if( rig.names( ) != names_t{ "My route" } || !rig.in_use( 0 ) )
				return false;

			std::filesystem::remove( std::filesystem::u8path( in_the_way ) );
			return rig.m_panel.add( ) && saved_names( rig, empty_map ) == names_t{ "My route", "My route 2" };
		}

		// a name with other capitals is still the map's: its routes show there, and an edit keeps to that file.
		bool test_other_capitals( ) {
			panel_rig_t rig;
			if( !put_file( rig.own_path( "SP_A2_Bts3" ), file_of( { "Mine" } ) ) || !rig.start( community_map ) )
				return false;

			return rig.names( ) == names_t{ "Mine" } && rig.new_route( 90.0f ) &&
			       route_maps( rig.m_user ) == names_t{ "SP_A2_Bts3" } &&
			       saved_names( rig, "SP_A2_Bts3" ) == names_t{ "Mine", "My route" };
		}

		// one with other capitals that can't be read: the community's route is still listed and marked, whether the file
		// comes while the client runs, is there at the start or goes again.
		bool test_unread_other_capitals( ) {
			panel_rig_t       rig;
			const std::string path = rig.own_path( "SP_A2_Bts3" );
			if( !rig.start( community_map ) || !put_file( path, "{" ) || !rig.in_use( 0 ) )
				return false;

			// it stays under an edit.
			if( rig.m_panel.add( ) || !told( rig, unread_text ) || rig.own_text( "SP_A2_Bts3" ) != "{" )
				return false;

			if( !rig.start_again( ) || !rig.in_use( 0 ) )
				return false;

			std::filesystem::remove( std::filesystem::u8path( path ) );
			return rig.in_use( 0 );
		}

		// a file the player copied to another map's name has that map's routes, whatever map it says inside.
		bool test_copied_file( ) {
			panel_rig_t rig;
			if( !put_file( rig.own_path( empty_map ), file_of( { "Mine" }, community_map ) ) || !rig.start( empty_map ) )
				return false;

			if( !rig.in_use( 0 ) || !rig.new_route( 90.0f ) ||
			    saved_names( rig, empty_map ) != names_t{ "Mine", "My route" } )
				return false;

			rig.load( community_map );
			return rig.m_snaps.route( ) && rig.m_snaps.route( )->m_builtin;
		}

		// routes from an older version's settings join their maps' files. those whose file can't take them stay there.
		bool test_config_routes( ) {
			const broken_case_t& newer = broken_cases[ 3 ];
			panel_rig_t          rig;
			if( !put_broken( rig, newer ) || !rig.start( empty_map ) )
				return false;

			// one for the file that can't be read, and two for a map in different letters.
			std::vector< snap_route_t > routes( 3 );
			const char* const           names[]{ "Waits", "One", "Two" };
			const char* const           maps[]{ newer.m_map, empty_map, "SP_A1_Intro1" };

			for( std::size_t index = 0; index < routes.size( ); ++index ) {
				routes[ index ]                 = page_route( names[ index ], 1, false );
				routes[ index ].m_places.m_maps = { maps[ index ] };
			}

			const setting_id_t setting = rig.m_config.find( routes_setting );
			rig.m_config.set_text( setting, routes_text( routes ).c_str( ) );

			const std::vector< snap_route_t > left = parse_routes( rig.m_config.text( setting ) );
			return left.size( ) == 1 && left[ 0 ].m_name == "Waits" && as_put( rig, newer ) &&
			       saved_names( rig, empty_map ) == names_t{ "Two", "One" } && rig.names( ) == names_t{ "Two", "One" };
		}

		// -- imports --

		// an import may replace a file that can't be read: it says so before, about the file as it is then.
		bool test_import_over_unread( ) {
			const broken_case_t& newer = broken_cases[ 3 ];
			panel_rig_t          rig;
			if( !rig.start( newer.m_map ) || !put_broken( rig, newer ) )
				return false;

			if( !says_on_import( rig, newer.m_map, import_over_unread ) || !as_put( rig, newer ) )
				return false;

			return rig.m_panel.share_panel( ).act( "keep" ) && rig.names( ) == names_t{ "First", "Second" } &&
			       saved_names( rig, newer.m_map ) == rig.names( ) && rig.m_snaps.broken_files( ).empty( );
		}

		// a file that was put right while Import still says that it can't be read stays, however often it is pressed.
		bool leaves_new_file( bool page_opened ) {
			const broken_case_t& newer = broken_cases[ 3 ];
			panel_rig_t          rig;
			if( !put_broken( rig, newer ) || !rig.start( newer.m_map ) ||
			    !says_on_import( rig, newer.m_map, import_over_unread ) )
				return false;

			const std::string mine = file_of( { "Mine" } );
			if( !put_file( rig.own_path( newer.m_map ), mine ) )
				return false;

			if( page_opened )
				rig.m_page.refresh( );

			share::SharePanel& share = rig.m_panel.share_panel( );
			if( share.act( "keep" ) || !text_is( share.note( ), "These routes weren't imported. Load them again." ) ||
			    share.act( "keep" ) )
				return false;

			// the list has the file's again.
			return rig.own_text( newer.m_map ) == mine && rig.names( ) == names_t{ "Mine" } &&
			       rig.m_panel.row_count( ) == 1 && text_is( rig.m_panel.rows( )[ 0 ].m_name, "Mine" );
		}

		// it does no more than it said, also when the page has read the file again in between.
		bool test_import_as_said( ) {
			return leaves_new_file( false ) && leaves_new_file( true );
		}

		// the next level takes an import that isn't kept yet with it, and a question: they were for the map before.
		bool test_left_behind( ) {
			panel_rig_t rig;
			if( !rig.start( community_map ) || !says_on_import( rig, community_map, import_saves ) )
				return false;

			rig.load( empty_map );
			if( rig.m_panel.share_panel( ).act( "keep" ) || rig.m_panel.row_count( ) != 0 ||
			    !route_maps( rig.m_user ).empty( ) )
				return false;

			// Delete asks about the second of two routes, which the next map doesn't have.
			if( !rig.new_route( 90.0f ) || !rig.new_route( -90.0f ) || rig.m_panel.ask_delete( 1 ) )
				return false;

			rig.load( community_map );
			if( rig.m_panel.ask_delete( 1 ) )
				return false;

			// back there it asks again.
			rig.load( empty_map );
			return !rig.m_panel.ask_delete( 1 ) && rig.names( ).size( ) == 2 && rig.m_panel.ask_delete( 1 ) &&
			       rig.names( ) == names_t{ "My route" };
		}

		// -- the pick of a route that is gone --

		// routes of the player's own replace the community's, and a reset brings those back with the player's choice of one.
		bool test_reset_keeps_pick( ) {
			constexpr const char* hard{ "srconfigs:viewsnap_crazy_box=hard" };

			panel_rig_t rig;
			if( !rig.start( "sp_a3_crazy_box" ) || !uses( rig, 1 ) || rig.pick( "sp_a3_crazy_box" ) != hard )
				return false;

			// the first of theirs is in use. the settings keep the pick, also when another of them is deleted.
			if( !rig.m_snaps.save_set( { page_route( "Mine", 1, false ), page_route( "Other", 1, false ) } ) ||
			    !rig.delete_route( 1 ) || !rig.in_use( 0 ) || rig.pick( "sp_a3_crazy_box" ) != hard )
				return false;

			return resets( rig ) && rig.in_use( 1 ) && rig.pick( "sp_a3_crazy_box" ) == hard;
		}

		// two routes, First and the second under this name, which is picked, and a reset that takes both away.
		bool leaves_pick( panel_rig_t& rig, const char* second ) {
			const std::vector< snap_route_t > routes{ page_route( "First", 1, false ), page_route( second, 1, false ) };
			const std::string                 key = std::string{ "yours:" } + second;

			return rig.m_snaps.save_set( routes ) && uses( rig, 1 ) && resets( rig ) && rig.pick( empty_map ) == key;
		}

		// a route that gets the name of one that is gone isn't in use by that: the pick was for the other one, and goes.
		bool test_lost_pick( ) {
			panel_rig_t rig;
			if( !rig.start( empty_map ) )
				return false;

			// a new one.
			if( !( leaves_pick( rig, "My route 2" ) && rig.new_route( 90.0f ) && rig.new_route( -90.0f ) &&
			       rig.names( ) == names_t{ "My route", "My route 2" } && rig.in_use( 0 ) &&
			       rig.pick( empty_map ).empty( ) ) )
				return false;

			// one that is renamed.
			if( !( leaves_pick( rig, "Fast" ) && rig.new_route( 90.0f ) && rig.new_route( -90.0f ) && rig.open_row( 1 ) &&
			       rig.m_panel.rename( "Fast" ) && rig.in_use( 0 ) && rig.pick( empty_map ).empty( ) ) )
				return false;

			// one that is imported.
			return leaves_pick( rig, "Second" ) && says_on_import( rig, empty_map, import_saves ) &&
			       rig.m_panel.share_panel( ).act( "keep" ) && rig.names( ) == names_t{ "First", "Second" } &&
			       rig.in_use( 0 ) && rig.pick( empty_map ).empty( );
		}

		// an import with the picked route in it is a new version of that route: it stays the one in use.
		bool test_import_keeps_pick( ) {
			panel_rig_t rig;
			if( !rig.start( empty_map ) ||
			    !rig.m_snaps.save_set( { page_route( "Other", 1, false ), page_route( "Second", 1, false ) } ) ||
			    !uses( rig, 1 ) )
				return false;

			return says_on_import( rig, empty_map, import_replaces ) && rig.m_panel.share_panel( ).act( "keep" ) &&
			       rig.names( ) == names_t{ "First", "Second" } && rig.in_use( 1 );
		}

		// routes that never arm in the same place may share a name, but not the picked one's: it would be picked as well.
		bool test_picked_name( ) {
			panel_rig_t        rig;
			const snap_route_t slow = choice_route( "", fullgame, false, "Slow" );
			const snap_route_t fast = choice_route( "", challenge_mode, false, "Fast" );
			if( !rig.start( empty_map ) || !rig.m_snaps.save_set( { slow, fast } ) || !rig.open_row( 1 ) )
				return false;

			if( !rig.m_snaps.pick_map( empty_map, slow ) || rig.m_panel.rename( "Slow" ) ||
			    !text_is( rig.m_panel.note( ), "Another route has that name." ) || rig.names( ) != names_t{ "Slow", "Fast" } )
				return false;

			// with its own route picked the name is free.
			return rig.m_snaps.pick_map( empty_map, fast ) && rig.m_panel.rename( "Slow" ) &&
			       rig.names( ) == names_t{ "Slow", "Slow" };
		}

		// deleting a route that isn't the picked one leaves the pick as it is.
		bool test_delete_other( ) {
			panel_rig_t rig;
			return rig.start( empty_map ) && rig.new_route( 90.0f ) && rig.new_route( -90.0f ) && uses( rig, 1 ) &&
			       rig.delete_route( 0 ) && rig.in_use( 0 ) && rig.pick( empty_map ) == "yours:My route 2";
		}

		// -- workshop maps --

		// the routes of a workshop map are in a file with the map's own name. the next start has them, and so has a new
		// version of the map, which the game names with another number.
		bool test_workshop_map( ) {
			const names_t routes{ "My route", "My route 2" };
			const names_t file{ "My_Chamber" };

			panel_rig_t rig;
			if( !rig.start( "workshop/1234567890/My_Chamber" ) || !rig.new_route( 90.0f ) || !rig.new_route( -90.0f ) ||
			    !uses( rig, 1 ) || route_maps( rig.m_user ) != file )
				return false;

			if( !rig.start_again( ) || rig.names( ) != routes || !rig.in_use( 1 ) || !rig.route_row_shown( ) )
				return false;

			// the new version, and an edit there.
			rig.load( "workshop/9876543210/my_chamber" );
			if( rig.names( ) != routes || !rig.in_use( 1 ) || !rig.route_row_shown( ) )
				return false;

			return rig.delete_route( 0 ) && route_maps( rig.m_user ) == file &&
			       saved_names( rig, "My_Chamber" ) == names_t{ "My route 2" };
		}

		// a workshop map with a chamber's name has routes of its own, and none of that chamber's.
		bool test_workshop_chamber( ) {
			panel_rig_t rig;
			if( !rig.start( "workshop/1234567890/sp_a2_bts3" ) || !rig.names( ).empty( ) || !rig.new_route( 90.0f ) ||
			    route_maps( rig.m_user ) != names_t{ "workshop_sp_a2_bts3" } )
				return false;

			// the chamber still has the community's.
			rig.load( community_map );
			if( rig.names( ).size( ) != 1 || !rig.m_snaps.route( )->m_builtin )
				return false;

			rig.load( "workshop/9876543210/SP_A2_BTS3" );
			if( rig.names( ) != names_t{ "My route" } )
				return false;

			// the client knows every map with community routes as a chamber.
			for( const route_file_t& file : read_route_files( base_folder( ), true ) ) {
				if( route_map( "workshop/1234567890/" + file.m_map ) != "workshop_" + file.m_map )
					return false;
			}

			return true;
		}

		// a code made before the client knew workshop maps by their file name fits the map all the same.
		bool test_workshop_code( ) {
			snap_route_t route    = page_route( "Shared", 1, false );
			route.m_places.m_maps = { "workshop/1234567890/my_chamber" };

			panel_rig_t rig;
			if( !rig.start( "workshop/9876543210/my_chamber" ) )
				return false;

			share::SharePanel& share = rig.m_panel.share_panel( );
			share.act( "import" );
			return share.load( share::encode( share::kind_t::viewsnap_routes, file_version,
			                                  route_file_text( { route }, { } ) ) ) &&
			       share.act( "keep" ) && saved_names( rig, "my_chamber" ) == names_t{ "Shared" } && rig.in_use( 0 );
		}

		constexpr test_t tests[]{
		    { "viewsnaps route files that can't be read", test_broken_files },
		    { "viewsnaps a file that can't be read stays", test_broken_stays },
		    { "viewsnaps the editor on a file that can't be read", test_unread_origin },
		    { "viewsnaps a file held at the start", test_held_at_the_start },
		    { "viewsnaps a file held for a moment", test_held_for_a_moment },
		    { "viewsnaps a file that changes meanwhile", test_changed_meanwhile },
		    { "viewsnaps the page reads the files again", test_page_reads_again },
		    { "viewsnaps routes that can't be saved", test_unsaved_set },
		    { "viewsnaps a file with other capitals", test_other_capitals },
		    { "viewsnaps an unread file with other capitals", test_unread_other_capitals },
		    { "viewsnaps a file copied for another map", test_copied_file },
		    { "viewsnaps routes left in the settings", test_config_routes },
		    { "viewsnaps an import over a file that can't be read", test_import_over_unread },
		    { "viewsnaps an import does what it said", test_import_as_said },
		    { "viewsnaps an import and a question for the map before", test_left_behind },
		    { "viewsnaps a reset keeps the pick", test_reset_keeps_pick },
		    { "viewsnaps the pick of a route that is gone", test_lost_pick },
		    { "viewsnaps an import keeps the picked route", test_import_keeps_pick },
		    { "viewsnaps the picked route's name", test_picked_name },
		    { "viewsnaps deleting another route than the picked one", test_delete_other },
		    { "viewsnaps routes on a workshop map", test_workshop_map },
		    { "viewsnaps a workshop map with a chamber's name", test_workshop_chamber },
		    { "viewsnaps a code for a workshop map", test_workshop_code },
		};
	}

	test_table_t viewsnaps_files_tests( ) noexcept {
		return make_table( tests );
	}
}
