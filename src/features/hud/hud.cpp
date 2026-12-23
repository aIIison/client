#include "hud.h"

#include "cm_maps.h"
#include "hud_elements.h"
#include "text.h"

#include <cstring>
#include <string>

// the HUD as a whole: setting it up, the frame's steps, the layout the mode picks and the editor's
// preview. Each element's own part is in hud_<element>.cpp, the table of them in hud_elements.cpp.
namespace p2sr::hud {
	Hud::~Hud( ) {
		remove( );
	}

	void Hud::push( const char* name ) {
		++m_pushes;
		m_sources.m_ui->dirty( m_model, name );
	}

	bool Hud::install( const hud_sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const bool bound = bind_model( );
		const bool added = add_elements( );

		if( Events* events = sources.m_events ) {
			events->add_listener< frame_event_t >( &on_frame, this );
			events->add_listener< level_start_event_t >( &on_level_start, this );
			events->add_listener< mode_changed_event_t >( &on_mode, this );
		}

		// hidden until a map runs.
		m_visible = false;
		ui.set_hud_visible( false );
		m_first = true;
		return bound && added;
	}

	bool Hud::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model };
		bind_timer( bind );
		bind.value( "player_known", m_reading_known );
		bind_speed( bind );
		bind_attempt( bind );
		bind_status( bind );
		bind.value( "partner_column", m_partner_column );
		bind.value( "partner_orange", m_partner_orange );
		bind.value( "connection_sample", m_connection_sample );
		bind_inputs( bind );
		bind_views( bind );
		bind_readouts( bind );
		bind_performance( bind );
		m_narrow_at = 0.0;
		bind_speed_widths( bind );
		bind_movement( bind );
		bind_connection( bind );
		return bind.m_bound;
	}

	// each element's own options, bound before the registry hands them
	// over: one row, <id>_view, with them by their ids, so a document
	// reads them as view.splits. the common ones (size, opacity,
	// background) are the registry's to apply through the UI.
	void Hud::bind_views( model_binder_t& bind ) {
		for( std::size_t element = 0; element < element_count; ++element ) {
			const hud_element_t& info = built_in[ element ].m_element;
			m_views[ element ]        = default_values( { info.m_options, info.m_option_count } );
			m_view_names[ element ]   = info.m_id + "_view";

			std::array< ui_field_t, max_element_options > fields{ };
			for( std::size_t option = 0; option < info.m_option_count; ++option )
				fields[ option ] = { info.m_options[ option ].m_id, ui_value_t::integer,
				                     ( common_option_count + option ) * sizeof( std::int32_t ), 0 };
			bind.also( m_sources.m_ui->bind_list( m_model, m_view_names[ element ].c_str( ), fields.data( ),
			                                      info.m_option_count, &m_views[ element ], sizeof( option_values_t ),
			                                      &m_view_rows ) );
		}
	}

	// the elements into the registry, in the mode's layout.
	bool Hud::add_elements( ) {
		// the built-in elements' older values move in with one write.
		m_registry.install( *m_sources.m_ui, m_sources.m_config, m_sources.m_user_data );
		m_registry.hold_writes( true );
		m_element_index.fill( static_cast< std::size_t >( -1 ) );
		bool all_added = true;
		for( std::size_t element = 0; element < element_count; ++element ) {
			hud_element_t shown   = built_in[ element ].m_element;
			shown.m_apply         = &on_options;
			shown.m_apply_context = this;
			if( m_registry.add( shown, &built_in[ element ].m_old ) )
				m_element_index[ element ] = m_registry.count( ) - 1;
			else
				all_added = false;
		}

		// held hidden until a frame shows coop.
		m_registry.hold( connection_id, true );
		m_connection_held = true;

		// the mode's layout: the elements added later (the fullgame timer's,
		// mods') take their place in it as they come.
		m_clock  = 0.0;
		m_layout = choose_layout( m_practice_mode ? run_mode_t::practice : run_mode_t::run, m_challenge_mode );
		m_registry.select( m_layout, m_clock, false );
		hold_chamber( );

		m_holds = { };
		if( m_registry.migrating( ) )
			move_inputs_hold( *m_sources.m_config );
		m_registry.hold_writes( false );
		return all_added;
	}

	void Hud::remove( ) {
		stop_performance( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_registry.remove( );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );
		m_model   = invalid_model;
		m_sources = { };
		m_preview = false;
	}

	bool Hud::element_shown( std::size_t element ) const noexcept {
		return m_registry.visible( m_element_index[ element ] );
	}

	const option_values_t* Hud::view( const char* id ) const noexcept {
		for( std::size_t element = 0; id && element < element_count; ++element ) {
			if( built_in[ element ].m_element.m_id == id )
				return &m_views[ element ];
		}

		return nullptr;
	}

	void Hud::on_options( void* context, const char* id, const option_values_t& values ) {
		auto*                  hud   = static_cast< Hud* >( context );
		const option_values_t* found = hud->view( id );
		const std::size_t element = found ? static_cast< std::size_t >( found - hud->m_views.data( ) ) : element_count;
		if( element == element_count || hud->m_model == invalid_model )
			return;

		// the element's own options; pushed only when one changed.
		option_values_t&      view = hud->m_views[ element ];
		const option_values_t before{ view };
		const std::size_t     own = built_in[ element ].m_element.m_option_count;
		for( std::size_t option = common_option_count; option < common_option_count + own; ++option )
			view[ option ] = values[ option ];
		if( before == view )
			return;

		hud->push( hud->m_view_names[ element ].c_str( ) );

		// what the HUD itself works out from them: the timer's decimals and
		// what the HUD itself works out from them.
		if( element == timer_element )
			hud->timer_options_changed( before, view );
		else if( element == speed_element )
			hud->speed_options_changed( before, view );
		else if( element == performance_element )
			hud->refresh_performance( );
		else if( element >= first_readout && element < performance_element )
			hud->readout_options_changed( element - first_readout, before, view );
	}

	void Hud::note_widths( ) {
		m_narrow_at = 0.0;
		for( const readout_t& readout : m_readouts ) {
			for( const readout_axis_t& axis : readout )
				m_narrow_at = next_narrowing( m_narrow_at, axis.m_fit );
		}
		for( const readout_axis_t& value : m_movement.m_jump )
			m_narrow_at = next_narrowing( m_narrow_at, value.m_fit );
		m_narrow_at                   = next_narrowing( m_narrow_at, m_movement.m_sync.m_fit );
		const connection_view_t& link = m_connection.view( );
		for( const readout_axis_t* value : { &link.m_ping, &link.m_loss, &link.m_choke } )
			m_narrow_at = next_narrowing( m_narrow_at, value->m_fit );
		for( const fit_t& fit : m_speed_fits )
			m_narrow_at = next_narrowing( m_narrow_at, fit );
	}

	void Hud::settle_widths( ) {
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			bool narrowed = false;
			for( readout_axis_t& axis : m_readouts[ readout ] )
				narrowed = settle_fit( axis.m_fit, m_clock ) || narrowed;
			if( narrowed )
				push( readout_width_lists[ readout ] );
		}
		bool movement = settle_fit( m_movement.m_sync.m_fit, m_clock );
		for( readout_axis_t& value : m_movement.m_jump )
			movement = settle_fit( value.m_fit, m_clock ) || movement;
		if( movement )
			push( "movement" );
		connection_view_t& link       = m_connection.view( );
		bool               connection = false;
		for( readout_axis_t* value : { &link.m_ping, &link.m_loss, &link.m_choke } )
			connection = settle_fit( value->m_fit, m_clock ) || connection;
		if( connection )
			push( "connection" );
		bool speed = false;
		for( fit_t& fit : m_speed_fits )
			speed = settle_fit( fit, m_clock ) || speed;
		if( speed )
			push( "speed_widths" );
		note_widths( );
	}

	void Hud::pick_layout( ) {
		const layout_id_t layout = choose_layout( m_practice_mode ? run_mode_t::practice : run_mode_t::run,
		                                          m_challenge_mode );
		if( layout != m_layout ) {
			m_layout = layout;
			if( !m_preview )
				m_registry.select( layout, m_clock, m_visible );
		}
		hold_chamber( );
	}

	// practice has one layout for both, so its challenge mode timer and
	// attempts would stand at zero on a map played out of challenge mode.
	void Hud::hold_chamber( ) {
		const bool held = m_practice_mode && !m_challenge_mode && !m_preview;
		for( const std::size_t element : { timer_element, attempt_element } )
			m_registry.hold( built_in[ element ].m_element.m_id.c_str( ), held );
	}

	void Hud::set_preview( bool preview ) {
		if( preview == m_preview || m_model == invalid_model )
			return;

		m_preview = preview;
		hold_chamber( );
		if( preview )
			begin_preview( );
		else
			end_preview( );
		m_sources.m_ui->dirty_all( m_model );
	}

	// what an attempt in progress shows, only where the HUD has nothing;
	// hidden parts too, since the editor can show them.
	void Hud::begin_preview( ) {
		m_preview_chamber = m_chamber[ 0 ] == '\0';
		if( m_preview_chamber )
			copy_text( m_chamber, "Chamber" );
		preview_splits( );
		preview_attempt( );
		preview_readouts( );
		refresh_performance( );
		push_movement( true, true );
		preview_connection( );
		m_sources.m_ui->set_hud_visible( true );
	}

	// back to the real values: everything is worked out again at the next frame.
	void Hud::end_preview( ) {
		if( m_preview_chamber )
			m_chamber[ 0 ] = '\0';
		m_preview_chamber = false;
		clear_preview_splits( );
		m_reset_row_count = 0;
		m_first           = true;
		refresh_attempts( );
		end_connection_preview( );
		// the movement stats' own jumps again, or none: they start afresh when next shown.
		if( m_movement_live )
			push_movement( true, false );
		// the mode's layout again, whichever the editor showed last.
		m_registry.select( m_layout, m_clock, false );
		m_sources.m_ui->set_hud_visible( m_visible );
	}

	void Hud::update( const game_state_t& state, float frame_time ) {
		// hidden by the player while a demo plays: everything shows afresh after.
		if( m_registry.away( ) ) {
			m_first = true;
			return;
		}
		if( m_model == invalid_model )
			return;

		// a layout switch's second half, and a new map's challenge mode flag
		// (set before it loads) picking the layout; the editor's preview too.
		m_clock += frame_time > 0.0f ? frame_time : 0.0f;
		if( m_registry.switching( ) || m_registry.lifting( ) )
			m_registry.tick( m_clock );
		follow_challenge_mode( state );

		// the editor's preview: only the performance overlay goes on, each
		// part of it, since the editor's picker can turn it on at any time.
		if( m_preview ) {
			update_performance( frame_time );
			return;
		}

		if( !show_in_level( state ) )
			return;

		// the performance overlay: nothing at all while it is off; its
		// frames start afresh each time it comes on or the HUD shows again.
		if( element_shown( performance_element ) )
			update_performance( frame_time );
		else
			stop_performance( );

		if( m_sources.m_timer )
			update_timer( );

		// the session's numbers change only when an attempt is counted.
		if( m_sources.m_attempts && m_sources.m_attempts->revision( ) != m_attempts_revision )
			refresh_attempts( );

		// a demo's values are its recording player's, never someone's here.
		const player_state_t player        = !state.m_demo_playback ? state.m_player
		                                     : m_sources.m_demo_player
		                                         ? m_sources.m_demo_player( m_sources.m_demo_player_context )
		                                         : player_state_t{ };
		const bool           known_changed = player.m_known != m_reading_known;
		if( known_changed || m_first ) {
			m_reading_known = player.m_known;
			push( "player_known" );
		}

		update_speed( player.m_velocity, known_changed );
		update_readouts( player );
		update_movement( player, state.m_tick );
		update_connection( state );
		update_inputs( player );

		// the partner's robot: orange (P-body) while this player hosts as blue.
		const bool orange = state.m_coop_role == coop_role_t::host;
		if( orange != m_partner_orange ) {
			m_partner_orange = orange;
			if( m_partner || m_partner_column )
				push( "partner_orange" );
		}

		update_status( state );

		// the widths: when a value's text changed, the next narrowing
		// due; once it is due, the widths held for a shorter text narrow.
		if( m_widths_moved ) {
			m_widths_moved = false;
			note_widths( );
		}
		if( m_narrow_at != 0.0 && m_clock >= m_narrow_at )
			settle_widths( );

		m_first = false;
	}

	// a watched challenge mode demo shows the challenge mode HUD
	// as the live run did. during playback only the watched run says so:
	// the game's challenge mode flag is the player's own session's, and a
	// fullgame run's demo isn't one.
	void Hud::follow_challenge_mode( const game_state_t& state ) {
		const bool watched        = m_sources.m_timer && m_sources.m_timer->watching( );
		const bool challenge_mode = state.m_demo_playback ? watched : state.m_challenge_mode;
		if( challenge_mode == m_challenge_mode )
			return;

		m_challenge_mode = challenge_mode;
		push( "challenge_mode" );
		pick_layout( );
	}

	// hidden in menus, while loading and while switched off: false then, and
	// every element starts afresh when the HUD shows again.
	bool Hud::show_in_level( const game_state_t& state ) {
		const bool visible = m_enabled.load( std::memory_order_relaxed ) && state.m_map[ 0 ] != '\0' &&
		                     !state.m_loading;
		if( visible != m_visible || m_first ) {
			m_visible = visible;
			m_sources.m_ui->set_hud_visible( visible );
		}
		if( visible )
			return true;

		m_first           = false;
		m_movement_live   = false;
		m_connection_live = false;
		m_speed_live      = false;
		m_inputs_live     = false;
		stop_performance( );
		return false;
	}

	void Hud::on_frame( void* context, const frame_event_t& event ) {
		static_cast< Hud* >( context )->update( *event.m_state, event.m_frame_time );
	}

	void Hud::on_level_start( void* context, const level_start_event_t& event ) {
		auto*           hud     = static_cast< Hud* >( context );
		const cm_map_t* chamber = event.m_map ? find_cm_map( event.m_map ) : nullptr;
		copy_text( hud->m_chamber, chamber ? chamber->m_name : event.m_map );
		// a restart or a new map: none of this level's splits is reached
		// until an attempt runs, and the splits are worked out again. a
		// watched demo's map loading again (a seek back) keeps its run.
		if( hud->m_sources.m_timer && hud->m_sources.m_timer->state( ) != timer::timer_state_t::running &&
		    !hud->m_sources.m_timer->watching( ) ) {
			hud->m_hits_stale       = true;
			hud->m_last_split_count = static_cast< std::size_t >( -1 );
		}
		if( hud->m_model != invalid_model )
			hud->push( "chamber" );
		hud->refresh_attempts( );
		// a new level's jumps start afresh.
		hud->m_movement_live = false;
	}

	void Hud::on_mode( void* context, const mode_changed_event_t& event ) {
		auto* hud            = static_cast< Hud* >( context );
		hud->m_practice_mode = event.m_mode == run_mode_t::practice;
		// Run mode caps the readouts' decimal places, so they read again: at
		// the next frame they show, at once in the editor's preview.
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			for( readout_axis_t& axis : hud->m_readouts[ readout ] )
				axis.m_steps = stale_reading;
			if( hud->m_preview )
				hud->show_readout( readout, true );
		}
		hud->pick_layout( );
		hud->refresh_attempts( );
	}
}
