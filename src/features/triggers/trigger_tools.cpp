#include "trigger_tools.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "find_or_add.h"
#include "game_display.h"
#include "menus/game_menu.h"
#include "report.h"
#include "run/run_mode.h"
#include "split_triggers.h"
#include "text.h"
#include "triggers_page.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

// the trigger editor and view: the edit's life, the mouse in the world, and what the overlay shows.
namespace p2sr::triggers {
	namespace {
		// what the practice-only message calls the tools.
		constexpr const char* editor_tool{ "the trigger editor" };

		// a label's pill as the UI draws it (world_labels.cpp) when nothing pushes it up, in dp: its width without its
		// text, a letter's on average, and how far above its point it ends and starts.
		constexpr float pill_width{ 34.0f };
		constexpr float letter_width{ 7.0f };
		constexpr float pill_top{ 32.0f };
		constexpr float pill_bottom{ 6.0f };

		// p2sr_trigger view switches the row.
		bool switch_view( void* client, bool on ) {
			return static_cast< Client* >( client )->set_feature( TriggerView::which( ), on ? 1 : 0 );
		}

		// whether a label standing on point covers the screen point x, y. depth is the point's.
		bool label_covers( const vector_t& point, const char* text, const game_view_t& view, float x, float y,
		                   float& depth ) noexcept {
			screen_point_t at{ };
			if( !world_to_screen( view.m_matrix, point, view.m_width, view.m_height, at ) )
				return false;

			depth = at.m_w;

			const float dp    = overlay::dp( view.m_height );
			const float width = ( pill_width + letter_width * static_cast< float >( std::strlen( text ) ) ) * dp;
			const bool  above = y >= at.m_y - pill_top * dp && y <= at.m_y - pill_bottom * dp;

			return above && std::fabs( x - at.m_x ) <= width / 2.0f;
		}

		// finds what is under the pointer, a box at a time.
		struct pointer_t {
			const game_view_t& m_view;
			float              m_x;
			float              m_y;

			// the pointer's ray into the world.
			bool     m_has_ray{ };
			vector_t m_origin{ };
			vector_t m_direction{ };

			// the best so far: its rule, or the map entity no rule is tied to.
			std::int32_t m_rule{ -1 };
			std::int32_t m_entity{ -1 };
			float        m_nearest{ 1e9f };
			bool         m_on_label{ };

			pointer_t( const game_view_t& view, float x, float y ) noexcept : m_view{ view }, m_x{ x }, m_y{ y } {
				m_has_ray = screen_ray( view.m_matrix, x, y, view.m_width, view.m_height, m_origin, m_direction );
			}

			// labels are drawn over the boxes, so one there wins; then the nearer.
			void consider( const zone_t& box, const char* label, std::int32_t rule, std::int32_t entity ) noexcept {
				float      distance{ -1.0f };
				const bool labelled = label && label_covers( handle_point( box, handle_t::top ), label, m_view, m_x,
				                                             m_y, distance );
				if( !labelled )
					distance = m_has_ray ? zone_distance( box, m_origin, m_direction ) : -1.0f;

				// is the pointer on it at all, and is it better than what was found?
				if( distance < 0.0f || ( m_on_label && !labelled ) )
					return;

				if( m_on_label == labelled && distance >= m_nearest )
					return;

				m_on_label = labelled;
				m_nearest  = distance;
				m_rule     = rule;
				m_entity   = entity;
			}
		};
	}

	TriggerTools::TriggerTools( ) : Feature{ "trigger_editor", "make and edit split triggers in-game" } {
		practice_only( );
		goes_in( stage_t::menus );
	}

	TriggerTools::~TriggerTools( ) {
		remove( );
	}

