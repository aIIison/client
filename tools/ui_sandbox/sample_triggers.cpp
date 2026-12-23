#include "callback.h"
#include "sample_triggers.h"

#include "files.h"
#include "run/ghost.h"
#include "hud/share_code.h"
#include "text.h"
#include "triggers/triggers.h"
#include "ui_backend.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// a fixed camera standing back from the sample zones, looking along
		// +x, 90 degrees wide, as the engine's world-to-screen matrix gives it.
		view_matrix_t camera( float width, float height ) {
			const float near_plane = 4.0f, far_plane = 4096.0f;
			const float a      = far_plane / ( far_plane - near_plane ),
			            b      = -near_plane * far_plane / ( far_plane - near_plane );
			const float aspect = height > 0.0f ? width / height : 1.0f;
			const float x = -150.0f, y = 0.0f, z = 160.0f;

			return { { { 0, -1, 0, y }, { 0, 0, aspect, -z * aspect }, { a, 0, 0, -x * a + b }, { 1, 0, 0, -x } } };
		}

		triggers::rule_t zone_rule( const char* name, triggers::rule_kind_t kind, const triggers::zone_t& zone ) {
			triggers::rule_t rule;
			rule.m_name = name;
			rule.m_kind = kind;
			rule.m_zone = zone;

			return rule;
		}

		// a base set like the community's, for the sample chamber.
		triggers::trigger_set_t sample_set( const char* map, const char* name ) {
			// limited to challenge mode.
			triggers::trigger_set_t set;
			set.m_name                    = name;
			set.m_maps                    = { map };
			set.m_conditions.m_categories = { "cm" };

			// the start, two zones, two entity rules and the exit.
			triggers::rule_t start;
			start.m_name   = "Start";
			start.m_action = triggers::action_t::force_start;
			set.m_rules.push_back( start );
			set.m_rules.push_back( zone_rule( "Ledge", triggers::rule_kind_t::zone,
			                                  { { 250.0f, -140.0f, 40.0f }, { 64.0f, 64.0f, 80.0f }, 0.0f } ) );
			set.m_rules.push_back( zone_rule( "Wall portal", triggers::rule_kind_t::portal,
			                                  { { 420.0f, 160.0f, 64.0f }, { 128.0f, 2.0f, 128.0f }, 0.0f } ) );
			triggers::rule_t door;
			door.m_name        = "Door";
			door.m_kind        = triggers::rule_kind_t::entity;
			door.m_target_name = "@exit_door";
			door.m_input_name  = "Open";
			set.m_rules.push_back( door );
			// the lift's rule copies the door's.
			door.m_name        = "Lift";
			door.m_target_name = "lift_button";
			door.m_input_name  = "Press";
			set.m_rules.push_back( door );
			set.m_rules.push_back( zone_rule( "Exit", triggers::rule_kind_t::zone,
			                                  { { 560.0f, 0.0f, 40.0f }, { 96.0f, 160.0f, 80.0f }, 30.0f } ) );

			return set;
		}

		void add_entity( map_entities_t& entities, const char* class_name, const char* name, const vector_t& center,
		                 const vector_t& size, std::uint32_t outputs ) {
			map_entity_t entity{ };
			copy_text( entity.m_class_name, class_name );
			copy_text( entity.m_target_name, name );
			entity.m_bounds       = true;
			entity.m_center       = center;
			entity.m_size         = size;
			entity.m_output_count = outputs;
			entities.m_entities.push_back( entity );
		}

		// the level's entities: the exit door's trigger, and another trigger.
		// nothing is named like the set's lift, so its rule says so.
		bool sample_entities( void*, map_entities_t& entities, const char*& reason ) {
			// the exit door's output, then the two triggers.
			entities = { };
			map_output_t open{ };
			copy_text( open.m_target, "@exit_door" );
			copy_text( open.m_input, "Open" );
			entities.m_outputs.push_back( open );
			add_entity( entities, "trigger_once", "exit_trigger", { 700.0f, -220.0f, 40.0f }, { 80.0f, 120.0f, 80.0f },
			            1 );
			add_entity( entities, "trigger_multiple", "music_trigger", { 800.0f, 240.0f, 40.0f },
			            { 96.0f, 96.0f, 80.0f }, 0 );
			reason = "";

			// no entity is missing, so no reason.
			return true;
		}
	}

	SampleTriggers::SampleTriggers( Ui& ui, settings::SettingsScreen& settings ) : m_ui( ui ), m_settings( settings ) {
	}

	SampleTriggers::~SampleTriggers( ) {
		m_tools.remove( );
		m_page.remove( );

		if( m_lines )
			UiBackend::instance( ).set_screen_lines( nullptr );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleTriggers::start( const std::string& screen ) {
		write_sample_sets( );

		// make: a chamber without a set is loaded, so the page offers one.
		copy_text( m_state.m_map, screen == "make" ? "sp_a2_bridge_intro" : "sp_a1_intro3" );
		m_state.m_player.m_position = { 380.0f, -40.0f, 0.0f };
		m_state.m_player.m_known    = true;

		// the page first: every screen but the editor is it.
		triggers::page_sources_t page{ };
		page.m_ui        = &m_ui;
		page.m_events    = &m_events;
		page.m_settings  = &m_settings;
		page.m_user_data = m_folder.c_str( );
		page.m_state     = &m_state;

		if( !m_page.install( page ) )
			return false;

		if( screen == "revert" )
			return ask_sample_revert( );

		if( screen == "page" || screen == "make" || screen.empty( ) )
			return m_page.open( );

		// the editor: practice mode, the chamber loaded, the overlay drawn
		// through the UI's lines with the fixed camera.
		m_draw  = std::make_unique< WorldDraw >( );
		m_lines = std::make_unique< ScreenLines >( );
		UiBackend::instance( ).set_screen_lines( m_lines.get( ) );

		if( screen == "ghosts" ) {
			draw_ghosts( );
			return true;
		}

		if( !start_editor( ) )
			return false;

		feed_inputs( );
		show_editor_state( screen );
		show_share_panel( screen );

		return true;
	}

	// the made-up user data folder: base sets for a few chambers at a commit, and two of the player's own.
	void SampleTriggers::write_sample_sets( ) {
		// a folder of this run's own.
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_triggers_" + std::to_string( stamp ) );
		m_folder = path.u8string( );
		std::filesystem::create_directories( path / "triggers" / "base", error );
		std::filesystem::create_directories( path / "triggers" / "user", error );

		// the community's sets.
		const char* base_maps[][ 2 ]{ { "sp_a1_intro1", "Container Ride" },   { "sp_a1_intro2", "Portal Carousel" },
		                              { "sp_a1_intro3", "Portal Gun" },       { "sp_a1_intro4", "Smooth Jazz" },
		                              { "sp_a2_laser_intro", "Laser Intro" }, { "mp_coop_doors", "Doors" },
		                              { "mp_coop_race_2", "Buttons" } };

		for( const auto& map : base_maps )
			write_file( triggers::base_path( m_folder.c_str( ), map[ 0 ] ),
			            triggers::write_set( sample_set( map[ 0 ], map[ 1 ] ) ) );

		// and the player's own.
		write_file( m_folder + "/triggers/base/" + triggers::upstream_file,
		            triggers::write_upstream( { "a3c59923d2f0b1c4e5f60718293a4b5c6d7e8f90", 1764000000 } ) );
		write_file( triggers::user_path( m_folder.c_str( ), "sp_a1_intro4" ),
		            triggers::write_set( sample_set( "sp_a1_intro4", "Intro 4 (mine)" ) ) );
		write_file( triggers::user_path( m_folder.c_str( ), "sp_my_workshop_map" ),
		            triggers::write_set( sample_set( "sp_my_workshop_map", "Workshop" ) ) );
	}

	// revert: the player's own set for Smooth Jazz asking before it goes.
	bool SampleTriggers::ask_sample_revert( ) {
		if( !m_page.open( ) )
			return false;

		for( std::size_t index = 0; index < m_page.row_count( ); ++index ) {
			if( std::strcmp( m_page.rows( )[ index ].m_map, "sp_a1_intro4" ) == 0 )
				return m_page.ask_revert( index );
		}

		return false;
	}

	// ghosts: a PB, a WR and a board run's ghost side by side, as
	// the figure with its trail and its label, each in its race's tint.
	void SampleTriggers::draw_ghosts( ) {
		const ghost::race_t races[]{ ghost::race_t::local_pb, ghost::race_t::world_record, ghost::race_t::board_run };

		// three ghosts in a row.
		for( std::size_t index = 0; index < 3; ++index ) {
			const float    y = 180.0f - 180.0f * static_cast< float >( index );
			const vector_t feet{ 380.0f, y, 0.0f };
			vector_t       trail[ ghost::trail_points ];

			// the trail behind each.
			for( std::size_t point = 0; point < ghost::trail_points; ++point )
				trail[ point ] = { feet.m_x - 18.0f * static_cast< float >( point + 1 ),
				                   y + 6.0f * static_cast< float >( point + 1 ), 0.0f };

			ghost::draw_trail( *m_draw, feet, trail, ghost::trail_points, 1.0f, races[ index ] );
			ghost::draw_figure( *m_draw, feet, { 0.0f, 20.0f, 0.0f }, false, 1.0f, races[ index ] );
			ghost::draw_label( *m_draw, feet, false, races[ index ] );
		}
	}

	bool SampleTriggers::start_editor( ) {
		triggers::tools_sources_t tools{ };

		// the sandbox's stand-ins for the game, then the editor over them.
		tools.m_events    = &m_events;
		tools.m_ui        = &m_ui;
		tools.m_state     = &m_state;
		tools.m_user_data = m_folder.c_str( );
		tools.m_draw      = m_draw.get( );
		tools.m_view      = member_callback< &SampleTriggers::view >;
		tools.m_mode      = []( void* ) { return run_mode_t::practice; };

		tools.m_map_entities = &sample_entities;
		tools.m_context      = this;

		// install, then switch it on.
		if( !m_tools.install( tools ) )
			return false;

		// draw the zones and follow the map.
		m_tools.set_editor_enabled( true );
		m_tools.set_view_enabled( true );
		m_events.set_available( event_t::entity_input, true );
		m_events.dispatch( map_loaded_event_t{ m_state.m_map } );

		return m_tools.edit( );
	}

	bool SampleTriggers::view( view_matrix_t& matrix, float& width, float& height ) const {
		width  = m_width;
		height = m_height;
		matrix = camera( width, height );

		return true;
	}

	// inputs that fired while playing, oldest first.
	void SampleTriggers::feed_inputs( ) {
		m_events.dispatch( entity_input_event_t{ "", "logic_auto", "OnMapSpawn", "", 10 } );
		m_events.dispatch( entity_input_event_t{ "@arrival_elevator", "func_tracktrain", "StartForward", "", 30 } );
		m_events.dispatch( entity_input_event_t{ "button_1", "prop_floor_button", "PressIn", "", 640 } );
		m_events.dispatch( entity_input_event_t{ "@exit_door", "prop_testchamber_door", "Open", "", 702 } );
		m_events.dispatch( entity_input_event_t{ "exit_relay", "logic_relay", "Trigger", "0.5", 705 } );
		m_tools.drop_zone( );
	}

	// removed: a rule taken out, with Undo to put it back; stop: Stop
	// editing asking about the unsaved zone; left and collapsed: the
	// panel on the left, or folded to its bar; inputs: the inputs' panel.
	// the states that change the open panel.
	void SampleTriggers::show_editor_state( const std::string& screen ) {
		// one of the panel's states.
		if( screen == "removed" )
			m_tools.remove_selected( );

		else if( screen == "stop" )
			m_tools.request_stop( );

		else if( screen == "left" )
			m_tools.set_panel_left( true );

		else if( screen == "collapsed" )
			m_tools.set_collapsed( true );

		else if( screen == "inputs" )
			m_tools.show_inputs( true );
	}

	// share or import: the Share panel exporting, or previewing
	// someone's set for this map with a third zone.
	void SampleTriggers::show_share_panel( const std::string& screen ) {
		// the panel the editor shares and imports through.
		share::SharePanel& panel = m_tools.share_panel( );

		// the panel's two sides.
		if( screen == "share" )
			panel.open( share::panel_mode_t::exporting );

		else if( screen == "import" ) {
			triggers::trigger_set_t theirs = m_tools.editor( ).set( );
			theirs.m_name                  = "Intro 3, fast route";
			theirs.m_rules.push_back( zone_rule( "Upper ledge", triggers::rule_kind_t::zone,
			                                     { { 640.0f, 160.0f, 96.0f }, { 96.0f, 96.0f, 120.0f }, 0.0f } ) );
			panel.open( share::panel_mode_t::importing );
			panel.load(
			    share::encode( share::kind_t::trigger_set, triggers::format_version, triggers::write_set( theirs ) ) );
		}
	}

	void SampleTriggers::tick( std::int32_t width, std::int32_t height, double seconds ) {
		if( !m_draw || !m_lines )
			return;

		m_width  = static_cast< float >( width );
		m_height = static_cast< float >( height );

		// the sandbox has no scene depth: every frame is drawn whole.
		screen_frame_t* frame = m_lines->begin( );
		if( !frame )
			return;

		m_draw->frame( *frame, camera( m_width, m_height ), m_width, m_height, seconds );
		m_lines->publish( frame );
	}
}
