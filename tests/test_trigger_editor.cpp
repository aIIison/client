#include "fake_game/test_client.h"
#include "game_display.h"
#include "hud/share_code.h"
#include "private_member.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "trigger_test_support.h"
#include "triggers/trigger_editor.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		// what the page in Settings shows.
		std::vector< page_row_t > TriggersPage::* g_rows{ };
		std::size_t TriggersPage::* g_row_count{ };
		std::int32_t TriggersPage::* g_yours{ };
		std::int32_t TriggersPage::* g_confirming{ };
	}

	template struct private_member_t< g_rows, &TriggersPage::m_rows >;
	template struct private_member_t< g_row_count, &TriggersPage::m_count >;
	template struct private_member_t< g_yours, &TriggersPage::m_yours >;
	template struct private_member_t< g_confirming, &TriggersPage::m_confirm >;

	namespace {
		// ---- the editor (3.13) ------------------------------------------------------

		bool stands_near( const vector_t& value, const vector_t& expected ) {
			return near_to( value.m_x, expected.m_x ) && near_to( value.m_y, expected.m_y ) &&
			       near_to( value.m_z, expected.m_z );
		}

		// a dropped zone stands on the ground; handles sit on the faces in the zone's turned axes.
		bool drops_and_places_handles( ) {
			const zone_t dropped = zone_at( { 100.0f, 200.0f, 0.0f } );
			if( !( stands_near( dropped.m_center, { 100.0f, 200.0f, 40.0f } ) && stands_near( dropped.m_size, dropped_zone_size ) &&
			       dropped.m_angle == 0.0f && in_zone( dropped, { 100.0f, 200.0f, 1.0f } ) &&
			       in_zone( dropped, { 100.0f, 200.0f, 72.0f } ) ) )
				return false;

			// handles sit on the faces, in the zone's own turned axes.
			const zone_t turned{ { 0.0f, 0.0f, 0.0f }, { 100.0f, 50.0f, 20.0f }, 90.0f };
			if( !( stands_near( handle_point( turned, handle_t::right ), { 0.0f, 50.0f, 0.0f } ) &&
			       stands_near( handle_point( turned, handle_t::front ), { -25.0f, 0.0f, 0.0f } ) &&
			       stands_near( handle_point( turned, handle_t::top ), { 0.0f, 0.0f, 10.0f } ) &&
			       stands_near( handle_point( turned, handle_t::centre ), { 0.0f, 0.0f, 0.0f } ) ) )
				return false;

			return true;
		}

		// dragging faces and the centre.
		bool drags_faces( ) {
			const zone_t turned{ { 0.0f, 0.0f, 0.0f }, { 100.0f, 50.0f, 20.0f }, 90.0f };

			zone_t zone = turned;
			if( !( drag_handle( zone, handle_t::right, { 30.0f, 80.0f, 100.0f }, { 0.0f, 0.0f, -1.0f } ) &&
			       near_to( zone.m_size.m_x, 130.0f ) && stands_near( zone.m_center, { 0.0f, 15.0f, 0.0f } ) &&
			       stands_near( handle_point( zone, handle_t::left ), { 0.0f, -50.0f, 0.0f } ) ) )
				return false;

			// past the opposite face the zone keeps min_zone_size.
			if( !( drag_handle( zone, handle_t::right, { 0.0f, -500.0f, 100.0f }, { 0.0f, 0.0f, -1.0f } ) &&
			       near_to( zone.m_size.m_x, min_zone_size ) &&
			       stands_near( handle_point( zone, handle_t::left ), { 0.0f, -50.0f, 0.0f } ) ) )
				return false;

			// a ray along the axis can't say where the face goes.
			if( drag_handle( zone, handle_t::top, { 0.0f, 0.0f, 100.0f }, { 0.0f, 0.0f, -1.0f } ) )
				return false;

			// the top face goes up; the centre slides across the floor plane.
			zone = turned;
			if( !( drag_handle( zone, handle_t::top, { 50.0f, 0.0f, 40.0f }, { -1.0f, 0.0f, 0.0f } ) &&
			       near_to( zone.m_size.m_z, 50.0f ) && near_to( zone.m_center.m_z, 15.0f ) ) )
				return false;

			if( !( drag_handle( zone, handle_t::centre, { 300.0f, 300.0f, 115.0f }, { 0.0f, 0.0f, -1.0f } ) &&
			       stands_near( zone.m_center, { 300.0f, 300.0f, 15.0f } ) &&
			       !drag_handle( zone, handle_t::centre, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } ) ) )
				return false;

			return true;
		}

		// on screen: the handle nearest the click, within the radius.
		bool picks_on_screen( ) {
			const game_view_t view{ camera( ), 1280.0f, 720.0f };
			const zone_t      ahead{ { 110.0f, 20.0f, 30.0f }, { 40.0f, 40.0f, 40.0f }, 0.0f };
			float             x{ };
			float             y{ };
			if( !( world_to_screen( view.m_matrix, handle_point( ahead, handle_t::top ), 1280, 720, x, y ) &&
			       pick_handle( ahead, view, x + 3.0f, y, 16.0f ) == handle_t::top &&
			       pick_handle( ahead, view, 640.0f, 360.0f, 16.0f ) == handle_t::centre &&
			       pick_handle( ahead, view, 10.0f, 10.0f, 16.0f ) == handle_t::count ) )
				return false;

			return true;
		}

		// the editor keeps zones of zone rules only, and angles in [0, 360).
		bool edits_zone_rules( ) {
			Editor editor;
			editor.begin( "sp_test", nullptr, set_origin_t::none );

			// add, replace and turn a zone.
			if( !( editor.add_zone( { 0.0f, 0.0f, 0.0f } ) && editor.set_zone( 0, zone_at( { 10.0f, 0.0f, 0.0f } ) ) &&
			       near_to( editor.set( ).m_rules[ 0 ].m_zone.m_center.m_x, 10.0f ) &&
			       editor.rotate_zone( 0, -rotate_step ) && near_to( editor.set( ).m_rules[ 0 ].m_zone.m_angle, 345.0f ) &&
			       editor.rotate_zone( 0, 30.0f ) && near_to( editor.set( ).m_rules[ 0 ].m_zone.m_angle, 15.0f ) &&
			       !editor.set_zone( 0, { { }, { 0.0f, 1.0f, 1.0f }, 0.0f } ) ) )
				return false;

			// a load rule has no zone to edit.
			rule_t load;
			load.m_name = "Start";
			trigger_set_t with_load;
			with_load.m_name = "Test";
			with_load.m_maps = { "sp_test" };
			with_load.m_rules.push_back( load );
			editor.begin( "sp_test", &with_load, set_origin_t::base );
			if( !( !editor.set_zone( 0, zone_at( { 1.0f, 0.0f, 0.0f } ) ) && !editor.rotate_zone( 0, 15.0f ) &&
			       !editor.dirty( ) && editor.selected_zone( ) == nullptr ) )
				return false;

			return true;
		}

		// dropping, moving, resizing (dragging faces) and turning zones.
		bool test_editor_zones( ) {
			return drops_and_places_handles( ) && drags_faces( ) && picks_on_screen( ) && edits_zone_rules( );
		}

		logged_input_t input_of( const char* target, const char* class_name, const char* input,
		                         const char* parameter = "" ) {
			logged_input_t logged{ };
			copy_text( logged.m_target_name, target );
			copy_text( logged.m_class_name, class_name );
			copy_text( logged.m_input_name, input );
			copy_text( logged.m_parameter, parameter );

			return logged;
		}

		// the log keeps the newest distinct inputs; a repeat moves to the front.
		bool logs_inputs( ) {
			InputLog log;
			log.add( { "door", "prop_door", "Open", "", 1 } );
			log.add( { "", "logic_auto", "OnMapSpawn", "", 2 } );
			log.add( { "door", "prop_door", "Open", "", 3 } );
			if( !( log.count( ) == 2 && std::strcmp( log.newest( 0 ).m_target_name, "door" ) == 0 &&
			       log.newest( 0 ).m_tick == 3 && std::strcmp( log.newest( 1 ).m_class_name, "logic_auto" ) == 0 ) )
				return false;

			// full, the oldest go.
			for( std::int32_t tick = 0; tick < 40; ++tick ) {
				const std::string name = "relay_" + std::to_string( tick );
				log.add( { name.c_str( ), "logic_relay", "Trigger", "", tick } );
			}

			if( !( log.count( ) == InputLog::capacity &&
			       std::strcmp( log.newest( 0 ).m_target_name, "relay_39" ) == 0 &&
			       std::strcmp( log.newest( InputLog::capacity - 1 ).m_target_name, "relay_8" ) == 0 ) )
				return false;

			return true;
		}

		// rules from inputs and zones, with their names.
		bool adds_rules( Editor& editor ) {
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( !( editor.editing( ) && editor.set( ).m_name == "sp_test" && editor.set( ).m_maps.size( ) == 1 &&
			       editor.selected( ) == -1 ) )
				return false;

			if( !( editor.add_input( input_of( "door", "prop_door", "Open" ) ) &&
			       editor.add_input( input_of( "", "logic_auto", "OnMapSpawn" ) ) &&
			       editor.add_input( input_of( "door", "prop_door", "Open", "1" ) ) &&
			       !editor.add_input( input_of( "door", "prop_door", "" ) ) ) )
				return false;

			const std::vector< rule_t >& rules = editor.set( ).m_rules;
			if( !( rules.size( ) == 3 && rules[ 0 ].m_name == "door Open" && rules[ 0 ].m_target_name == "door" &&
			       rules[ 0 ].m_class_name.empty( ) && !rules[ 0 ].m_has_parameter &&
			       rules[ 1 ].m_name == "logic_auto OnMapSpawn" && rules[ 1 ].m_class_name == "logic_auto" &&
			       rules[ 2 ].m_name == "door Open 2" && rules[ 2 ].m_has_parameter && rules[ 2 ].m_parameter == "1" &&
			       editor.selected( ) == 2 && editor.dirty( ) ) )
				return false;

			// zones are named after the first free split number.
			if( !( editor.add_zone( { 0.0f, 0.0f, 0.0f } ) && editor.add_zone( { 0.0f, 0.0f, 0.0f } ) &&
			       rules[ 3 ].m_name == "Split 1" && rules[ 4 ].m_name == "Split 2" ) )
				return false;

			return true;
		}

		// renaming, reordering and actions.
		bool renames_and_reorders( Editor& editor ) {
			const std::vector< rule_t >& rules = editor.set( ).m_rules;

			editor.add_zone( { 0.0f, 0.0f, 0.0f } );
			const_cast< trigger_set_t& >( editor.set( ) ).m_rules[ 5 ].m_after = "door Open";
			if( !( !editor.rename( 0, "Split 1" ) && !editor.rename( 0, "" ) && editor.rename( 0, "Door" ) &&
			       rules[ 0 ].m_name == "Door" && rules[ 5 ].m_after == "Door" ) )
				return false;

			// reordering moves the rule and keeps it selected.
			if( !( editor.reorder( 5, -5 ) && rules[ 0 ].m_name == "Split 3" && rules[ 1 ].m_name == "Door" &&
			       editor.selected( ) == 0 && !editor.reorder( 0, -1 ) && !editor.reorder( 0, 6 ) &&
			       editor.reorder( 0, 1 ) && rules[ 1 ].m_name == "Split 3" ) )
				return false;

			// start, split or stop.
			if( !( editor.set_action( 0, action_t::start ) && rules[ 0 ].m_action == action_t::start &&
			       editor.set_action( 5, action_t::stop ) && !editor.set_action( 9, action_t::stop ) ) )
				return false;

			return true;
		}

		// removing, and crouch fly splits.
		bool removes_rules( Editor& editor ) {
			const std::vector< rule_t >& rules = editor.set( ).m_rules;

			if( !( editor.remove( 0 ) && rules[ 0 ].m_name == "Split 3" && rules[ 0 ].m_after.empty( ) &&
			       rules.size( ) == 5 && editor.select( 4 ) && editor.remove( 4 ) && editor.selected( ) == 3 &&
			       !editor.remove( 9 ) ) )
				return false;

			// a crouch fly split takes the first free number too.
			const std::size_t before = rules.size( );
			if( !( editor.add_crouch_fly( ) && editor.add_crouch_fly( ) && rules.size( ) == before + 2 &&
			       rules[ before ].m_name == "Crouch fly 1" && rules[ before + 1 ].m_name == "Crouch fly 2" &&
			       rules[ before ].m_kind == rule_kind_t::crouch_fly && rules[ before ].m_action == action_t::split &&
			       rules[ before ].m_player == 0 && rules[ before ].m_after.empty( ) && editor.remove( before ) &&
			       editor.remove( before ) && rules.size( ) == before ) )
				return false;

			return true;
		}

		// a full set takes no more.
		bool fills_up( ) {
			Editor full;
			full.begin( "sp_test", nullptr, set_origin_t::none );

			for( std::size_t index = 0; index < Matcher::max_rules; ++index )
				full.add_zone( { 0.0f, 0.0f, 0.0f } );

			if( !( full.set( ).m_rules.size( ) == Matcher::max_rules && !full.add_zone( { } ) &&
			       !full.add_crouch_fly( ) && !full.add_input( input_of( "a", "b", "c" ) ) ) )
				return false;

			return true;
		}

		// picking inputs, renaming, reordering, actions and removing.
		bool test_editor_rules( ) {
			Editor editor;

			if( !( logs_inputs( ) && adds_rules( editor ) && renames_and_reorders( editor ) &&
			       removes_rules( editor ) && fills_up( ) ) )
				return false;

			editor.end( );
			return !editor.editing( ) && editor.set( ).m_rules.empty( );
		}

		// an edit of the base set saved as the user's file: what loads is what was edited.
		bool saves_edits( const std::string& folder, const trigger_set_t& loaded, const std::string& base_before ) {
			std::string     error;
			std::error_code error_code;

			Editor editor;
			editor.begin( "mp_coop_doors", &loaded, set_origin_t::base );
			const std::size_t added = loaded.m_rules.size( );
			if( !( editor.add_zone( { 10.0f, 20.0f, 30.0f } ) && editor.rotate_zone( added, 45.0f ) &&
			       editor.rename( added, "Ledge" ) && editor.reorder( added, -1 ) ) )
				return false;

			// the user folder doesn't exist yet: saving makes it.
			if( !( editor.save( folder.c_str( ), error ) && editor.origin( ) == set_origin_t::user &&
			       !editor.dirty( ) ) )
				return false;

			const std::string user_text = read_text( user_path( folder.c_str( ), "mp_coop_doors" ) );
			if( !( user_text == write_set( editor.set( ) ) &&
			       read_text( base_path( folder.c_str( ), "mp_coop_doors" ) ) == base_before ) )
				return false;

			// the round trip: what loads is what was edited, and the user file wins.
			trigger_set_t reloaded;
			if( !( load_for_map( folder.c_str( ), "mp_coop_doors", reloaded, error ) &&
			       write_set( reloaded ) == user_text && reloaded.m_rules.size( ) == added + 1 ) )
				return false;

			if( !( reloaded.m_rules[ added - 1 ].m_name == "Ledge" &&
			       reloaded.m_rules[ added - 1 ].m_kind == rule_kind_t::zone &&
			       near_to( reloaded.m_rules[ added - 1 ].m_zone.m_angle, 45.0f ) &&
			       stands_near( reloaded.m_rules[ added - 1 ].m_zone.m_center, { 10.0f, 20.0f, 70.0f } ) ) )
				return false;

			return true;
		}

		// a set validate refuses isn't written.
		bool refuses_invalid( const std::string& folder ) {
			std::string     error;
			std::error_code error_code;

			Editor empty;
			empty.begin( "sp_empty", nullptr, set_origin_t::none );
			if( !( !empty.save( folder.c_str( ), error ) && !error.empty( ) &&
			       !fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_empty" ) ), error_code ) ) )
				return false;

			return true;
		}

		// test at once: the matcher reads the saved set and the next attempt splits on the new zone.
		bool plays_saved_set( const std::string& folder ) {
			std::string error;

			// a new set with a start and a zone, saved.
			Editor fresh;
			fresh.begin( "sp_fresh", nullptr, set_origin_t::none );
			rule_t start;
			start.m_name   = "Start";
			start.m_action = action_t::force_start;
			const_cast< trigger_set_t& >( fresh.set( ) ).m_rules.push_back( start );
			if( !( fresh.add_zone( { 500.0f, 0.0f, 0.0f } ) && fresh.save( folder.c_str( ), error ) ) )
				return false;

			// load it into a matcher.
			trigger_set_t saved;
			recorder_t    recorder;
			Events        events;
			Matcher       matcher;
			if( !( load_for_map( folder.c_str( ), "sp_fresh", saved, error ) &&
			       matcher.install( events, recorder.listener( ) ) && matcher.set( saved, false, "cm" ) ) )
				return false;

			// start, then stand in the zone.
			matcher.on_level_start( 1 );
			matcher.on_state( state_at( 2, { 500.0f, 0.0f, 10.0f }, { }, false ) );

			if( recorder.m_log != "start@1 Split 1@2 " )
				std::printf( "  matcher: %s\n", recorder.m_log.c_str( ) );

			return recorder.m_log == "start@1 Split 1@2 ";
		}

		// saving writes the user's file in the format of docs/triggers.md and
		// never the base set; the matcher uses it for the next attempt.
		bool test_editor_save( ) {
			TempFolder        root{ "triggers_editor" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );

			// a base set of the doors, loaded.
			trigger_set_t doors;
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			const std::string base_before = read_text( base_path( folder.c_str( ), "mp_coop_doors" ) );

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) ) )
				return false;

			// edit, refuse and play.
			return saves_edits( folder, loaded, base_before ) && refuses_invalid( folder ) && plays_saved_set( folder );
		}

		// add, rename (two edits, one step), turn, remove: each undone in turn.
		bool undoes_edits( Editor& editor ) {
			// the edits, newest first in the label.
			if( !( editor.add_zone( { 0.0f, 0.0f, 0.0f } ) && editor.add_zone( { 100.0f, 0.0f, 0.0f } ) &&
			       editor.rename( 1, "Ledg" ) && editor.rename( 1, "Ledge" ) && editor.rotate_zone( 1, rotate_step ) &&
			       editor.remove( 0 ) && editor.set( ).m_rules.size( ) == 1 &&
			       editor.undo_label( ) == "Removed Split 1" ) )
				return false;

			// each step back.
			if( !( editor.undo( ) && editor.set( ).m_rules.size( ) == 2 &&
			       editor.set( ).m_rules[ 0 ].m_name == "Split 1" && editor.selected( ) == 1 &&
			       editor.undo_label( ) == "Turned Ledge" && editor.undo( ) &&
			       near_to( editor.set( ).m_rules[ 1 ].m_zone.m_angle, 0.0f ) &&
			       editor.undo_label( ) == "Renamed Split 2" && editor.undo( ) &&
			       editor.set( ).m_rules[ 1 ].m_name == "Split 2" && editor.undo_label( ) == "Added Split 2" ) )
				return false;

			return true;
		}

		// one drag is one step until sealed; the next drag is its own.
		bool undoes_drags( Editor& editor ) {
			zone_t zone = editor.set( ).m_rules[ 1 ].m_zone;

			// a drag of three moves, then another.
			for( int move = 1; move <= 3; ++move ) {
				zone.m_center.m_x += 10.0f;
				if( !( editor.set_zone( 1, zone ) ) )
					return false;
			}

			editor.seal( );
			zone.m_center.m_x += 10.0f;
			if( !( editor.set_zone( 1, zone ) && editor.undo( ) &&
			       near_to( editor.set( ).m_rules[ 1 ].m_zone.m_center.m_x, 130.0f ) && editor.undo( ) &&
			       near_to( editor.set( ).m_rules[ 1 ].m_zone.m_center.m_x, 100.0f ) ) )
				return false;

			return true;
		}

		// reorder and action are steps; an action already set isn't.
		bool undoes_order_and_action( Editor& editor ) {
			if( !( editor.reorder( 1, -1 ) && editor.undo_label( ) == "Moved Split 2 up" &&
			       editor.set_action( 0, action_t::stop ) && editor.undo_label( ) == "Changed Split 2's action" &&
			       editor.set_action( 0, action_t::stop ) && editor.undo( ) &&
			       editor.set( ).m_rules[ 0 ].m_action != action_t::stop && editor.undo( ) &&
			       editor.set( ).m_rules[ 0 ].m_name == "Split 1" ) )
				return false;

			return true;
		}

		// after a save, undo goes back to something the file doesn't hold.
		bool undoes_past_save( Editor& editor, const std::string& folder ) {
			std::string error;

			if( !( editor.save( folder.c_str( ), error ) && !editor.dirty( ) && editor.can_undo( ) && editor.undo( ) &&
			       editor.dirty( ) && editor.set( ).m_rules.size( ) == 1 ) )
				return false;

			return true;
		}

		// undo keeps undo_depth steps; begin and end forget them.
		bool keeps_depth( Editor& editor ) {
			// more steps than are kept.
			for( std::size_t step = 0; step < Editor::undo_depth + 5; ++step ) {
				if( !( editor.rotate_zone( 0, rotate_step ) ) )
					return false;

				editor.seal( );
			}

			std::size_t steps = 0;
			while( editor.undo( ) )
				++steps;

			if( !( steps == Editor::undo_depth ) )
				return false;

			// a new edit has no history.
			editor.add_zone( { 0.0f, 0.0f, 0.0f } );
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( editor.can_undo( ) )
				return false;

			return true;
		}

		// undo: each change is a step, a drag or a typed name one
		// step, and a save makes every step back unsaved.
		bool test_editor_undo( ) {
			TempFolder        root{ "triggers_undo" };
			const std::string folder = root.path( );
			std::string       error;
			Editor            editor;
			editor.begin( "sp_test", nullptr, set_origin_t::none );
			if( !( !editor.can_undo( ) && !editor.undo( ) && editor.undo_label( ).empty( ) ) )
				return false;

			return undoes_edits( editor ) && undoes_drags( editor ) && undoes_order_and_action( editor ) &&
			       undoes_past_save( editor, folder ) && keeps_depth( editor );
		}

		// every set of both folders, and what its row says.
		bool lists_sets( const TempFolder& root ) {
			const std::string folder = root.path( );

			const std::vector< set_entry_t > sets = list_sets( folder.c_str( ) );
			if( !( sets.size( ) == 3 && sets[ 0 ].m_map == "mp_coop_doors" && sets[ 0 ].m_user && sets[ 0 ].m_base &&
			       sets[ 1 ].m_map == "sp_a1_intro1" && !sets[ 1 ].m_user && sets[ 1 ].m_base &&
			       sets[ 2 ].m_map == "sp_mine" && sets[ 2 ].m_user && !sets[ 2 ].m_base &&
			       list_sets( root.file( "nothing" ).c_str( ) ).empty( ) ) )
				return false;

			page_row_t row;
			page_row( sets[ 0 ], 2, "mp_coop_doors", row );
			if( !( row.m_user && row.m_current && std::strcmp( row.m_title, "Doors" ) == 0 &&
			       std::strcmp( row.m_detail, "2 splits. Replaces the community set." ) == 0 ) )
				return false;

			page_row( sets[ 1 ], 1, "mp_coop_doors", row );
			if( !( !row.m_user && !row.m_current && std::strcmp( row.m_detail, "1 split." ) == 0 ) )
				return false;

			// revert reads Delete where there is no community set to go back to.
			if( !( std::strcmp( row.m_revert, "Revert" ) == 0 ) )
				return false;

			page_row( sets[ 2 ], 2, "mp_coop_doors", row );
			return std::strcmp( row.m_detail, "2 splits." ) == 0 && std::strcmp( row.m_revert, "Delete" ) == 0 &&
			       std::strstr( row.m_confirm, "no community set" );
		}

		// Make it yours copies the base set for a map without one of the player's; revert deletes the user file only.
		bool copies_and_reverts( const TempFolder& root ) {
			const std::string folder = root.path( );
			std::error_code   error_code;
			std::string       error;

			const bool copied = make_yours( folder.c_str( ), "sp_a1_intro1", error ) &&
			                    read_text( user_path( folder.c_str( ), "sp_a1_intro1" ) ) ==
			                        read_text( base_path( folder.c_str( ), "sp_a1_intro1" ) );
			if( !( copied && !make_yours( folder.c_str( ), "sp_a1_intro1", error ) &&
			       !make_yours( folder.c_str( ), "sp_mine", error ) &&
			       revert_to_base( folder.c_str( ), "sp_a1_intro1", error ) ) )
				return false;

			// revert deletes the user file only: the base set is active again.
			const std::string base_before = read_text( base_path( folder.c_str( ), "mp_coop_doors" ) );
			trigger_set_t     loaded;
			if( !( revert_to_base( folder.c_str( ), "mp_coop_doors", error ) &&
			       !fs::exists( fs::u8path( user_path( folder.c_str( ), "mp_coop_doors" ) ), error_code ) &&
			       read_text( base_path( folder.c_str( ), "mp_coop_doors" ) ) == base_before &&
			       load_for_map( folder.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 10 &&
			       !revert_to_base( folder.c_str( ), "mp_coop_doors", error ) &&
			       !revert_to_base( folder.c_str( ), "sp_a1_intro1", error ) &&
			       fs::exists( fs::u8path( base_path( folder.c_str( ), "sp_a1_intro1" ) ), error_code ) ) )
				return false;

			return true;
		}

		// the page in Settings lists the same.
		bool page_works( const std::string& folder ) {
			std::error_code error_code;
			TestClient      client;
			client.set_user_data( folder.c_str( ) );
			client.client( ).apply_mode( run_mode_t::practice );
			client.game( ).enter( "sp_mine" );

			TriggersPage&                    page       = client.get< TriggersPage >( );
			const std::vector< page_row_t >& rows       = page.*g_rows;
			const std::size_t&               row_count  = page.*g_row_count;
			const std::int32_t&              yours      = page.*g_yours;
			const std::int32_t&              confirming = page.*g_confirming;

			if( !( client.start_settings( ) && client.start< GameDisplay, TriggerTools, TriggersPage >( ) && row_count == 3 &&
			       rows[ 0 ].m_current && rows[ 0 ].m_user && !page.revert( 1 ) ) )
				return false;

			// the player's own sets come first, then the community's.
			if( !( yours == 1 && !rows[ 1 ].m_user && std::strcmp( rows[ 1 ].m_map, "mp_coop_doors" ) == 0 &&
			       !rows[ 2 ].m_user ) )
				return false;

			// revert asks first; cancel takes the question back, a base set's row never asks.
			if( !( confirming == -1 && !page.ask_revert( 1 ) && page.ask_revert( 0 ) && confirming == 0 &&
			       fs::exists( fs::u8path( user_path( folder.c_str( ), "sp_mine" ) ), error_code ) ) )
				return false;

			page.cancel_revert( );
			if( !( confirming == -1 && page.ask_revert( 0 ) && page.revert( 0 ) && row_count == 2 && confirming == -1 &&
			       !rows[ 0 ].m_user ) )
				return false;

			// a community set made the player's own moves up to theirs.
			if( !( page.make_yours( 1 ) && row_count == 2 && rows[ 0 ].m_user &&
			       std::strcmp( rows[ 0 ].m_map, "sp_a1_intro1" ) == 0 && !page.make_yours( 0 ) &&
			       page.revert( 0 ) ) )
				return false;

			// Edit works on the loaded map's row only; another row says to load it.
			TriggerTools& tools  = client.get< TriggerTools >( );
			const Editor& editor = tools.editor( );
			client.game( ).enter( "mp_coop_doors" );
			client.events( ).dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			page.refresh( );
			if( !( page.edit( 0 ) && editor.editing( ) && editor.map( ) == "mp_coop_doors" ) )
				return false;

			tools.stop( );
			if( !( !page.edit( 1 ) && !editor.editing( ) && page.edit_loaded( ) && editor.editing( ) ) )
				return false;

			// the loaded map comes first in its list.
			client.game( ).enter( "sp_a1_intro1" );
			page.refresh( );

			return yours == 0 && rows[ 0 ].m_current && !rows[ 1 ].m_current &&
			       std::strcmp( rows[ 0 ].m_map, "sp_a1_intro1" ) == 0;
		}

		// the Split triggers page's work: listing, Make it yours and revert.
		bool test_triggers_page( ) {
			TempFolder        root{ "triggers_page" };
			const std::string folder = root.path( );
			std::error_code   error_code;
			fs::create_directories( fs::u8path( root.file( "triggers/base" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "triggers/user" ) ), error_code );

			// two base sets, a user's copy of one and a set of the user's own.
			trigger_set_t doors;
			if( !( import_fixture( "doors.cfg", doors ) ) )
				return false;

			write_file( base_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			write_file( base_path( folder.c_str( ), "sp_a1_intro1" ), write_set( doors ) );
			write_file( root.file( "triggers/base/upstream.json" ),
			            write_upstream( { "a3c5992aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 1 } ) );
			doors.m_rules.resize( 2 );
			write_file( user_path( folder.c_str( ), "mp_coop_doors" ), write_set( doors ) );
			write_file( user_path( folder.c_str( ), "sp_mine" ), write_set( doors ) );

			return lists_sets( root ) && copies_and_reverts( root ) && page_works( folder );
		}

		constexpr test_t tests[]{
		    { "triggers editor zones", test_editor_zones },
		    { "triggers editor rules", test_editor_rules },
		    { "triggers editor save", test_editor_save },
		    { "triggers editor undo", test_editor_undo },
		    { "triggers page", test_triggers_page },
		};
	}

	const add_tests_t add{ tests };
}
