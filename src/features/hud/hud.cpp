#include "hud.h"

#include "callback.h"
#include "find_or_add.h"
#include "hud_element.h"
#include "hud_elements.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>

// the HUD as a whole: setting it up, the frame's steps, the layout the mode picks and the editor's
// preview. Each element's own part is in hud_<element>.cpp, the table of them in hud_elements.cpp.
namespace p2sr::hud {
	namespace {
		// each element's own size comes on top (option_size).
		constexpr setting_info_t scale_setting{ "hud_scale",
		                                        "client",
		                                        "HUD",
		                                        "HUD scale",
		                                        "The size of the whole HUD, on top of each element's own size.",
		                                        setting_type_t::integer,
		                                        100.0,
		                                        50.0,
		                                        200.0,
		                                        nullptr };
	}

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

		// start over when it was installed before.
		remove( );
		m_sources = sources;
		Ui& ui    = *sources.m_ui;

		// the data model the elements' documents read.
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		// every value first, then the elements that show them.
		const bool bound = bind_model( );
		const bool added = add_elements( );

		// the game tells the HUD about frames, levels and modes.
		if( Events* events = sources.m_events ) {
			events->add_listener< frame_event_t >( member_callback< &Hud::on_frame >, this );
			events->add_listener< level_start_event_t >( member_callback< &Hud::on_level_start >, this );
			events->add_listener< mode_changed_event_t >( member_callback< &Hud::on_mode >, this );
		}

		// hidden until a map runs.
		m_visible = false;
		ui.set_hud_visible( false );
		m_first = true;

