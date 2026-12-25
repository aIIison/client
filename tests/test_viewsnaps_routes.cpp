#include "config.h"
#include "events.h"
#include "files.h"
#include "hud/share_code.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "viewsnaps_test_support.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the player's routes keep every field through the config, floats exactly.
		// kind_infos has one row per kind, in the enum's order, so the
		// editor's kind choice and kind_label follow a new kind.
		bool kinds_in_order( ) {
			for( std::size_t index = 0; index < std::size( kind_infos ); ++index ) {
				if( static_cast< std::size_t >( kind_infos[ index ].m_kind ) != index )
					return false;
			}

			return true;
		}

		bool locks_in_order( ) {
			for( std::size_t index = 0; index < std::size( lock_infos ); ++index ) {
				if( static_cast< std::size_t >( lock_infos[ index ].m_lock ) != index )
					return false;
			}

			return true;
		}

		bool test_player_routes_text( ) {
			std::vector< snap_route_t > routes = srconfigs_routes( );
			routes.resize( 3 );
			routes[ 1 ].m_name                  = "My \"route\" | one";
			routes[ 1 ].m_steps[ 0 ].m_hint     = "1 up, 1 right; then jump";
			routes[ 1 ].m_steps[ 0 ].m_from_yaw = 0.1f;
			routes[ 1 ].m_steps[ 0 ].m_kind     = snap_kind_t::mini;
			routes[ 1 ].m_steps[ 0 ].m_lock     = axis_lock_t::yaw_only;
			routes[ 2 ].m_places.m_maps.clear( );  // names no map: dropped
			const std::vector< snap_route_t > back = parse_routes( routes_text( routes ).c_str( ) );

			if( !( back.size( ) == 2 && parse_routes( "" ).empty( ) && parse_routes( "{ }" ).empty( ) &&
			       parse_routes( "[ { \"name\": \"x\" } ]" ).empty( ) ) )
				return false;

			for( std::size_t index = 0; index < back.size( ); ++index ) {
				const snap_route_t& from = routes[ index ];
				const snap_route_t& to   = back[ index ];

				if( !( !to.m_builtin && to.m_name == from.m_name && to.m_places.m_where == from.m_places.m_where &&
				       to.m_places.m_maps == from.m_places.m_maps && to.m_choice == from.m_choice &&
				       to.m_variant == from.m_variant && to.m_intro == from.m_intro &&
				       to.m_auto_arm == from.m_auto_arm && to.m_category == from.m_category &&
				       to.m_not_category == from.m_not_category && to.m_steps.size( ) == from.m_steps.size( ) ) )
					return false;

				for( std::size_t step = 0; step < to.m_steps.size( ); ++step ) {
					const snap_step_t& a = from.m_steps[ step ];
					const snap_step_t& b = to.m_steps[ step ];
					if( !( a.m_kind == b.m_kind && a.m_from_pitch == b.m_from_pitch && a.m_from_yaw == b.m_from_yaw &&
					       a.m_to_pitch == b.m_to_pitch && a.m_to_yaw == b.m_to_yaw && a.m_turn == b.m_turn &&
					       a.m_lock == b.m_lock && a.m_hint == b.m_hint ) )
						return false;
				}
			}

			// version 2's locked kinds read as a locked snap, its own divider left out.
			const std::vector< snap_route_t > old = parse_routes(
			    "[ { \"name\": \"x\", \"maps\": [ \"m\" ], \"steps\": [ { \"kind\": \"yaw_only\", \"divider\": 750 }, "
			    "{ \"kind\": \"pitch_only\" }, { \"kind\": \"full\" }, { \"kind\": \"turn\", \"lock\": \"yaw\" } ] } "
			    "]" );
			if( !( old.size( ) == 1 && old[ 0 ].m_steps.size( ) == 4 &&
			       old[ 0 ].m_steps[ 0 ].m_kind == snap_kind_t::snap &&
			       old[ 0 ].m_steps[ 0 ].m_lock == axis_lock_t::yaw_only &&
			       old[ 0 ].m_steps[ 1 ].m_lock == axis_lock_t::pitch_only &&
			       old[ 0 ].m_steps[ 2 ].m_kind == snap_kind_t::snap &&
			       old[ 0 ].m_steps[ 2 ].m_lock == axis_lock_t::both &&
			       old[ 0 ].m_steps[ 3 ].m_lock == axis_lock_t::both &&
			       routes_text( old ).find( "divider" ) == std::string::npos ) )
				return false;

			const snap_step_t step = recorded_step( -95.0f, 270.0f, 12.5f, -190.0f );
			return step.m_kind == snap_kind_t::snap && step.m_from_pitch == -89.0f &&
			       close( step.m_from_yaw, -90.0f ) && step.m_to_pitch == 12.5f && close( step.m_to_yaw, 170.0f ) &&
			       step.m_hint == "1 down 1 right" &&
			       direction_hint( step_of( 89.0f, 45.0f, -20.0f, -160.0f ) ) == "1 up 1 left" &&
			       direction_hint( step_of( -89.0f, 0.0f, -80.0f, -10.0f, snap_kind_t::snap,
			                                axis_lock_t::yaw_only ) ) == "1 right" &&
			       std::string{ kind_label( snap_kind_t::mini ) } == "Mini-snap" && kinds_in_order( ) &&
			       locks_in_order( ) && kind_pickable( snap_kind_t::mini ) && !kind_pickable( snap_kind_t::turn ) &&
			       !kind_pickable( snap_kind_t::fixed ) &&
			       std::string{ kind_label( snap_kind_t::fixed ) } == "Set sensitivity";
		}

		// Record snap from this view: in Run mode as in Practice; two presses add a
		// step from the first view to the second to the player's route for
		// the map, which then arms before srconfigs' own.
		struct recorder_rig_t {
			Events                     m_events;
			Config                     m_config;
			settings::HeldValues       m_held;
			viewsnaps::Viewsnaps       m_snaps;
			float                      m_pitch{ 89.0f };
			float                      m_yaw{ 45.0f };
			bool                       m_run_mode{ true };
			std::string                m_map{ "sp_a2_bts3" };
			std::vector< std::string > m_toasts;
		};

		// nothing to read from the console, toasts kept.
		bool accept_command( void*, const char* ) {
			return true;
		}

		bool no_cvar( void*, const char*, float& ) {
			return false;
		}

		void keep_toast( void* context, const char* text, bool ) {
			static_cast< recorder_rig_t* >( context )->m_toasts.emplace_back( text );
		}

		void recorder_where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
			here      = { single_player | challenge_mode, static_cast< recorder_rig_t* >( context )->m_map };
			challenge = true;
			category  = "sp_cm";
		}

		bool read_view( void* context, float& pitch, float& yaw ) {
			pitch = static_cast< recorder_rig_t* >( context )->m_pitch;
			yaw   = static_cast< recorder_rig_t* >( context )->m_yaw;

			return true;
		}

		bool rig_in_run_mode( void* context ) {
			return static_cast< recorder_rig_t* >( context )->m_run_mode;
		}

		// the rig's sources, without a folder of routes.
		viewsnaps::sources_t rig_sources( recorder_rig_t& rig ) {
			viewsnaps::sources_t sources{ };
			sources.m_events  = &rig.m_events;
			sources.m_config  = &rig.m_config;
			sources.m_held    = &rig.m_held;
			sources.m_context = &rig;
			sources.m_run     = accept_command;
			sources.m_cvar    = no_cvar;
			sources.m_toast   = keep_toast;
			sources.m_where   = recorder_where;
			sources.m_view    = read_view;

			return sources;
		}

		// Run mode records too: it only reads the view. on the base set the snap starts a route of the player's,
		// and the whole set, base routes and theirs, becomes their own file.
		bool records_first_snap( recorder_rig_t& rig, std::size_t base_count ) {
			// Run mode records too: it only reads the view (the rig starts in Run mode).
			// on the base set the snap starts a route of the player's, and the
			// whole set becomes their own file: base routes and theirs.
			if( !( base_count > 0 && rig.m_snaps.may_record( ) && rig.m_snaps.action( "record" ) &&
			       rig.m_snaps.recording( ) ) )
				return false;

			// the second press adds the step to a file of the player's.
			rig.m_pitch = -20.0f;
			rig.m_yaw   = 200.0f;
			if( !( rig.m_snaps.record( ) && !rig.m_snaps.recording( ) &&
			       rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user &&
			       rig.m_snaps.map_set( ).size( ) == base_count + 1 ) )
				return false;

			const snap_route_t& mine = *rig.m_snaps.map_set( ).back( );
			if( !( mine.m_name == "My route" && mine.m_places.m_maps.size( ) == 1 &&
			       mine.m_places.m_maps[ 0 ] == "sp_a2_bts3" &&
			       mine.m_steps.size( ) == 1 && mine.m_steps[ 0 ].m_from_pitch == 89.0f &&
			       mine.m_steps[ 0 ].m_from_yaw == 45.0f && mine.m_steps[ 0 ].m_to_pitch == -20.0f &&
			       close( mine.m_steps[ 0 ].m_to_yaw, -160.0f ) && !mine.m_builtin &&
			       rig.m_snaps.editing( ) == static_cast< std::int32_t >( base_count ) ) )
				return false;

			return true;
		}

		// a second snap joins the route; an emptied set is still theirs, and Reset to base brings the base set back.
		bool keeps_recorded_set( recorder_rig_t& rig, const std::string& user, std::size_t base_count ) {
			// a second snap goes to the same route, marked for the panel; the map's file keeps the set.
			if( !( rig.m_snaps.recorded_index( ) == 0 && rig.m_snaps.record( ) && rig.m_snaps.record( ) &&
			       rig.m_snaps.map_set( ).back( )->m_steps.size( ) == 2 && rig.m_snaps.recorded_index( ) == 1 ) )
				return false;

			const std::vector< snap_route_t > saved = read_route_folder( user, false );
			if( !( saved.size( ) == base_count + 1 && saved.back( ).m_steps.size( ) == 2 &&
			       std::filesystem::exists( std::filesystem::u8path( user + "/sp_a2_bts3.viewsnaps.json" ) ) ) )
				return false;

			// the player's set replaces the base set as a whole: an empty one is still theirs.
			if( !( rig.m_snaps.save_set( { } ) && rig.m_snaps.map_set( ).empty( ) && !rig.m_snaps.route( ) &&
			       rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user &&
			       std::filesystem::exists( std::filesystem::u8path( user + "/sp_a2_bts3.viewsnaps.json" ) ) ) )
				return false;

			// Reset to base deletes their file only: the base set is back.
			if( !( rig.m_snaps.reset_to_base( ) && rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::base &&
			       rig.m_snaps.map_set( ).size( ) == base_count && rig.m_snaps.route( ) &&
			       rig.m_snaps.route( )->m_builtin &&
			       !std::filesystem::exists( std::filesystem::u8path( user + "/sp_a2_bts3.viewsnaps.json" ) ) &&
			       !rig.m_snaps.reset_to_base( ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a file from before sets: the base routes it didn't replace join it once, after its own, and it is rewritten.
		bool adopts_old_file( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			// a file from before sets sat beside the base routes: the base routes
			// it didn't replace join it once, after its own, and it is rewritten.
			std::vector< snap_route_t > old{ *find_route( srconfigs_routes( ), "sp_a3_crazy_box", "hard" ) };
			old[ 0 ].m_steps.resize( 1 );
			old[ 0 ].m_builtin = false;
			snap_route_t extra = old[ 0 ];
			extra.m_name       = "Mine";
			extra.m_choice.clear( );
			old.push_back( extra );
			std::string text = route_file_text( old, { } );
			text.replace( text.find( "\"version\": " + std::to_string( file_version ) ), 12, "\"version\": 1" );
			if( !( write_file( user + "/sp_a3_crazy_box.viewsnaps.json", text ) && rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_map        = "sp_a3_crazy_box";
			const auto crazy = rig.m_snaps.map_set( );
			if( !( rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user && crazy.size( ) == 4 &&
			       crazy[ 0 ]->m_variant == "hard" && crazy[ 0 ]->m_steps.size( ) == 1 &&
			       crazy[ 1 ]->m_name == "Mine" && crazy[ 2 ]->m_variant == "easy" && crazy[ 3 ]->m_variant == "cm" ) )
				return false;

			std::string again;
			if( !( read_file( user + "/sp_a3_crazy_box.viewsnaps.json", again ) &&
			       again.find( "\"version\": 3" ) != std::string::npos ) )
				return false;

			rig.m_snaps.remove( );
			if( !( rig.m_snaps.install( sources ) && rig.m_snaps.map_set( ).size( ) == 4 ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a version 2 file keeps its routes and is written again: its yaw_only snap as a pitch-locked one.
		bool rewrites_version_2( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			std::string again;

			// a version 2 file keeps its routes and is written again: its
			// yaw_only snap as a pitch-locked snap, its own divider gone.
			if( !( write_file(
			           user + "/sp_a3_crazy_box.viewsnaps.json",
			           "{ \"version\": 2, \"routes\": [ { \"name\": \"Two\", \"maps\": [ \"sp_a3_crazy_box\" ], "
			           "\"steps\": [ { \"kind\": \"yaw_only\", \"to_yaw\": 90, \"divider\": 750 } ] } ] }" ) &&
			       rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_map = "sp_a3_crazy_box";

			if( !( rig.m_snaps.map_set( ).size( ) == 1 &&
			       rig.m_snaps.map_set( )[ 0 ]->m_steps[ 0 ].m_lock == axis_lock_t::yaw_only &&
			       read_file( user + "/sp_a3_crazy_box.viewsnaps.json", again ) &&
			       again.find( "\"version\": 3" ) != std::string::npos &&
			       again.find( "\"lock\": \"yaw\"" ) != std::string::npos &&
			       again.find( "divider" ) == std::string::npos ) )
				return false;

			rig.m_snaps.remove( );
			rig.m_map = "sp_a2_bts3";

			return true;
		}

		// routes an older version kept in the config move into the files, each map's joining its set.
		bool moves_config_routes( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			// routes an older version kept in the config move into the files
			// at the next start, each map's joining its set, and the setting empties.
			std::vector< snap_route_t > old = srconfigs_routes( );
			old.resize( 2 );
			const setting_id_t setting = rig.m_config.find( routes_setting );
			if( !( setting != invalid_setting && rig.m_config.set_text( setting, routes_text( old ).c_str( ) ) &&
			       rig.m_snaps.install( sources ) ) )
				return false;

			if( !( std::string{ rig.m_config.text( setting ) } == "[]" &&
			       std::filesystem::exists(
			           std::filesystem::u8path( user + "/" + old[ 0 ].m_places.m_maps[ 0 ] + ".viewsnaps.json" ) ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// Make it yours copies the community's routes, but never over a file of the player's that couldn't be read.
		bool makes_yours( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			const std::string file = user + "/sp_a2_bts3.viewsnaps.json";
			const std::string typo = "{ \"version\": 3, \"routes\": [ {";

			if( !write_file( file, typo ) || !rig.m_snaps.install( sources ) )
				return false;

			// the file stays as it is, and the player hears why. the editor's save leaves it alone too.
			std::string error;
			std::string kept;
			const bool  refused = !rig.m_snaps.make_yours( "sp_a2_bts3", error ) && !error.empty( ) &&
			                     !write_route_file( user, "sp_a2_bts3", { } ) && read_file( file, kept ) &&
			                     kept == typo;

			// without it the community's become theirs, once.
			std::filesystem::remove( std::filesystem::u8path( file ) );
			const bool made = rig.m_snaps.make_yours( "sp_a2_bts3", error ) && error.empty( ) &&
			                  rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user &&
			                  !rig.m_snaps.make_yours( "sp_a2_bts3", error );

			rig.m_snaps.remove( );

			return refused && made;
		}

		// Record snap from this view: two presses add a step from the first view to the second to the player's route
		// for the map, which then arms before srconfigs' own.
		bool test_recorder( ) {
			// a rig with a user folder of its own and a view to record.
			recorder_rig_t       rig;
			TempFolder           data{ "viewsnaps_recorder" };
			const std::string    base    = base_folder( );
			const std::string    user    = data.file( "viewsnaps/user" );
			viewsnaps::sources_t sources = rig_sources( rig );
			sources.m_base_folder        = base.c_str( );
			sources.m_user_folder        = user.c_str( );

			if( !( rig.m_snaps.install( sources ) ) )
				return false;

			// the map starts on the base set's built-in route.
			rig.m_events.dispatch( level_start_event_t{ "sp_a2_bts3", 1 } );
			const snap_route_t* builtin = rig.m_snaps.route( );
			if( !( builtin && builtin->m_builtin ) )
				return false;

			if( !( rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::base && rig.m_snaps.base_available( ) ) )
				return false;

			const std::size_t base_count = rig.m_snaps.map_set( ).size( );

			return records_first_snap( rig, base_count ) && keeps_recorded_set( rig, user, base_count ) &&
			       adopts_old_file( rig, sources, user ) && rewrites_version_2( rig, sources, user ) &&
			       makes_yours( rig, sources, user ) && moves_config_routes( rig, sources, user );
		}

		// the first press says where the view is: with at most two decimals in Run mode, in full in Practice. the snap
		// keeps the full angles in both.
		bool says_and_keeps_start( bool run_mode, const std::string& shown ) {
			recorder_rig_t rig;
			rig.m_run_mode = run_mode;
			rig.m_pitch    = 12.34567f;
			rig.m_yaw      = -98.76543f;

			TempFolder           data{ "viewsnaps_readout" };
			const std::string    user    = data.file( "viewsnaps/user" );
			viewsnaps::sources_t sources = rig_sources( rig );
			sources.m_user_folder        = user.c_str( );
			sources.m_run_mode           = rig_in_run_mode;

			// Viewsnaps is off, as it is until the player turns it on.
			if( !rig.m_snaps.install( sources ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a2_bts3", 1 } );

			// the notification and the recorder panel say the same angles.
			const bool said = rig.m_snaps.record( ) && rig.m_toasts.size( ) == 1 &&
			                  rig.m_toasts[ 0 ].find( "kept at " + shown + "." ) != std::string::npos &&
			                  rig.m_snaps.recorded_from_text( ) == shown;

			rig.m_pitch = -20.0f;
			if( !said || !rig.m_snaps.record( ) || rig.m_snaps.map_set( ).empty( ) )
				return false;

			const snap_route_t& mine = *rig.m_snaps.map_set( ).back( );
			return mine.m_steps.size( ) == 1 && mine.m_steps[ 0 ].m_from_pitch == 12.34567f &&
			       mine.m_steps[ 0 ].m_from_yaw == -98.76543f;
		}

		bool test_recorder_readout( ) {
			return says_and_keeps_start( true, "12.35\xC2\xB0, -98.77\xC2\xB0" ) &&
			       says_and_keeps_start( false, "12.34567\xC2\xB0, -98.76543\xC2\xB0" );
		}

		// the route a map arms is picked per map and kept (viewsnaps.picks);
		// Try snap picks the route and arms, and says why when it can't.
		snap_route_t page_route( const char* name, std::size_t steps, bool builtin ) {
			snap_route_t made;
			made.m_name = name;
			made.m_steps.resize( steps );
			made.m_builtin = builtin;

			return made;
		}

		// what a row says after its map and name.
		bool detail_is( const page_row_t& row, const char* detail ) {
			if( std::strcmp( row.m_detail, detail ) == 0 )
				return true;

			std::printf( "\n  %s: '%s', not '%s'\n", row.m_map, row.m_detail, detail );
			return false;
		}

		// the Settings page's rows: the player's routes first, then the community's for the other maps. the one a
		// map arms is in use: the pick, or without one the map's first.
		bool test_page_rows( ) {
			std::vector< route_file_t > yours{
			    { "sp_a2_bts3", 2, { page_route( "Mine", 1, false ), page_route( "Other", 2, false ) } } };
			std::vector< route_file_t > community{
			    { "sp_a2_bts3", 2, { page_route( "Base", 1, true ) } },
			    { "sp_a3_jump_intro", 2, { page_route( "Jump", 3, true ), page_route( "Jump 2", 1, true ) } } };

			std::vector< page_row_t > rows = list_rows(
			    yours, community, picks_set( "", "sp_a2_bts3", pick_key( yours[ 0 ].m_routes[ 1 ] ) ), "sp_a2_bts3" );
			if( rows.size( ) != 4 || yours_count( rows ) != 2 )
				return false;

			// the player's two, the second picked, in place of the community's one.
			if( !( rows[ 0 ].m_yours && rows[ 0 ].m_can_use && rows[ 0 ].m_current &&
			       detail_is( rows[ 0 ], "1 snap. Replaces the community routes." ) && rows[ 1 ].m_yours &&
			       !rows[ 1 ].m_can_use && rows[ 1 ].m_current &&
			       detail_is( rows[ 1 ], "2 snaps. Replaces the community routes." ) ) )
				return false;

			// the other map's, whose first is in use.
			if( !( !rows[ 2 ].m_yours && !rows[ 2 ].m_can_use && !rows[ 2 ].m_current &&
			       detail_is( rows[ 2 ], "3 snaps." ) && rows[ 3 ].m_can_use && detail_is( rows[ 3 ], "1 snap." ) &&
			       rows[ 3 ].m_index == 3 && rows[ 3 ].m_route == 1 ) )
				return false;

			// Revert's question follows its route when another map's rows come before it, and goes with the file.
			const page_row_t asked = rows[ 1 ];
			yours.insert( yours.begin( ), { "sp_a1_intro3", 2, { page_route( "First", 1, false ) } } );

			if( question_row( list_rows( yours, community, "", "" ), asked ) != 2 ||
			    question_row( list_rows( { }, community, "", "" ), asked ) != -1 )
				return false;

			yours.erase( yours.begin( ) );

			// the loaded map's routes come first in their list, in file order.
			rows = list_rows( { }, community, "", "sp_a3_jump_intro" );
			if( !( rows.size( ) == 3 && yours_count( rows ) == 0 && rows[ 0 ].m_current && rows[ 0 ].m_route == 0 &&
			       rows[ 1 ].m_current && rows[ 1 ].m_route == 1 && !rows[ 2 ].m_current && rows[ 2 ].m_index == 2 ) )
				return false;

			// a map's only route is in use, and Revert has somewhere to go back to where Delete hasn't.
			if( !( !rows[ 2 ].m_can_use && std::strcmp( rows[ 2 ].m_revert, "Revert" ) == 0 ) )
				return false;

			rows = list_rows( yours, { }, "", "" );
			if( !( rows.size( ) == 2 && detail_is( rows[ 0 ], "1 snap." ) &&
			       std::strcmp( rows[ 0 ].m_revert, "Delete" ) == 0 ) )
				return false;

			// a pick of a route the map no longer has falls back to its first.
			rows = list_rows( { }, community, picks_set( "", "sp_a3_jump_intro", "srconfigs:Gone" ), "" );
			return !rows[ 1 ].m_can_use && rows[ 2 ].m_can_use;
		}

		snap_route_t choice_route( const char* variant, settings::condition_t where, bool builtin,
		                           const char* name = "Secret Panel" ) {
			snap_route_t made;
			made.m_name           = name;
			made.m_choice         = *variant ? "viewsnap_secret_panel" : "";
			made.m_variant        = variant;
			made.m_places.m_where = where;
			made.m_places.m_maps  = { "sp_a1_intro7" };
			made.m_builtin        = builtin;
			made.m_steps.resize( 2 );

			return made;
		}

		// routes of one map that share a name: each is told apart by
		// its variant or place, Use's pick marks only its own choice, and a
		// map's name shows once.
		bool test_page_choices( ) {
			const std::vector< route_file_t > base{
			    { "sp_a1_intro7",
			      2,
			      { choice_route( "pancake", anywhere, true ), choice_route( "syrup", anywhere, true ),
			        choice_route( "waffle", fullgame, true ), choice_route( "waffle", challenge_mode, true ) } },
			    { "mp_coop_tbeam_polarity",
			      2,
			      { choice_route( "", orange, true, "Coop Polarity" ),
			        choice_route( "", blue, true, "Coop Polarity" ) } } };

			// no pick: the first route's choice is in use, the others can be used.
			std::vector< page_row_t > rows = list_rows( { }, base, "", "" );
			if( !( rows.size( ) == 6 && !rows[ 0 ].m_can_use && rows[ 1 ].m_can_use && rows[ 2 ].m_can_use &&
			       rows[ 3 ].m_can_use ) )
				return false;

			if( !( std::string{ rows[ 0 ].m_name } == "Pancake" && std::string{ rows[ 2 ].m_name } == "Waffle" &&
			       std::string{ rows[ 0 ].m_title } == settings::map_label( "sp_a1_intro7" ) ) )
				return false;

			// the polarity routes share their key: both in use in their colour, neither repeats the map's name.
			if( !( !rows[ 4 ].m_can_use && !rows[ 5 ].m_can_use && !rows[ 4 ].m_name[ 0 ] &&
			       std::string{ rows[ 4 ].m_title } == settings::map_label( "mp_coop_tbeam_polarity" ) &&
			       std::string{ rows[ 4 ].m_detail }.find( settings::place_label( { orange, {} } ) ) !=
			           std::string::npos &&
			       std::string{ rows[ 5 ].m_detail }.find( settings::place_label( { blue, {} } ) ) !=
			           std::string::npos ) )
				return false;

			// the pick of the second route marks it alone; a waffle pick marks both of its places.
			rows = list_rows( { }, base, picks_set( "", "sp_a1_intro7", pick_key( base[ 0 ].m_routes[ 1 ] ) ), "" );
			if( !( rows[ 0 ].m_can_use && !rows[ 1 ].m_can_use && rows[ 2 ].m_can_use && rows[ 1 ].m_route == 1 ) )
				return false;

			rows = list_rows( { }, base, picks_set( "", "sp_a1_intro7", pick_key( base[ 0 ].m_routes[ 3 ] ) ), "" );
			if( !( rows[ 0 ].m_can_use && rows[ 1 ].m_can_use && !rows[ 2 ].m_can_use && !rows[ 3 ].m_can_use ) )
				return false;

			// the player's copy of a base route keeps its pick, and its name stays
			// unrepeated; a route of their own shows its name.
			std::vector< route_file_t > yours{
			    { "mp_coop_tbeam_polarity",
			      2,
			      { choice_route( "", orange, false, "Coop Polarity" ), choice_route( "", blue, false, "Mine" ) } } };
			rows = list_rows( yours, base, picks_set( "", "mp_coop_tbeam_polarity", "srconfigs:Coop Polarity" ), "" );
			if( !( !rows[ 0 ].m_can_use && rows[ 1 ].m_can_use && !rows[ 0 ].m_name[ 0 ] &&
			       std::string{ rows[ 1 ].m_name } == "Mine" ) )
				return false;

			// the community's for that map go, the other map's stay.
			if( rows.size( ) != 6 )
				return false;

			// a route's own name: its variant, short ones in capitals, else its name.
			snap_route_t named = choice_route( "cm", anywhere, true );
			if( !( route_label( named ) == "CM" &&
			       route_label( choice_route( "pancake", anywhere, true ) ) == "Pancake" ) )
				return false;

			named.m_variant.clear( );
			if( !( route_label( named ) == "Secret Panel" ) )
				return false;

			named.m_name.clear( );
			if( !( route_label( named ) == "Route" && used_pick( { }, "srconfigs:x" ).empty( ) ) )
				return false;

			return true;
		}

		using names_t = std::vector< std::string >;

		// what the route row of the map loaded offers, by name. its list ends at the first null id.
		names_t offered( const recorder_rig_t& rig ) {
			const std::string     name = route_row_prefix + rig.m_map;
			const setting_info_t* info = rig.m_config.info( rig.m_config.find( name.c_str( ) ) );
			names_t               names;

			for( std::size_t index = 0; info && index < info->m_choice_count; ++index ) {
				if( !info->m_choices[ index ].m_id )
					break;

				names.emplace_back( info->m_choices[ index ].m_label );
			}

			return names;
		}

		// srconfigs' choice picks first (Easy); picking Hard arms it, is kept across a load and follows the map's
		// settings row. Try snap with viewsnaps off says so.
		bool picks_from_choice( recorder_rig_t& rig ) {
			// srconfigs' choice picks first: Easy, one snap.
			const snap_route_t* easy = rig.m_snaps.route( );
			const snap_route_t* hard = find_route( rig.m_snaps.routes( ), "sp_a3_crazy_box", "hard" );
			if( !( easy && easy->m_variant == "easy" && hard && rig.m_snaps.holds_here( *hard ) ) )
				return false;

			// picking Hard arms it here, and the pick is kept across a load.
			if( !( rig.m_snaps.pick( *hard ) && rig.m_snaps.route( ) == hard ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( rig.m_snaps.route( ) == hard &&
			       picks_get( rig.m_config.text( rig.m_config.find( picks_setting ) ), "sp_a3_crazy_box" ) ==
			           "srconfigs:viewsnap_crazy_box=hard" ) )
				return false;

			// the map's route row (it has three routes) follows the pick and sets it; a map with one route has no row.
			const setting_id_t row = rig.m_config.find( "viewsnap_route_sp_a3_crazy_box" );
			if( !( row != invalid_setting && offered( rig ) == names_t{ "Easy", "Hard", "CM" } &&
			       std::string{ rig.m_config.text( row ) } == "viewsnap_crazy_box=hard" &&
			       // the row is labelled with the map, each choice with the route's own name.
			       std::string{ rig.m_config.info( row )->m_label } == settings::map_label( "sp_a3_crazy_box" ) &&
			       rig.m_config.find( "viewsnap_route_sp_a2_bts3" ) == invalid_setting &&
			       rig.m_config.set_text( row, "viewsnap_crazy_box=cm" ) && rig.m_snaps.route( ) &&
			       rig.m_snaps.route( )->m_variant == "cm" &&
			       picks_get( rig.m_config.text( rig.m_config.find( picks_setting ) ), "sp_a3_crazy_box" ) ==
			           "srconfigs:viewsnap_crazy_box=cm" &&
			       rig.m_snaps.pick( *hard ) && std::string{ rig.m_config.text( row ) } == "viewsnap_crazy_box=hard" ) )
				return false;

			// Try snap with viewsnaps off says so and arms nothing.
			const std::size_t toasts = rig.m_toasts.size( );
			if( !( !rig.m_snaps.try_step( *easy, 0 ) && rig.m_toasts.size( ) == toasts + 1 && !rig.m_snaps.armed( ) &&
			       rig.m_snaps.route( ) == hard ) )
				return false;

			// it names the switch's group, as the keys do.
			constexpr const char* off{ "Viewsnaps are off: turn them on in Session settings, under Viewsnaps." };
			if( !( text_is( rig.m_toasts.back( ).c_str( ), off ) && rig.m_snaps.action( "next" ) &&
			       text_is( rig.m_toasts.back( ).c_str( ), off ) ) )
				return false;

			// a route for another map isn't picked.
			const snap_route_t* other = find_route( rig.m_snaps.routes( ), "sp_a2_bts3", "" );
			if( !( other && !rig.m_snaps.pick( *other ) && rig.m_snaps.route( ) == hard ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a value the retired choice settings kept becomes the map's pick once, unless it has one.
		bool moves_retired_choice( recorder_rig_t& rig, viewsnaps::sources_t& sources ) {
			// a value the retired choice settings kept becomes the map's pick
			// once, unless it has one, and the setting empties.
			const setting_id_t picks   = rig.m_config.find( picks_setting );
			const setting_id_t retired = rig.m_config.find( "viewsnap_crazy_box" );
			if( !( retired != invalid_setting && rig.m_config.set_text( picks, "" ) &&
			       rig.m_config.set_text( retired, "CM" ) && rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( rig.m_snaps.route( ) && rig.m_snaps.route( )->m_variant == "cm" &&
			       std::string{ rig.m_config.text( retired ) }.empty( ) &&
			       picks_get( rig.m_config.text( picks ), "sp_a3_crazy_box" ) == "srconfigs:viewsnap_crazy_box=cm" ) )
				return false;

			rig.m_snaps.remove( );
			if( !( rig.m_config.set_text( picks, "sp_a3_crazy_box yours:Mine\n" ) &&
			       rig.m_config.set_text( retired, "hard" ) && rig.m_snaps.install( sources ) &&
			       picks_get( rig.m_config.text( picks ), "sp_a3_crazy_box" ) == "yours:Mine" ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// the route a map arms is picked per map and kept (viewsnaps.picks); Try snap picks the route and arms, and
		// says why when it can't.
		bool test_picks( ) {
			// the kept text of the picks.
			if( !( picks_get( picks_set( picks_set( "", "a", "srconfigs:x=1" ), "b", "yours:B" ), "a" ) ==
			           "srconfigs:x=1" &&
			       picks_get( picks_set( "a srconfigs:x=1\n", "a", "yours:A" ), "a" ) == "yours:A" &&
			       picks_get( "a k\n", "b" ).empty( ) ) )
				return false;

			// a rig on Crazy Box.
			recorder_rig_t       rig;
			const std::string    routes  = base_folder( );
			viewsnaps::sources_t sources = rig_sources( rig );
			rig.m_map                    = "sp_a3_crazy_box";
			sources.m_base_folder        = routes.c_str( );

			if( !( rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );

			return picks_from_choice( rig ) && moves_retired_choice( rig, sources );
		}

		// -- the route editor and the Viewsnaps page --

		// where two routes are for, and whether the second is refused the first one's name.
		struct name_case_t {
			settings::condition_t m_first;
			settings::condition_t m_second;
			bool                  m_taken;
		};

		constexpr name_case_t name_cases[]{
		    // the same place, or one within the other.
		    { anywhere, anywhere, true },
		    { anywhere, challenge_mode, true },
		    { coop, coop | blue, true },
		    // Practice goes with the mode a chamber was loaded in.
		    { settings::only_in::practice, challenge_mode, true },
		    { fullgame, settings::only_in::practice, true },
		    // never at once.
		    { blue, orange, false },
		    { fullgame, challenge_mode, false },
		    { single_player, coop, false },
		};

		// a new route gets the first free name. a taken one is refused where both routes may hold: a pick goes by it.
		bool test_route_names( ) {
			const snap_route_t first  = page_route( "My route", 1, false );
			const snap_route_t second = page_route( "My route 2", 1, false );
			const snap_route_t third  = page_route( "My route 3", 1, false );

			if( !( free_route_name( { } ) == "My route" && free_route_name( { second } ) == "My route" &&
			       free_route_name( { first } ) == "My route 2" ) )
				return false;

			if( free_route_name( { third, first } ) != "My route 2" ||
			    free_route_name( { first, second, third } ) != "My route 4" )
				return false;

			for( const name_case_t& each : name_cases ) {
				const snap_route_t named = choice_route( "", each.m_first, false, "Mine" );
				const snap_route_t other = choice_route( "", each.m_second, false, "Other" );
				if( route_name_taken( { named, other }, 1, "Mine" ) != each.m_taken )
					return false;
			}

			// those that hold in different srconfigs categories share one too.
			snap_route_t solo     = choice_route( "", anywhere, false, "Mine" );
			solo.m_category       = "solocoop";
			snap_route_t not_solo = solo;
			not_solo.m_name       = "Other";
			if( !route_name_taken( { solo, not_solo }, 1, "Mine" ) )
				return false;

			not_solo.m_not_category = true;
			if( route_name_taken( { solo, not_solo }, 1, "Mine" ) )
				return false;

			// a route with a variant is picked by that, and an older set's double keeps its name.
			const snap_route_t waffle = choice_route( "waffle", anywhere, false );
			const snap_route_t plain  = choice_route( "", anywhere, false );
			return !route_name_taken( { plain, waffle }, 1, "Secret Panel" ) &&
			       !route_name_taken( { waffle, plain }, 1, "Secret Panel" ) &&
			       !route_name_taken( { first, first }, 1, "My route" );
		}

		// the rig with the route editor and the Viewsnaps page, and a folder for the player's files.
		struct panel_rig_t : recorder_rig_t {
			TempFolder     m_folder{ "viewsnaps_panel" };
			std::string    m_base{ base_folder( ) };
			std::string    m_user{ m_folder.file( "viewsnaps/user" ) };
			game_state_t   m_state{ };
			Ui             m_ui;
			ViewsnapsPanel m_panel;
			ViewsnapsPage  m_page;

			static void set_divider( void*, std::uint32_t, std::uint32_t ) {
			}

			bool install( ) {
				viewsnaps::sources_t sources = rig_sources( *this );
				sources.m_base_folder        = m_base.c_str( );
				sources.m_user_folder        = m_user.c_str( );
				sources.m_set_divider        = set_divider;

				panel_sources_t panel{ };
				panel.m_ui        = &m_ui;
				panel.m_viewsnaps = &m_snaps;

				page_sources_t page{ };
				page.m_ui          = &m_ui;
				page.m_config      = &m_config;
				page.m_viewsnaps   = &m_snaps;
				page.m_base_folder = m_base.c_str( );
				page.m_user_folder = m_user.c_str( );
				page.m_state       = &m_state;

				return m_snaps.install( sources ) && m_panel.install( panel ) && m_page.install( page );
			}

			// Viewsnaps on, in a map's challenge mode.
			bool start( const char* map ) {
				m_map = map;
				copy_text( m_state.m_map, map );

				using values_t             = rig_values_t< accept_command, no_cvar >;
				recorder_rig_t* const self = this;
				if( !m_held.install( m_config, { self, values_t::read, values_t::send } ) || !install( ) )
					return false;

				m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
				m_snaps.set_enabled( true );
				m_events.dispatch( level_start_event_t{ map, 1 } );

				return true;
			}

			// New route, then Record snap twice: from straight ahead to this yaw.
			bool new_route( float yaw ) {
				m_pitch = 0.0f;
				m_yaw   = 0.0f;
				if( !m_panel.add( ) || !m_panel.record( ) )
					return false;

				m_yaw = yaw;
				return m_panel.record( );
			}

			// Delete, whose first press only asks.
			bool delete_route( std::size_t row ) {
				return !m_panel.ask_delete( row ) && m_panel.ask_delete( row );
			}

			bool open_row( std::size_t row ) {
				return m_panel.rows( )[ row ].m_open || m_panel.open_route( row );
			}

			// Try snap on a row's first snap arms it, and the card says which way it turns.
			bool tries( std::size_t row, const char* way ) {
				if( !open_row( row ) || !m_panel.try_snap( 0 ) || !m_snaps.armed( ) )
					return false;

				return m_snaps.hint( ).m_move.find( way ) != std::string::npos;
			}

			// the map arms this row's route: the editor says so on that row alone, and the page has a Use on the others.
			bool in_use( std::size_t row ) {
				m_page.refresh( );

				for( std::size_t index = 0; index < m_panel.row_count( ); ++index ) {
					const bool arms_here = std::strstr( m_panel.rows( )[ index ].m_summary, "Arms here" ) != nullptr;
					const bool has_use   = m_page.rows( )[ index ].m_can_use;
					if( arms_here != ( index == row ) || has_use == ( index == row ) )
						return false;
				}

				return m_snaps.route( ) == m_snaps.map_set( )[ row ];
			}

			names_t names( ) const {
				names_t names;
				for( const snap_route_t* route : m_snaps.map_set( ) )
					names.push_back( route->m_name );

				return names;
			}

			// the route row of the map loaded, in the Session settings panel.
			bool route_row_shown( ) {
				settings::session_where_t where{ };
				copy_text( where.m_map, m_map );

				settings::SettingsModel session( m_config, true );
				session.set_where( where );
				session.show_page( settings::session_page_id );

				const std::string name = route_row_prefix + m_map;
				return row_for( session, m_config.find( name.c_str( ) ) ) != nullptr;
			}
		};

		// New route twice, a snap in each: Try snap and Use act on the one pressed.
		bool test_two_new_routes( ) {
			panel_rig_t rig;
			if( !rig.start( "sp_a1_intro1" ) || !rig.new_route( 90.0f ) || !rig.new_route( -90.0f ) )
				return false;

			// Try snap, in the second and then in the first.
			if( !( rig.tries( 1, "right" ) && rig.in_use( 1 ) && rig.tries( 0, "left" ) && rig.in_use( 0 ) ) )
				return false;

			// Use on the page, and the names that tell them apart.
			if( !( rig.m_page.use( 1 ) && rig.in_use( 1 ) && rig.names( ) == names_t{ "My route", "My route 2" } ) )
				return false;

			// Record snap makes a route too when none of the player's is for here: it gets a free name as well.
			if( !rig.m_snaps.save_set( { choice_route( "", fullgame, false, "My route" ) } ) )
				return false;

			return rig.m_snaps.record( ) && rig.m_snaps.record( ) &&
			       rig.names( ) == names_t{ "My route", "My route 2" };
		}

		// the map's route stays the map's route under a new name. a name another route has here is refused.
		bool test_rename( ) {
			panel_rig_t rig;
			if( !( rig.start( "sp_a1_intro1" ) && rig.new_route( 90.0f ) && rig.new_route( -90.0f ) &&
			       rig.tries( 1, "right" ) ) )
				return false;

			// the pick follows, and the snap armed stays armed.
			if( !( rig.m_panel.rename( "Faster" ) && rig.in_use( 1 ) && rig.m_snaps.armed( ) ) )
				return false;

			// the other one gets another name: still the same pick.
			if( !( rig.open_row( 0 ) && rig.m_panel.rename( "Safer" ) && rig.in_use( 1 ) ) )
				return false;

			// a name that is taken, with a space too many: the note says so and nothing changes.
			if( rig.m_panel.rename( "Faster " ) || !text_is( rig.m_panel.note( ), "Another route has that name." ) )
				return false;

			if( rig.names( ) != names_t{ "Safer", "Faster" } || !rig.in_use( 1 ) )
				return false;

			// the next start has it from the files.
			rig.m_page.remove( );
			rig.m_panel.remove( );
			rig.m_snaps.remove( );
			if( !rig.install( ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 2 } );
			rig.m_panel.refresh( );
			return rig.names( ) == names_t{ "Safer", "Faster" } && rig.in_use( 1 );
		}

		// a deleted route takes the map's pick with it, unless another route answers to the pick too.
		bool test_deleted_pick( ) {
			// a new route gets the name of the one that was in use, but isn't in use by that.
			panel_rig_t named;
			if( !( named.start( "sp_a1_intro1" ) && named.new_route( 90.0f ) && named.new_route( -90.0f ) &&
			       named.tries( 1, "right" ) ) )
				return false;

			if( !( named.delete_route( 1 ) && named.new_route( -90.0f ) && named.in_use( 0 ) ) ||
			    named.names( ) != names_t{ "My route", "My route 2" } )
				return false;

			// the map's row shows the route that arms after that, not the first one, which is for the full game.
			panel_rig_t mixed;
			if( !( mixed.start( "sp_a1_intro1" ) &&
			       mixed.m_snaps.save_set( { choice_route( "", fullgame, false, "Slow" ) } ) && mixed.new_route( 90.0f ) &&
			       mixed.new_route( -90.0f ) && mixed.tries( 2, "right" ) ) )
				return false;

			const setting_id_t mixed_row = mixed.m_config.find( "viewsnap_route_sp_a1_intro1" );
			if( !( mixed.delete_route( 2 ) && mixed.m_snaps.route( ) == mixed.m_snaps.map_set( )[ 1 ] &&
			       text_is( mixed.m_config.text( mixed_row ), "My route" ) ) )
				return false;

			// Waffle is a route for the full game and one for challenge mode: without the first it still is the map's.
			panel_rig_t waffle;
			if( !waffle.start( "sp_a1_intro7" ) )
				return false;

			const setting_id_t row = waffle.m_config.find( "viewsnap_route_sp_a1_intro7" );
			return waffle.m_config.set_text( row, "viewsnap_secret_panel=waffle" ) && waffle.delete_route( 2 ) &&
			       waffle.in_use( 2 );
		}

		// the code of two routes for a map is pasted: what the panel says it does.
		bool says_on_import( panel_rig_t& rig, const char* map, const char* ending ) {
			snap_route_t first     = page_route( "First", 1, false );
			first.m_places.m_maps  = { map };
			snap_route_t second    = page_route( "Second", 2, false );
			second.m_places.m_maps = { map };

			share::SharePanel& share = rig.m_panel.share_panel( );
			share.act( "import" );
			if( !share.load( share::encode( share::kind_t::viewsnap_routes, file_version,
			                                route_file_text( { first, second }, { } ) ) ) )
				return false;

			const std::string summary = "2 routes, 3 snaps for " + settings::map_label( map ) + ending;
			return share.ready( ) && text_is( share.summary( ), summary.c_str( ) );
		}

		// an import says whether it replaces routes of the player's own, and needs no name.
		bool test_route_import( ) {
			constexpr const char* saves{ ". Import saves them as your own routes for this map." };
			constexpr const char* replaces{ ". Import replaces your own routes for this map." };

			// a map with the community's route only.
			panel_rig_t rig;
			if( !( rig.start( "sp_a2_bts3" ) && says_on_import( rig, "sp_a2_bts3", saves ) ) )
				return false;

			// an empty name keeps nothing from being imported.
			share::SharePanel& share = rig.m_panel.share_panel( );
			share.set_name( "" );
			if( !( share.act( "keep" ) && !share.showing( ) && rig.names( ) == names_t{ "First", "Second" } ) )
				return false;

			// now the player has some. Close drops the import.
			if( !says_on_import( rig, "sp_a2_bts3", replaces ) )
				return false;

			share.act( "close" );

			// with their last route deleted there is nothing to replace.
			return rig.m_snaps.save_set( { } ) && says_on_import( rig, "sp_a2_bts3", saves );
		}

		// a route made, renamed, deleted or imported now is in its map's row at once. with one route there is nothing to
		// choose, and no row.
		bool test_route_row_follows( ) {
			panel_rig_t rig;
			if( !rig.start( "sp_a2_bts3" ) || !offered( rig ).empty( ) || rig.route_row_shown( ) )
				return false;

			// a second route: the row is there, and picks it.
			const std::string base = route_label( *rig.m_snaps.map_set( ).front( ) );
			if( !( rig.new_route( 90.0f ) && offered( rig ) == names_t{ base, "My route" } && rig.route_row_shown( ) ) )
				return false;

			const setting_id_t row = rig.m_config.find( "viewsnap_route_sp_a2_bts3" );
			if( !( rig.m_config.set_text( row, "My route" ) && rig.in_use( 1 ) ) )
				return false;

			// renamed: the row still shows it.
			if( !( rig.open_row( 1 ) && rig.m_panel.rename( "Faster" ) && offered( rig ) == names_t{ base, "Faster" } &&
			       text_is( rig.m_config.text( row ), "Faster" ) ) )
				return false;

			// deleted: one route again.
			if( !( rig.delete_route( 1 ) && offered( rig ).empty( ) && !rig.route_row_shown( ) ) )
				return false;

			// imported: the same row offers those.
			if( !( says_on_import( rig, "sp_a2_bts3", ". Import replaces your own routes for this map." ) &&
			       rig.m_panel.share_panel( ).act( "keep" ) ) )
				return false;

			return offered( rig ) == names_t{ "First", "Second" } && rig.route_row_shown( ) &&
			       rig.m_config.set_text( row, "Second" ) && rig.in_use( 1 );
		}

		// a map whose name has a dot has its row too.
		bool test_route_row_dotted( ) {
			panel_rig_t rig;
			return rig.start( "speed_v1.2" ) && rig.new_route( 90.0f ) && rig.new_route( -90.0f ) &&
			       offered( rig ) == names_t{ "My route", "My route 2" } && rig.route_row_shown( );
		}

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
		};

		// a file of the player's own that can't be read is named with the reason, for the log and on the page, and its
		// map has the community's routes.
		bool test_broken_files( ) {
			panel_rig_t rig;
			for( const broken_case_t& each : broken_cases ) {
				const std::string file   = rig.m_user + "/" + each.m_map + ".viewsnaps.json";
				const std::string folder = each.m_text ? rig.m_user : file;
				std::filesystem::create_directories( std::filesystem::u8path( folder ) );

				if( each.m_text && !write_file( file, each.m_text ) )
					return false;
			}

			if( !rig.start( "sp_a2_bts3" ) )
				return false;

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

			// the map loaded has the community's route.
			if( !rig.m_snaps.route( ) || !rig.m_snaps.route( )->m_builtin )
				return false;

			// a file put right is gone from the page when it opens again.
			const std::string mended = rig.m_user + "/sp_a1_intro2.viewsnaps.json";
			if( !write_file( mended, route_file_text( { choice_route( "", anywhere, false, "Mine" ) }, { } ) ) )
				return false;

			rig.m_page.refresh( );
			return rig.m_page.broken_count( ) == std::size( broken_cases ) - 1;
		}

		// -- the files --

		// a <map>.viewsnaps.json file and a folder of them, as the trigger sets keep theirs.
		bool test_route_files( ) {
			std::vector< snap_route_t > routes = srconfigs_routes( );
			std::vector< snap_route_t > back;
			if( !( parse_route_file( route_file_text( routes, "credit" ), back ) && back.size( ) == routes.size( ) &&
			       back[ 4 ].m_name == routes[ 4 ].m_name &&
			       back[ 4 ].m_steps.size( ) == routes[ 4 ].m_steps.size( ) ) )
				return false;

			if( !( !parse_route_file( "{ \"version\": " + std::to_string( file_version + 1 ) + ", \"routes\": [ ] }",
			                          back ) &&
			       !parse_route_file( "not json", back ) ) )
				return false;

			// a minisnap kept before the mini kind ("mini" set on a full step) reads as one.
			if( !( parse_route_file( "{ \"version\": 1, \"routes\": [ { \"name\": \"Old\", \"maps\": [ "
			                         "\"sp_a3_jump_intro\" ], \"steps\": [ { \"kind\": \"full\", \"mini\": 2 } ] } ] }",
			                         back ) &&
			       back.size( ) == 1 && back[ 0 ].m_steps[ 0 ].m_kind == snap_kind_t::mini ) )
				return false;

			// one file per map; a map with no routes left loses its file.
			TempFolder        root{ "viewsnaps_files" };
			const std::string folder = root.file( "user" );

			routes = { *find_route( routes, "sp_a1_intro4" ), *find_route( routes, "sp_a3_crazy_box", "easy" ),
			           *find_route( routes, "sp_a3_crazy_box", "hard" ) };
			if( !( write_route_folder( folder, routes ) && read_route_folder( folder, false ).size( ) == 3 ) )
				return false;

			routes.erase( routes.begin( ) );
			if( !( write_route_folder( folder, routes ) && read_route_folder( folder, false ).size( ) == 2 ) )
				return false;

			std::size_t files{ };

			for( const auto& entry : std::filesystem::directory_iterator( std::filesystem::u8path( folder ) ) )
				files += entry.path( ).filename( ).u8string( ).find( ".viewsnaps.json" ) != std::string::npos ? 1 : 0;

			if( !( files == 1 ) )
				return false;

			// a map name that isn't a plain file name is never a path.
			routes[ 0 ].m_places.m_maps = { "../escape" };
			if( !( write_route_folder( folder, routes ) &&
			       !std::filesystem::exists( std::filesystem::u8path( root.file( "escape.viewsnaps.json" ) ) ) ) )
				return false;

			return true;
		}

		// the shipped base set is exactly what tools/viewsnaps_import makes of
		// srconfigs' viewsnap.cfg; run it to regenerate src/features/viewsnaps/base.
		bool test_base_set( ) {
			// the shipped manifest, and the base set made again from srconfigs.
			TempFolder         root{ "viewsnaps_base" };
			const std::string  folder = root.file( "base" );
			upstream::commit_t shipped;
			if( !( upstream::read_manifest( base_folder( ), base_upstream, shipped ) &&
			       shipped.m_commit == "e27e63b48ee462a2efcac97b287f13661dedf105" ) )
				return false;

			if( !( write_base( srconfigs_routes( ), shipped, folder ) ) )
				return false;

			// every shipped file is what was made, and nothing more was made.
			std::size_t     files{ };
			std::error_code error;

			for( const auto& entry :
			     std::filesystem::directory_iterator( std::filesystem::u8path( base_folder( ) ), error ) ) {
				const std::string name = entry.path( ).filename( ).u8string( );
				++files;

				if( read_text( entry.path( ).u8string( ) ) != read_text( folder + "/" + name ) ) {
					std::printf( "    %s differs from what viewsnaps_import makes\n", name.c_str( ) );
					return false;
				}
			}

			std::size_t made{ };

			for( const auto& entry : std::filesystem::directory_iterator( std::filesystem::u8path( folder ), error ) )
				made += entry.is_regular_file( ) ? 1 : 0;

			return files == made && files >= 15 &&
			       read_route_folder( base_folder( ), true ).size( ) == srconfigs_routes( ).size( );
		}

		constexpr test_t tests[]{
		    { "viewsnaps player routes in the config", test_player_routes_text },
		    { "viewsnaps record snap from this view", test_recorder },
		    { "viewsnaps recorder shows two decimals in run mode", test_recorder_readout },
		    { "viewsnaps route picked per map", test_picks },
		    { "viewsnaps route names", test_route_names },
		    { "viewsnaps two new routes", test_two_new_routes },
		    { "viewsnaps a renamed route stays the map's", test_rename },
		    { "viewsnaps a deleted route's pick", test_deleted_pick },
		    { "viewsnaps importing routes", test_route_import },
		    { "viewsnaps a map's route row follows its routes", test_route_row_follows },
		    { "viewsnaps the route row of a map with a dot", test_route_row_dotted },
		    { "viewsnaps route files that can't be read", test_broken_files },
		    { "viewsnaps route files", test_route_files },
		    { "viewsnaps page rows", test_page_rows },
		    { "viewsnaps page route choices", test_page_choices },
		    { "viewsnaps base set matches srconfigs", test_base_set },
		};
	}

	test_table_t viewsnaps_routes_tests( ) noexcept {
		return make_table( tests );
	}
}
