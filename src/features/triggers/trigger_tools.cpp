#include "trigger_tools.h"

#include "find_or_add.h"
#include "run/run_mode.h"
#include "hud/share_code.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::triggers {
	namespace {
		// what the practice-only message calls the tools.
		constexpr const char* editor_tool{ "the trigger editor" };

		// whether a label standing on point covers the screen point x, y: its
		// pill as the UI draws it (world_labels.cpp) when nothing pushes it up,
		// its text's width estimated. depth is the point's.
		bool label_covers( const vector_t& point, const char* text, const view_matrix_t& view, float width,
		                   float height, float x, float y, float& depth ) noexcept {
			float label_x{ };
			float label_y{ };
			if( !world_to_screen( view, point, width, height, label_x, label_y, depth ) )
				return false;

			const float dp   = height / 900.0f;
			const float half = ( 34.0f + 7.0f * static_cast< float >( std::strlen( text ) ) ) * dp / 2.0f;

			return x >= label_x - half && x <= label_x + half && y >= label_y - 32.0f * dp && y <= label_y - 6.0f * dp;
		}

		// a map entity's box as a zone.
		zone_t entity_zone( const map_entity_t& entity ) noexcept {
			return { entity.m_center, entity.m_size, entity.m_yaw };
		}

	}

	TriggerTools::~TriggerTools( ) {
		remove( );
	}

	bool TriggerTools::install( const tools_sources_t& sources ) {
		remove( );

		if( !sources.m_events || !sources.m_state || !sources.m_user_data )
			return false;

		m_sources = sources;
		bool ok   = sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		          sources.m_events->add_listener< level_start_event_t >( &on_level_start, this ) &&
		          sources.m_events->add_listener< level_end_event_t >( &on_level_end, this );

		if( Config* config = sources.m_config ) {
			setting_info_t info{ };
			info.m_name        = every_trigger_setting;
			info.m_owner       = "client";
			info.m_section     = "Triggers";
			info.m_label       = "Show every map trigger";
			info.m_description = "Show triggers also draws every other trigger of the map, in grey, not only the "
			                     "ones your splits are tied to (Practice mode).";
			info.m_type        = setting_type_t::toggle;
			m_every_setting    = find_or_add( *config, info );
			m_every            = m_every_setting != invalid_setting && config->toggle( m_every_setting );
			m_listening        = config->add_listener( &on_setting, this );
			ok                 = ok && m_every_setting != invalid_setting && m_listening;
		}

		if( sources.m_ui )
			ok = ok && bind_panel( );

		m_installed = true;

		if( !ok )
			remove( );

		return ok;
	}

	void TriggerTools::remove( ) {
		if( !m_installed )
			return;

		if( m_logging )
			m_sources.m_events->remove_listener< entity_input_event_t >( &on_entity_input, this );

		m_sources.m_events->remove_listener< map_loaded_event_t >( &on_map_loaded, this );
		m_sources.m_events->remove_listener< level_start_event_t >( &on_level_start, this );
		m_sources.m_events->remove_listener< level_end_event_t >( &on_level_end, this );

		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( &on_setting, this );

		if( m_drawn && m_sources.m_draw )
			m_sources.m_draw->clear( draw_layer_t::triggers );

		if( m_sources.m_draw )
			m_sources.m_draw->set_label_shade( shade_side_t::none, 0.0f );

		m_share.unbind( );

		if( m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_editor.end( );
		m_inputs.clear( );
		forget_entities( );
		m_every_setting = invalid_setting;
		m_listening     = false;
		m_level_running = false;
		m_view_set      = { };
		m_view_loaded   = false;
		m_logging       = false;
		m_drawn         = false;
		m_open          = false;
		m_stop_prompt   = false;
		m_model         = invalid_model;
		m_installed     = false;
	}

	void TriggerTools::set_editor_enabled( bool enabled ) {
		m_editor_enabled.store( enabled, std::memory_order_relaxed );

		if( enabled || !m_editor.editing( ) )
			return;

		const bool dirty = m_editor.dirty( );
		stop( );

		if( dirty )
			say( "The trigger editor was switched off: unsaved trigger edits were dropped." );
	}

	void TriggerTools::set_view_enabled( bool enabled ) {
		if( m_view_enabled.exchange( enabled, std::memory_order_relaxed ) == enabled )
			return;

		load_view( );
		load_entities( );
		redraw( );
	}

	// ---- the session ----------------------------------------------------------------

	bool TriggerTools::allowed( ) {
		if( !m_installed )
			return false;

		if( m_editor_enabled.load( std::memory_order_relaxed ) )
			return true;

		const run_mode_t mode = m_sources.m_mode ? m_sources.m_mode( m_sources.m_context ) : run_mode_t::practice;
		if( !run_mode::require_practice( mode, editor_tool ) )
			say( "The trigger editor is a practice tool: switch to Practice mode to use it." );
		else
			say( "The trigger editor is switched off." );

		return false;
	}

	bool TriggerTools::begin( ) {
		if( m_editor.editing( ) )
			return true;

		if( !allowed( ) )
			return false;

		if( !m_map[ 0 ] ) {
			say( "Load a map to edit its split triggers." );
			return false;
		}

		// the set the matcher would use: the user's file, else the base set.
		trigger_set_t   set;
		std::string     error;
		std::error_code exists_error;

		if( load_for_map( m_sources.m_user_data, m_map, set, error ) ) {
			const bool user = std::filesystem::is_regular_file(
			    std::filesystem::u8path( user_path( m_sources.m_user_data, m_map ) ), exists_error );
			m_editor.begin( m_map, &set, user ? set_origin_t::user : set_origin_t::base );
		}
		else if( error.empty( ) )
			m_editor.begin( m_map, nullptr, set_origin_t::none );
		else {
			// a broken file is shown rather than replaced by an empty set.
			say( ( "Your set for this map can't be read; fix it or revert it on the Triggers page: " + error )
			         .c_str( ) );

			return false;
		}

		// the map's own triggers, when the level runs already: read again, as
		// one can have removed itself since the level started.
		load_entities( );

		// the inputs that fire from now on can become splits.
		if( !m_logging )
			m_logging = m_sources.m_events->add_listener< entity_input_event_t >( &on_entity_input, this );

		m_message[ 0 ] = '\0';
		redraw( );
		publish( );

		return true;
	}

	bool TriggerTools::edit( ) {
		const bool editing = m_editor.editing( );

		if( !begin( ) )
			return false;

		if( editing ) {
			load_entities( );
			redraw( );
		}

		return open( );
	}

	void TriggerTools::stop( ) {
		m_stop_prompt = false;
		m_share.close( );

		if( m_logging )
			m_sources.m_events->remove_listener< entity_input_event_t >( &on_entity_input, this );

		m_logging = false;
		m_drag    = handle_t::count;
		m_editor.end( );
		close( );
		redraw( );
		publish( );
	}

	bool TriggerTools::request_stop( ) {
		if( !m_editor.dirty( ) ) {
			stop( );
			return true;
		}

		// the prompt takes the place of the panel's buttons.
		m_share.close( );
		m_stop_prompt = true;

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "stop_prompt" );

		return false;
	}

	void TriggerTools::answer_stop( stop_answer_t answer ) {
		if( !m_stop_prompt )
			return;

		m_stop_prompt = false;

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "stop_prompt" );

		// a save that fails says why and keeps the edit.
		if( answer == stop_answer_t::save && save( ) ) {
			stop( );

			if( m_model != invalid_model )
				m_sources.m_ui->toast( "Trigger set saved; the next attempt uses it.", toast_t::info );
		}
		else if( answer == stop_answer_t::discard )
			stop( );
	}

	bool TriggerTools::undo( ) {
		if( !m_editor.editing( ) || m_share.showing( ) || !m_editor.can_undo( ) )
			return false;

		// "Removed Split 2" reads "Undone: removed Split 2."
		std::string label = m_editor.undo_label( );
		if( !label.empty( ) && label[ 0 ] >= 'A' && label[ 0 ] <= 'Z' )
			label[ 0 ] = static_cast< char >( label[ 0 ] - 'A' + 'a' );

		m_editor.undo( );
		m_drag    = handle_t::count;
		m_clicked = -1;
		say( ( "Undone: " + label + "." ).c_str( ) );
		redraw( );
		publish( );

		return true;
	}

	bool TriggerTools::drop_zone( ) {
		if( !begin( ) )
			return false;

		if( !m_editor.add_zone( m_sources.m_state->m_player.m_position ) ) {
			say( "The set is full; remove a rule first." );
			return false;
		}

		show_added( " where you stand" );
		return true;
	}

	bool TriggerTools::add_crouch_fly( ) {
		if( !begin( ) )
			return false;

		if( !m_editor.add_crouch_fly( ) ) {
			say( "The set is full; remove a rule first." );
			return false;
		}

		show_added( "" );
		return true;
	}

	void TriggerTools::show_added( const char* where ) {
		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "Added %s%s. Save to use it.",
		               m_editor.set( ).m_rules.back( ).m_name.c_str( ), where );
		say( text );
		redraw( );
		publish( );
	}

	bool TriggerTools::rename( const char* name ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.rename( static_cast< std::size_t >( selected ), name ) )
			return false;

		// the name field keeps what is typed; the list and the label follow.
		redraw( );
		publish( );

		return true;
	}

	bool TriggerTools::set_action( action_t action ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.set_action( static_cast< std::size_t >( selected ), action ) )
			return false;

		publish( );
		return true;
	}

	bool TriggerTools::rotate( float degrees ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.rotate_zone( static_cast< std::size_t >( selected ), degrees ) )
			return false;

		redraw( );
		publish_selection( );

		return true;
	}

	bool TriggerTools::reorder( std::int32_t by ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.reorder( static_cast< std::size_t >( selected ), by ) )
			return false;

		redraw( );
		publish( );

		return true;
	}

	bool TriggerTools::remove_selected( ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || static_cast< std::size_t >( selected ) >= m_editor.set( ).m_rules.size( ) )
			return false;

		const std::string name = m_editor.set( ).m_rules[ static_cast< std::size_t >( selected ) ].m_name;

		if( !m_editor.remove( static_cast< std::size_t >( selected ) ) )
			return false;

		say( ( "Removed " + name + ". Undo or Ctrl+Z puts it back." ).c_str( ) );
		redraw( );
		publish( );

		return true;
	}

	bool TriggerTools::inputs_available( const char*& reason ) const noexcept {
		reason = "";

		if( m_sources.m_events && m_sources.m_events->available( event_t::entity_input ) )
			return true;

		// docs/re/coop.md: entity inputs run only in the host's server.dll.
		if( m_sources.m_state && m_sources.m_state->m_coop_role == coop_role_t::guest )
			reason = "As a coop guest, entity inputs run only on the host's server, so they can't be picked here. "
			         "Zones still work.";
		else
			reason = "Entity inputs can't be seen in this game session. Zones still work.";

		return false;
	}

	bool TriggerTools::pick_input( std::size_t index ) {
		const char* reason{ };
		if( !inputs_available( reason ) ) {
			say( reason );
			return false;
		}

		if( !m_editor.editing( ) || index >= m_inputs.count( ) || !m_editor.add_input( m_inputs.newest( index ) ) ) {
			say( "That input can't become a split (the set may be full)." );
			return false;
		}

		show_added( "" );
		return true;
	}

	bool TriggerTools::save( ) {
		std::string error;

		if( !m_editor.editing( ) || !m_editor.save( m_sources.m_user_data, error ) ) {
			say( error.empty( ) ? "Nothing is being edited." : ( "Not saved: " + error ).c_str( ) );
			return false;
		}

		// test at once: the matcher and the view read the saved file again.
		if( m_sources.m_reload )
			m_sources.m_reload( m_sources.m_context );

		load_view( );
		say( "Saved to your own set; the next attempt uses it." );
		publish( );

		return true;
	}

	// ---- the mouse in the world ---------------------------------------------------------

	void TriggerTools::press( float x, float y ) {
		m_drag = handle_t::count;

		// the zones hold still while the Share panel shows.
		if( m_share.showing( ) )
			return;

		view_matrix_t view{ };
		float         width{ };

		float height{ };
		if( !m_editor.editing( ) || !m_sources.m_view || !m_sources.m_view( m_sources.m_context, view, width, height ) )
			return;

		// a handle of the selected zone first, else what is there is selected.
		if( const zone_t* zone = m_editor.selected_zone( ) )
			m_drag = pick_handle( *zone, view, width, height, x, y, handle_pick_radius );

		if( m_drag != handle_t::count )
			return;

		m_editor.seal( );
		quiet( );
		select_at( view, width, height, x, y );

		// on the zone's centre, the same press moves it.
		const zone_t* zone = m_editor.selected_zone( );
		if( zone && pick_handle( *zone, view, width, height, x, y, handle_pick_radius ) == handle_t::centre )
			m_drag = handle_t::centre;

		redraw( );
		publish( );
	}

	void TriggerTools::select_at( const view_matrix_t& view, float width, float height, float x, float y ) {
		vector_t     origin{ };
		vector_t     direction{ };
		const bool   ray = screen_ray( view, x, y, width, height, origin, direction );
		std::int32_t rule{ -1 };
		std::int32_t clicked{ -1 };
		float        nearest{ 1e9f };
		bool         on_label{ };

		// labels are drawn over the boxes, so one there wins; then the nearer.
		const auto consider = [ & ]( const zone_t& box, const char* label, std::int32_t its_rule,
		                             std::int32_t entity ) {
			const vector_t top{ box.m_center.m_x, box.m_center.m_y, box.m_center.m_z + box.m_size.m_z / 2.0f };
			float          distance{ -1.0f };

			const bool labelled = label && label_covers( top, label, view, width, height, x, y, distance );
			if( !labelled )
				distance = ray ? zone_distance( box, origin, direction ) : -1.0f;

			if( distance < 0.0f || ( on_label && !labelled ) || ( on_label == labelled && distance >= nearest ) )
				return;

			on_label = labelled;
			nearest  = distance;
			rule     = its_rule;
			clicked  = entity;
		};

		const trigger_set_t& set = m_editor.set( );
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t& candidate = set.m_rules[ index ];
			if( has_zone( candidate.m_kind ) )
				consider( candidate.m_zone, candidate.m_name.c_str( ), static_cast< std::int32_t >( index ), -1 );
		}

		for( const map_pick_t& pick : m_picks ) {
			const bool tied = pick.m_rule >= 0 && static_cast< std::size_t >( pick.m_rule ) < set.m_rules.size( );

			if( pick.m_entity < m_entities.m_entities.size( ) )
				consider( entity_zone( m_entities.m_entities[ pick.m_entity ] ),
				          tied ? set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ].m_name.c_str( ) : nullptr,
				          tied ? pick.m_rule : -1, tied ? -1 : static_cast< std::int32_t >( pick.m_entity ) );
		}

		m_editor.select( rule );
		m_clicked = clicked;
	}

	void TriggerTools::drag( float x, float y ) {
		const zone_t* current = m_editor.selected_zone( );
		view_matrix_t view{ };
		float         width{ };
		float         height{ };

		if( m_drag == handle_t::count || !current || !m_sources.m_view ||
		    !m_sources.m_view( m_sources.m_context, view, width, height ) )
			return;

		vector_t origin{ };
		vector_t direction{ };
		zone_t   zone = *current;

		if( !screen_ray( view, x, y, width, height, origin, direction ) ||
		    !drag_handle( zone, m_drag, origin, direction ) )
			return;

		m_editor.set_zone( static_cast< std::size_t >( m_editor.selected( ) ), zone );
		redraw( );
		publish_selection( );
	}

	// a drag ends: the next one is an undo step of its own.
	void TriggerTools::release( ) noexcept {
		m_drag = handle_t::count;
		m_editor.seal( );
	}

	bool TriggerTools::handle_on_screen( const char* name, float& x, float& y ) const {
		constexpr const char* names[]{ "right", "left", "front", "back", "top", "bottom", "centre" };
		static_assert( sizeof( names ) / sizeof( names[ 0 ] ) == static_cast< std::size_t >( handle_t::count ) );
		const zone_t* zone = m_editor.selected_zone( );
		view_matrix_t view{ };
		float         width{ };

		float height{ };
		if( !zone || !name || !m_sources.m_view || !m_sources.m_view( m_sources.m_context, view, width, height ) )
			return false;

		for( std::size_t index = 0; index < static_cast< std::size_t >( handle_t::count ); ++index ) {
			if( std::strcmp( name, names[ index ] ) == 0 )
				return world_to_screen( view, handle_point( *zone, static_cast< handle_t >( index ) ), width, height, x,
				                        y );
		}

		return false;
	}

	// ---- the overlay ----------------------------------------------------

	void TriggerTools::refresh_view( ) {
		load_view( );
		redraw( );
	}

	void TriggerTools::load_view( ) {
		m_view_set    = { };
		m_view_loaded = false;

		if( !m_view_enabled.load( std::memory_order_relaxed ) || !m_map[ 0 ] )
			return;

		std::string error;
		m_view_loaded = load_for_map( m_sources.m_user_data, m_map, m_view_set, error );
	}

	void TriggerTools::load_entities( ) {
		if( !m_sources.m_map_entities || ( !m_view_enabled.load( std::memory_order_relaxed ) && !m_editor.editing( ) ) )
			return;

		const char* reason{ "" };
		m_clicked         = -1;
		m_entities_read   = m_sources.m_map_entities( m_sources.m_context, m_entities, reason );
		m_entities_reason = reason ? reason : "";

		// the level can start before the server ran its first frame: read
		// again once it has. until then a frame listener checks one flag.
		const bool server_runs = !m_sources.m_state || m_sources.m_state->m_server_visible;
		if( !m_entities_read && m_level_running && !server_runs && !m_waiting )
			m_waiting = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void TriggerTools::stop_waiting( ) {
		if( m_waiting )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );

		m_waiting = false;
	}

	void TriggerTools::forget_entities( ) {
		stop_waiting( );
		m_entities.m_entities.clear( );
		m_entities.m_outputs.clear( );
		m_picks.clear( );
		m_clicked         = -1;
		m_entities_read   = false;
		m_entities_reason = "";
	}

	void TriggerTools::redraw( ) {
		WorldDraw* draw = m_sources.m_draw;
		if( !draw )
			return;

		// every map trigger shows on a map without a set too.
		const bool editing = m_editor.editing( );
		const bool viewing = m_view_enabled.load( std::memory_order_relaxed ) &&
		                     ( m_view_loaded || ( m_every && m_entities_read ) );

		// off: the overlay is cleared once and then left alone.
		if( !editing && !viewing ) {
			if( m_drawn )
				draw->clear( draw_layer_t::triggers );

			m_drawn = false;
			return;
		}

		// the zones first, then the map triggers the rules are tied to, then
		// the rest: a full overlay leaves out the least useful.
		draw->clear( draw_layer_t::triggers );
		const trigger_set_t& set      = editing ? m_editor.set( ) : m_view_set;
		const std::int32_t   selected = editing ? m_editor.selected( ) : -1;
		draw_set( *draw, set, selected, editing );
		m_picks.clear( );

		if( m_entities_read ) {
			pick_map_triggers( set, m_entities, m_every, m_picks );
			draw_map_triggers( *draw, set, m_entities, m_picks, selected );
		}

		m_drawn = true;
	}

	// ---- events and keys ------------------------------------------------------------

	void TriggerTools::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto&       tools = *static_cast< TriggerTools* >( context );
		const char* map   = event.m_map ? event.m_map : "";
		const bool  same  = std::strcmp( map, tools.m_map ) == 0;
		copy_text( tools.m_map, map );

		// a restart keeps the edit; another map ends it.
		if( tools.m_editor.editing( ) && !same ) {
			const bool dirty = tools.m_editor.dirty( );
			tools.stop( );

			if( dirty )
				tools.say( "The map changed: unsaved trigger edits were dropped." );
		}

		if( !same )
			tools.m_inputs.clear( );

		// the entities are read again once the level starts.
		tools.forget_entities( );
		tools.load_view( );
		tools.redraw( );
	}

	void TriggerTools::on_level_start( void* context, const level_start_event_t& ) {
		// the server runs the level now, so its entities can be read (a
		// restart made them anew). nothing is read while the view and the
		// editor are off.
		auto& tools           = *static_cast< TriggerTools* >( context );
		tools.m_level_running = true;

		if( !tools.m_view_enabled.load( std::memory_order_relaxed ) && !tools.m_editor.editing( ) )
			return;

		tools.load_entities( );
		tools.redraw( );
	}

	void TriggerTools::on_frame( void* context, const frame_event_t& event ) {
		// only while a read waits for the server's first frame of the level.
		auto& tools = *static_cast< TriggerTools* >( context );

		if( !event.m_state->m_server_visible )
			return;

		tools.stop_waiting( );
		tools.load_entities( );
		tools.redraw( );
	}

	void TriggerTools::on_setting( void* context, setting_id_t setting ) {
		auto& tools = *static_cast< TriggerTools* >( context );
		if( setting != tools.m_every_setting || !tools.m_sources.m_config )
			return;

		tools.m_every = tools.m_sources.m_config->toggle( setting );

		if( !tools.m_entities_read )
			tools.load_entities( );

		tools.redraw( );
	}

	void TriggerTools::on_level_end( void* context, const level_end_event_t& ) {
		// the overlay's shapes would stay over the menu, the loading screen
		// and the next map until its load: the next map_loaded draws again.
		auto& tools = *static_cast< TriggerTools* >( context );
		if( tools.m_drawn && tools.m_sources.m_draw )
			tools.m_sources.m_draw->clear( draw_layer_t::triggers );

		tools.m_drawn         = false;
		tools.m_level_running = false;
		tools.forget_entities( );
	}

	void TriggerTools::on_entity_input( void* context, const entity_input_event_t& event ) {
		auto& tools = *static_cast< TriggerTools* >( context );
		tools.m_inputs.add( event );

		// the panel follows only while it shows, and the rows with theirs.
		if( tools.m_model == invalid_model || !tools.m_sources.m_ui->showing( screen_id ) )
			return;

		tools.publish_inputs( );
		tools.m_sources.m_ui->dirty( tools.m_model, "input_total" );

		if( tools.m_inputs_open )
			tools.m_sources.m_ui->dirty( tools.m_model, "inputs" );
	}
}