		return bound && added;
	}

	bool Hud::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model };

		// the timer and the numbers of the attempt.
		bind_timer( bind );
		bind.value( "player_known", m_reading_known );
		bind_attempt( bind );
		bind_status( bind );

		// the coop partner.
		bind.value( "partner_column", m_partner_column );
		bind.value( "split_pills", m_split_pills );
		bind.value( "partner_orange", m_partner_orange );

		// the inputs, every element's options and the readouts.
		bind_inputs( bind );
		bind_views( bind );
		bind_readouts( bind );
		bind_performance( bind );

		// no width is waiting to narrow yet.
		m_narrow_at = 0.0;
		bind_movement( bind );
		bind_connection( bind );

		return bind.m_bound;
	}

	// each element's own options, bound before the registry hands them over: one row, <id>_view, with them by their
	// ids, so a document reads them as view.splits. the common ones (size, opacity, background) are the registry's to
	// apply through the UI.
	void Hud::bind_views( model_binder_t& bind ) {
		for( std::size_t element = 0; element < element_count; ++element ) {
			// the options start at their defaults.
			const hud_element_t& info = built_in[ element ].m_element;
			m_views[ element ]        = default_values( { info.m_options, info.m_option_count } );
			m_view_names[ element ]   = info.m_id + "_view";

			// one field for each option, after the common ones.
			std::array< ui_field_t, max_element_options > fields{ };

			for( std::size_t option = 0; option < info.m_option_count; ++option ) {
				const std::size_t offset = ( common_option_count + option ) * sizeof( std::int32_t );
				fields[ option ]         = { info.m_options[ option ].m_id, ui_value_t::integer, offset, 0 };
			}

			bind.also( m_sources.m_ui->bind_list( m_model, m_view_names[ element ].c_str( ), fields.data( ),
			                                      info.m_option_count, &m_views[ element ], sizeof( option_values_t ),
			                                      &m_view_rows ) );
		}
	}

	// the elements into the registry, in the mode's layout.
	bool Hud::add_elements( ) {
		// the built-in elements' older values move in with one write.
		m_registry.install( *m_sources.m_ui, m_sources.m_config, m_sources.m_user_data );
		if( Config* const config = m_sources.m_config ) {
			m_scale = find_or_add( *config, scale_setting );
			config->add_listener( member_callback< &Hud::on_setting >, this );
			on_setting( m_scale );
		}

		m_registry.hold_writes( true );
		m_element_index.fill( static_cast< std::size_t >( -1 ) );
		bool all_added = true;

		// each one tells the HUD when its options change.
		for( std::size_t element = 0; element < element_count; ++element ) {
			hud_element_t shown   = built_in[ element ].m_element;
			shown.m_apply         = member_callback< &Hud::on_options >;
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
		m_clock         = 0.0;
		m_warning_check = 0.0;
		m_warning_until = 0.0;
		m_layout        = choose_layout( m_practice_mode ? run_mode_t::practice : run_mode_t::run, m_challenge_mode );
		m_registry.select( m_layout, m_clock, false );
		hold_chamber( );

		// no key is held, and the hold time moves in from the older settings.
		m_holds = { };

		if( m_registry.migrating( ) )
			move_inputs_hold( *m_sources.m_config );

		m_registry.hold_writes( false );
		return all_added;
	}

	void Hud::remove( ) {
		// stop listening before anything goes.
		stop_performance( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_config )
			m_sources.m_config->remove_listener( member_callback< &Hud::on_setting >, this );

		// the elements go before the model they read.
		m_registry.remove( );
		m_joined.clear( );

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );

		m_model   = invalid_model;
		m_sources = { };
		m_preview = false;
	}

	void Hud::on_setting( setting_id_t setting ) {
		if( setting == m_scale )
			m_registry.set_scale( static_cast< float >( m_sources.m_config->integer( m_scale ) ) / 100.0f );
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

	void Hud::on_options( const char* id, const option_values_t& values ) {
		// is it one of the client's elements?
		const option_values_t* found = view( id );
		if( !found || m_model == invalid_model )
			return;

		const auto            element = static_cast< std::size_t >( found - m_views.data( ) );
		option_values_t&      view    = m_views[ element ];
		const option_values_t before{ view };

		// take over the element's own options; the common ones are the registry's.
		const std::size_t own = built_in[ element ].m_element.m_option_count;
		for( std::size_t option = common_option_count; option < common_option_count + own; ++option )
			view[ option ] = values[ option ];

		if( before == view )
			return;

		push( m_view_names[ element ].c_str( ) );

		// work out again what the HUD itself makes from them, such as the timer's decimals.
		if( element == timer_element )
			timer_options_changed( before, view );
		else if( element == performance_element )
			refresh_performance( );
		else if( element >= first_readout && element < performance_element )
			readout_options_changed( element - first_readout, before, view );
	}

	// when the next width narrows: the earliest of every value's.
	void Hud::note_widths( ) {
		m_narrow_at = 0.0;

		// the readouts.
		for( const readout_t& readout : m_readouts ) {
			for( const readout_axis_t& axis : readout )
				m_narrow_at = next_narrowing( m_narrow_at, axis.m_fit );
		}

		// the movement stats.
		for( const readout_axis_t& value : m_movement.m_jump )
			m_narrow_at = next_narrowing( m_narrow_at, value.m_fit );

		m_narrow_at = next_narrowing( m_narrow_at, m_movement.m_sync.m_fit );

		// the coop connection.
		const connection_view_t& link = m_connection.view( );
		for( const readout_axis_t* value : { &link.m_ping, &link.m_loss, &link.m_choke } )
			m_narrow_at = next_narrowing( m_narrow_at, value->m_fit );
	}

	// narrows every width that is due, and pushes only the elements where one did.
	void Hud::settle_widths( ) {
		settle_readout_widths( );

		// the movement stats.
		bool movement = settle_fit( m_movement.m_sync.m_fit, m_clock );

		for( readout_axis_t& value : m_movement.m_jump )
			movement = settle_fit( value.m_fit, m_clock ) || movement;

		if( movement )
			push( "movement" );

		// the coop connection.
		connection_view_t& link       = m_connection.view( );
		bool               connection = false;

		for( readout_axis_t* value : { &link.m_ping, &link.m_loss, &link.m_choke } )
			connection = settle_fit( value->m_fit, m_clock ) || connection;

		if( connection )
			push( "connection" );

		// and when the next one is due.
		note_widths( );
	}

	void Hud::pick_layout( ) {
		const layout_id_t layout = choose_layout( m_practice_mode ? run_mode_t::practice : run_mode_t::run,
		                                          m_challenge_mode );

		// the editor keeps showing the layout it edits.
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
		const bool held = m_practice_mode && !m_challenge_mode;

		for( const std::size_t element : { timer_element, attempt_element } )
			m_registry.hold( built_in[ element ].m_element.m_id.c_str( ), held );
	}

	void Hud::set_preview( bool preview ) {
		if( preview == m_preview || m_model == invalid_model )
			return;

		m_preview = preview;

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
		end_warning( );
		m_registry.show_samples( true );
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
		m_registry.show_samples( false );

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

		// move a layout switch and the slides on, in the editor's preview too.
		m_clock += frame_time > 0.0f ? frame_time : 0.0f;

		if( m_registry.switching( ) || m_registry.sliding( ) )
			m_registry.tick( m_clock );

		if( m_sources.m_covered )
			m_registry.set_covered( m_sources.m_covered( m_sources.m_covered_context ) );

		// a new map's challenge mode flag, set before it loads, picks the layout.
		follow_challenge_mode( state );

		// the editor's preview: only the performance overlay goes on, each part of it, since the editor's picker can
		// turn it on at any time, and the elements of their own.
		if( m_preview ) {
			update_performance( frame_time );
			update_joined( state );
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

		// is there a player whose values can show?
		const player_state_t player        = shown_player( state );
		const bool           known_changed = player.m_known != m_reading_known;

		if( known_changed || m_first ) {
			m_reading_known = player.m_known;
			push( "player_known" );
		}

		// the elements that follow the player and the partner.
		update_readouts( player );
		update_movement( player, state.m_tick );
		update_connection( state );
		update_warning( state );
		update_inputs( player );
		update_partner_robot( state );
		update_status( state );
		update_joined( state );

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

	player_state_t Hud::shown_player( const game_state_t& state ) const {
		if( !state.m_demo_playback )
			return state.m_player;

		if( !m_sources.m_demo_player )
			return { };

		return m_sources.m_demo_player( m_sources.m_demo_player_context );
	}

	// -- the elements of their own --

	bool Hud::join( HudElementBase& element, const hud_element_t& info, const layout_t& placed_before ) {
		if( !m_registry.add( info, &placed_before ) )
			return false;

		m_joined.push_back( &element );
		return true;
	}

	void Hud::leave( HudElementBase& element, const char* id ) {
		const auto found = std::find( m_joined.begin( ), m_joined.end( ), &element );
		if( found == m_joined.end( ) )
			return;

		m_joined.erase( found );
		m_registry.remove_element( id );
	}

	void Hud::update_joined( const game_state_t& state ) {
		const hud_frame_t frame{ state, shown_player( state ), m_clock };

		for( HudElementBase* const element : m_joined )
			element->frame( frame );
	}

	// the partner's robot: orange (P-body) while this player hosts as blue.
	void Hud::update_partner_robot( const game_state_t& state ) {
		const bool orange = state.m_coop_role == coop_role_t::host;
		if( orange == m_partner_orange )
			return;

		m_partner_orange = orange;

		if( m_partner || m_partner_column )
			push( "partner_orange" );
	}

	// a watched challenge mode demo shows the challenge mode HUD as the live run did. during playback only the watched
	// run says so: the game's challenge mode flag is the player's own session's, and a fullgame run's demo isn't one.
	void Hud::follow_challenge_mode( const game_state_t& state ) {
		const bool watched        = m_sources.m_timer && m_sources.m_timer->watching( );
		const bool challenge_mode = state.m_demo_playback ? watched : state.m_challenge_mode;
		if( challenge_mode == m_challenge_mode )
			return;

		m_challenge_mode = challenge_mode;
		pick_layout( );
	}

	// hidden in menus, while loading and while switched off: false then, and
	// every element starts afresh when the HUD shows again.
	bool Hud::show_in_level( const game_state_t& state ) {
		const bool in_level = state.m_map[ 0 ] != '\0' && !state.m_loading;
		const bool visible  = in_level && m_enabled.load( std::memory_order_relaxed );

		if( visible != m_visible || m_first ) {
			m_visible = visible;
			m_sources.m_ui->set_hud_visible( visible );
		}

		if( visible )
			return true;

		// hidden: nothing carries over to when it shows again.
		m_first           = false;
		m_movement_live   = false;
		m_connection_live = false;
		m_inputs_live     = false;

		for( HudElementBase* const element : m_joined )
			element->rest( );

		end_warning( );
		stop_performance( );

		return false;
	}

	void Hud::on_frame( const frame_event_t& event ) {
		update( *event.m_state, event.m_frame_time );
	}

	void Hud::on_level_start( const level_start_event_t& event ) {
		copy_text( m_chamber, m_sources.m_names.shown( event.m_map ) );

		// a restart or a new map: none of this level's splits is reached
		// until an attempt runs, and the splits are worked out again. a
		// watched demo's map loading again (a seek back) keeps its run.
		const timer::Timer* timer = m_sources.m_timer;

		if( timer && timer->state( ) != timer::timer_state_t::running && !timer->watching( ) ) {
			m_hits_stale       = true;
			m_last_split_count = static_cast< std::size_t >( -1 );
		}

		if( m_model != invalid_model )
			push( "chamber" );

		refresh_attempts( );

		// a new level's jumps start afresh.
		m_movement_live = false;
	}

	void Hud::on_mode( const mode_changed_event_t& event ) {
		m_practice_mode = event.m_mode == run_mode_t::practice;

		// Run mode caps the readouts' decimal places, so they read again: at
		// the next frame they show, at once in the editor's preview.
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			for( readout_axis_t& axis : m_readouts[ readout ] )
				axis.m_steps = stale_reading;

			if( m_preview )
				show_readout( readout, true );
		}

		// each mode has its own layout and its own numbers.
		pick_layout( );
		refresh_attempts( );
	}
}