	void TriggerTools::install( ) {
		GameDisplay& display = get< GameDisplay >( );

		tools_sources_t sources{ };
		sources.m_context = &client( );

		// what they follow and where the sets are.
		sources.m_events    = &events( );
		sources.m_config    = &config( );
		sources.m_state     = &client( ).game_state( );
		sources.m_user_data = client( ).user_data( ).c_str( );

		// the panel, and the zones in the world. null: without it.
		sources.m_ui   = display.render( ).installed( ) ? &ui( ) : nullptr;
		sources.m_draw = display.draws_world( ) ? &game( ).world_draw( ) : nullptr;

		// the player's keys, view and map.
		sources.m_binding      = engine_callback< &EngineBridge::key_binding >;
		sources.m_view         = engine_callback< &EngineBridge::view >;
		sources.m_map_entities = engine_callback< &EngineBridge::map_entities >;

		// the mode, the view's row, and a saved set.
		sources.m_mode     = member_callback< &Client::mode >;
		sources.m_set_view = &switch_view;
		sources.m_reload   = component_callback< &SplitTriggers::reload >;

		if( !install( sources ) )
			fail( "its keys, listener or panel were refused" );
	}

	bool TriggerTools::install( const tools_sources_t& sources ) {
		remove( );

		if( !sources.m_events || !sources.m_state || !sources.m_user_data )
			return false;

		m_sources   = sources;
		m_installed = true;

		// follow the maps and their levels.
		Events& events = *sources.m_events;
		bool    ready =
		    events.add_listener< map_loaded_event_t >( member_callback< &TriggerTools::on_map_loaded >, this ) &&
		    events.add_listener< level_start_event_t >( member_callback< &TriggerTools::on_level_start >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &TriggerTools::on_level_end >, this );

		if( sources.m_config )
			ready = add_every_setting( *sources.m_config ) && ready;

		if( sources.m_ui )
			ready = ready && bind_panel( );

		if( !ready )
			remove( );

		return ready;
	}

	bool TriggerTools::add_every_setting( Config& config ) {
		setting_info_t info{ };
		info.m_name        = every_trigger_setting;
		info.m_owner       = "client";
		info.m_section     = "Triggers";
		info.m_label       = "Show every map trigger";
		info.m_description = "Also draws the triggers your splits don't use, in grey.";
		info.m_type        = setting_type_t::toggle;

		m_every_setting = find_or_add( config, info );
		m_every         = m_every_setting != invalid_setting && config.toggle( m_every_setting );
		m_listening     = config.add_listener( member_callback< &TriggerTools::on_setting >, this );

		return m_every_setting != invalid_setting && m_listening;
	}

	void TriggerTools::remove( ) {
		if( !m_installed )
			return;

		// hear nothing any more.
		m_sources.m_events->remove_listeners( this );

		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( member_callback< &TriggerTools::on_setting >, this );

		// draw nothing.
		if( m_drawn && m_sources.m_draw )
			m_sources.m_draw->clear( draw_layer_t::triggers );

		if( m_sources.m_draw )
			m_sources.m_draw->set_label_shade( shade_side_t::none, 0.0f );

		// the panel goes.
		m_share.unbind( );

		if( m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		// forget the edit and the map.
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

	void TriggerTools::set_enabled( bool enabled ) {
		m_editor_enabled.store( enabled, std::memory_order_relaxed );

		// switching it off drops the edit.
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

	TriggerView::TriggerView( ) : Feature{ "trigger_view", "draw triggers and split zones in the world" } {
		row( "Triggers", "Show triggers", "Draws triggers and split zones in the world." );
		off_by_default( );
		practice_only( );
		goes_in( stage_t::menus );
		needs< TriggerTools >( );
	}

	void TriggerView::set_enabled( bool enabled ) {
		get< TriggerTools >( ).set_view_enabled( enabled );
	}

	// the editor draws its set with the view off too.
	void TriggerView::report( Report& report ) const {
		const TriggerTools& tools = get< TriggerTools >( );
		const char*         scope = "none";

		if( on( ) )
			scope = tools.shows_every( ) ? "every_trigger" : "set";

		report.state( "trigger_view", state_word( ) );
		report.value( "scope", scope );
		report.value( "drawn", tools.drawing( ) );
		report.value( "editing", tools.editor( ).editing( ) );
		report.value( "previewing", tools.editor( ).previewing( ) );
	}

	// -- the session --

	bool TriggerTools::view_on( ) const noexcept {
		return m_view_enabled.load( std::memory_order_relaxed );
	}

	bool TriggerTools::allowed( ) {
		if( !m_installed )
			return false;

		if( m_editor_enabled.load( std::memory_order_relaxed ) )
			return true;

		// off in run mode, or switched off by hand?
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
		trigger_set_t set;
		std::string   error;
		const bool    found = load_for_map( m_sources.m_user_data, m_map, set, error );

		// a broken file is shown rather than replaced by an empty set.
		if( !found && !error.empty( ) ) {
			const std::string text =
			    "Your set for this map can't be read; fix it or revert it on the Split triggers page: ";
			say( ( text + error ).c_str( ) );

			return false;
		}

		if( found ) {
			std::error_code exists_error;
			const auto      path = std::filesystem::u8path( user_path( m_sources.m_user_data, m_map ) );
			const bool      user = std::filesystem::is_regular_file( path, exists_error );
			m_editor.begin( m_map, &set, user ? set_origin_t::user : set_origin_t::base );
		}
		else
			m_editor.begin( m_map, nullptr, set_origin_t::none );

		// the map's own triggers, when the level runs already: read again, as
		// one can have removed itself since the level started.
		load_entities( );

		// the inputs that fire from now on can become splits.
		if( !m_logging )
			m_logging = m_sources.m_events->add_listener< entity_input_event_t >(
			    member_callback< &TriggerTools::on_entity_input >, this );

		m_message[ 0 ] = '\0';
		redraw( );
		publish( );

		return true;
	}

	bool TriggerTools::edit( ) {
		// an edit that goes on reads the map's triggers again too.
		const bool editing = m_editor.editing( );

		if( !begin( ) )
			return false;

		if( editing ) {
			load_entities( );
			redraw( );
		}

		return open( );
	}

	bool TriggerTools::open_in_level( ) {
		if( !edit( ) )
			return false;

		// what covers the game goes, the page it may have been opened from too.
		get< menu::GameMenu >( ).close_menus( );
		get< TriggersPage >( ).close( );
		get< menu::GameMenu >( ).resume_game( );

		return true;
	}

	void TriggerTools::open_in_next_level( const char* map ) noexcept {
		copy_text( m_awaited_map, map );
	}

	void TriggerTools::open_awaited( const char* map ) {
		if( !m_awaited_map[ 0 ] )
			return;

		// it waits for one level only.
		const bool arrived = std::strcmp( map, m_awaited_map ) == 0;
		m_awaited_map[ 0 ] = '\0';

		if( arrived )
			open_in_level( );
	}

	void TriggerTools::stop( ) {
		m_stop_prompt = false;
		m_share.close( );

		if( m_logging )
			m_sources.m_events->remove_listener< entity_input_event_t >(
			    member_callback< &TriggerTools::on_entity_input >, this );

		m_logging = false;
		m_drag    = handle_t::count;
		m_editor.end( );
		close( );
		redraw( );
		publish( );
	}

	bool TriggerTools::request_stop( ) {
		// an import that is only previewed goes first: it isn't a change to ask about.
		m_share.close( );

		// nothing unsaved: just stop.
		if( !m_editor.dirty( ) ) {
			stop( );
			return true;
		}

		// the prompt takes the place of the panel's buttons.
		m_stop_prompt = true;
		dirty( "stop_prompt" );

		return false;
	}

	void TriggerTools::answer_stop( stop_answer_t answer ) {
		if( !m_stop_prompt )
			return;

		m_stop_prompt = false;
		dirty( "stop_prompt" );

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
		if( !label.empty( ) )
			label[ 0 ] = lowercase( label[ 0 ] );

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
		// an import that is only previewed is saved by its own button.
		const char* button = m_editor.previewing( ) ? "Import" : "Save";
		char        text[ 128 ];
		std::snprintf( text, sizeof( text ), "Added %s%s. %s to use it.",
		               m_editor.set( ).m_rules.back( ).m_name.c_str( ), where, button );
		say( text );
		redraw( );
		publish( );
	}

	// -- the selected rule --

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
		if( selected < 0 )
			return false;

		const auto        index = static_cast< std::size_t >( selected );
		const std::string name  = m_editor.set( ).m_rules[ index ].m_name;
		m_editor.remove( index );

		// undo takes back an import only as a whole.
		const char* way_back = m_editor.previewing( ) ? "" : " Undo or Ctrl+Z puts it back.";
		say( ( "Removed " + name + "." + way_back ).c_str( ) );
		redraw( );
		publish( );

		return true;
	}

	// -- the inputs that fired, and saving --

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

	// an import that is only previewed isn't the player's set yet: Import saves it.
	bool TriggerTools::save( ) {
		return !m_editor.previewing( ) && save_set( );
	}

	bool TriggerTools::save_set( ) {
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

	// -- the mouse in the world --

	bool TriggerTools::game_view( game_view_t& view ) const {
		return m_sources.m_view && m_sources.m_view( m_sources.m_context, view.m_matrix, view.m_width, view.m_height );
	}

	void TriggerTools::press( float x, float y ) {
		m_drag = handle_t::count;

		// the zones hold still while the Share panel shows.
		if( m_share.showing( ) )
			return;

		game_view_t view{ };
		if( !m_editor.editing( ) || !game_view( view ) )
			return;

		// a handle of the selected zone first, else what is there is selected.
		if( const zone_t* zone = m_editor.selected_zone( ) )
			m_drag = pick_handle( *zone, view, x, y, handle_pick_radius );

		if( m_drag != handle_t::count )
			return;

		m_editor.seal( );
		quiet( );
		select_at( view, x, y );

		// on the zone's centre, the same press moves it.
		const zone_t* zone = m_editor.selected_zone( );
		if( zone && pick_handle( *zone, view, x, y, handle_pick_radius ) ==
		                handle_t::centre )
			m_drag = handle_t::centre;

		redraw( );
		publish( );
	}

	void TriggerTools::select_at( const game_view_t& view, float x, float y ) {
		pointer_t pointer{ view, x, y };

		// the zones, by their rules.
		const trigger_set_t& set = m_editor.set( );
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t& candidate = set.m_rules[ index ];
			if( uses_zone( candidate.m_kind ) )
				pointer.consider( candidate.m_zone, candidate.m_name.c_str( ), static_cast< std::int32_t >( index ),
				                  -1 );
		}

		// then the map's own triggers, by the rule they are tied to, if any.
		for( const map_pick_t& pick : m_picks ) {
			if( pick.m_entity >= m_entities.m_entities.size( ) )
				continue;

			const map_entity_t& entity = m_entities.m_entities[ pick.m_entity ];
			const zone_t        box{ entity.m_center, entity.m_size, entity.m_yaw };
			const bool          tied = pick.m_rule >= 0 && static_cast< std::size_t >( pick.m_rule ) < set.m_rules.size( );

			if( tied ) {
				const rule_t& rule = set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ];
				pointer.consider( box, rule.m_name.c_str( ), pick.m_rule, -1 );
			}
			else
				pointer.consider( box, nullptr, -1, static_cast< std::int32_t >( pick.m_entity ) );
		}

		m_editor.select( pointer.m_rule );
		m_clicked = pointer.m_entity;
	}

	void TriggerTools::drag( float x, float y ) {
		const zone_t* current = m_editor.selected_zone( );
		game_view_t   view{ };
		if( m_drag == handle_t::count || !current || !game_view( view ) )
			return;

		// where the pointer looks.
		vector_t origin{ }, direction{ };
		if( !screen_ray( view.m_matrix, x, y, view.m_width, view.m_height, origin, direction ) )
			return;

		// the handle follows it.
		zone_t zone = *current;
		if( !drag_handle( zone, m_drag, origin, direction ) )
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
		game_view_t   view{ };
		if( !zone || !name || !game_view( view ) )
			return false;

		for( std::size_t index = 0; index < static_cast< std::size_t >( handle_t::count ); ++index ) {
			if( std::strcmp( name, names[ index ] ) != 0 )
				continue;

			const vector_t point = handle_point( *zone, static_cast< handle_t >( index ) );
			return world_to_screen( view.m_matrix, point, view.m_width, view.m_height, x, y );
		}

		return false;
	}

	// -- the overlay --

	void TriggerTools::refresh_view( ) {
		load_view( );
		redraw( );
	}

	void TriggerTools::load_view( ) {
		m_view_set    = { };
		m_view_loaded = false;

		if( !view_on( ) || !m_map[ 0 ] )
			return;

		std::string error;
		m_view_loaded = load_for_map( m_sources.m_user_data, m_map, m_view_set, error );
	}

	void TriggerTools::load_entities( ) {
		if( !m_sources.m_map_entities || ( !view_on( ) && !m_editor.editing( ) ) )
			return;

		const char* reason{ "" };
		m_clicked         = -1;
		m_entities_read   = m_sources.m_map_entities( m_sources.m_context, m_entities, reason );
		m_entities_reason = reason ? reason : "";

		// the level can start before the server ran its first frame: read
		// again once it has. until then a frame listener checks one flag.
		const bool too_early = m_level_running && !m_sources.m_state->m_server_visible;
		if( !m_entities_read && too_early && !m_waiting )
			m_waiting = m_sources.m_events->add_listener< frame_event_t >( member_callback< &TriggerTools::on_frame >,
			                                                               this );
	}

	void TriggerTools::stop_waiting( ) {
		if( m_waiting )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &TriggerTools::on_frame >, this );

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
		const bool viewing = view_on( ) && ( m_view_loaded || ( m_every && m_entities_read ) );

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

	// -- events --

	void TriggerTools::on_map_loaded( const map_loaded_event_t& event ) {
		const char* map  = event.m_map ? event.m_map : "";
		const bool  same = std::strcmp( map, m_map ) == 0;
		copy_text( m_map, map );

		// a restart keeps the edit; another map ends it.
		if( m_editor.editing( ) && !same ) {
			const bool dirty = m_editor.dirty( );
			stop( );

			if( dirty )
				say( "The map changed: unsaved trigger edits were dropped." );
		}

		if( !same )
			m_inputs.clear( );

		// the entities are read again once the level starts.
		forget_entities( );
		load_view( );
		redraw( );
	}

	void TriggerTools::on_level_start( const level_start_event_t& event ) {
		open_awaited( event.m_map );

		m_level_running = true;

		// nothing is read while the view and the editor are off.
		if( !view_on( ) && !m_editor.editing( ) )
			return;

		// the server runs the level now, so its entities can be read (a restart
		// made them anew).
		load_entities( );
		redraw( );
	}

	// only while a read waits for the server's first frame of the level.
	void TriggerTools::on_frame( const frame_event_t& event ) {
		if( !event.m_state->m_server_visible )
			return;

		stop_waiting( );
		load_entities( );
		redraw( );
	}

	void TriggerTools::on_setting( setting_id_t setting ) {
		if( setting != m_every_setting )
			return;

		m_every = m_sources.m_config->toggle( setting );

		if( !m_entities_read )
			load_entities( );

		redraw( );
	}

	// the overlay's shapes would stay over the menu, the loading screen and the
	// next map until its load: the next map_loaded draws again.
	void TriggerTools::on_level_end( const level_end_event_t& ) {
		if( m_drawn && m_sources.m_draw )
			m_sources.m_draw->clear( draw_layer_t::triggers );

		m_drawn         = false;
		m_level_running = false;
		forget_entities( );
	}

	void TriggerTools::on_entity_input( const entity_input_event_t& event ) {
		m_inputs.add( event );

		// the panel follows only while it shows, and the rows with theirs.
		if( m_model == invalid_model || !m_sources.m_ui->showing( screen_id ) )
			return;

		publish_inputs( );
		dirty( "input_total" );

		if( m_inputs_open )
			dirty( "inputs" );
	}
}
