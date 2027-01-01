#include "takeover_card.h"

#include "display_format.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "takeover/takeover.h"
#include "text.h"

#include <cmath>

namespace p2sr::practice {
	const char* takeover_demo_text( const takeover_run_t& run ) noexcept {
		switch( run.m_demo ) {
		case ghost::demo_state_t::downloading:
			return "Downloading";
		case ghost::demo_state_t::ready:
			return run.m_problem ? run.m_problem : "Ready";
		case ghost::demo_state_t::no_demo:
			return "This run has no demo";
		case ghost::demo_state_t::failed:
			return "Couldn't be downloaded";
		default:
			return "No run here yet";
		}
	}

	// -- set up --

	void TakeoverCard::install( const sources_t& sources ) {
		m_sources = sources;
		m_model   = invalid_model;
		m_map     = nullptr;
		m_lead_in.follow( m_sources.m_config, takeover::lead_in_setting, lead_in_row );

		if( !m_sources.m_config )
			return;

		m_start_setting =
		    find_or_add( *m_sources.m_config,
		                 { start_setting, "client", "Menu", "Practice with a takeover",
		                   "The Practice screen's start choice: chambers start with the run up to the point while on.",
		                   setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );
	}

	bool TakeoverCard::bind( ui_model_t model ) {
		m_model = model;
		model_binder_t bind{ *m_sources.m_ui, m_model, this };

		bind.value( "takeover", m_offered );
		bind.value( "take_over", m_chosen );
		bind.value( "takeover_ready", m_ready );

		// the run.
		bind.value( "takeover_known", m_known );
		bind.value( "takeover_runners", m_run.m_runners );
		bind.value( "takeover_timed", m_timed );
		bind.value( "takeover_time", m_time );
		bind.value( "takeover_state", m_state );
		bind.value( "takeover_demo", m_demo );

		bind.also( m_timeline.bind( bind ) );
		bind_card_row( bind, "takeover_lead_ins", m_lead_in.row( ) );

		bind_events( bind );
		return bind.m_bound;
	}

	void TakeoverCard::bind_events( model_binder_t& bind ) {
		bind.event< &TakeoverCard::pick_start >( "start_at" );
		bind.event< &TakeoverCard::slide_point >( "takeover_slide" );
		bind.event< &TakeoverCard::jump_point >( "takeover_jump" );
		bind.event< &TakeoverCard::retry >( "takeover_retry" );
	}

	void TakeoverCard::toast( const char* text ) {
		m_sources.m_ui->toast( text, toast_t::info );
	}

	void TakeoverCard::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// -- what it shows --

	void TakeoverCard::show( const char* map, const char* refusal, robot_t player, bool partner ) {
		const takeover_actions_t& actions = m_sources.m_actions;

		m_map     = map;
		m_refusal = refusal;
		m_player  = player;
		m_partner = partner;
		m_offered = map && actions.m_offered && actions.m_offered( m_sources.m_context );

		const Config* config = m_sources.m_config;
		const bool    wanted = config && m_start_setting != invalid_setting && config->toggle( m_start_setting );
		m_chosen             = m_offered && !m_refusal && wanted;

		// without a takeover no demo is downloaded for one.
		if( m_chosen )
			build_run( );
		else
			look_away( );

		build_rows( );
	}

	void TakeoverCard::look_away( ) {
		if( m_sources.m_actions.m_look_away )
			m_sources.m_actions.m_look_away( m_sources.m_context );
	}

	void TakeoverCard::build_run( ) {
		const takeover_actions_t& actions = m_sources.m_actions;

		m_run         = { };
		m_run.m_ticks = no_time;
		actions.m_run( m_sources.m_context, m_map, m_player, m_partner, m_run );
		m_revision = actions.m_revision( m_sources.m_context );

		// whose it is, and how fast.
		m_known = m_run.m_runners[ 0 ] != '\0';
		if( !m_known )
			copy_text( m_run.m_runners, display::missing_text );

		m_timed = m_run.m_ticks != no_time;
		display::format_time( m_run.m_ticks, m_time, sizeof( m_time ) );

		// and how its demo is doing.
		m_ready = !m_run.m_problem;
		m_state = static_cast< std::int32_t >( m_run.m_demo );
		copy_text( m_demo, takeover_demo_text( m_run ) );
	}

	void TakeoverCard::build_rows( ) {
		m_lead_in.read( );

		if( !m_chosen || !m_ready ) {
			m_timeline.clear( );
			return;
		}

		const float lead_in = m_lead_in.row( ).m_number * ticks_per_second;
		m_timeline.show( *m_run.m_timeline, m_run.m_point, static_cast< std::int32_t >( std::lround( lead_in ) ) );
	}

	void TakeoverCard::refresh( ) {
		show( m_map, m_refusal, m_player, m_partner );
		publish( );
	}

	bool TakeoverCard::tick( ) {
		const takeover_actions_t& actions = m_sources.m_actions;
		if( !m_chosen || actions.m_revision( m_sources.m_context ) == m_revision )
			return false;

		show( m_map, m_refusal, m_player, m_partner );
		return true;
	}

	// -- the start --

	void TakeoverCard::choose( bool take_over ) {
		if( !m_offered )
			return;

		if( take_over && m_refusal ) {
			toast( m_refusal );
			return;
		}

		if( m_sources.m_config && m_start_setting != invalid_setting )
			m_sources.m_config->set_toggle( m_start_setting, take_over );

		refresh( );
	}

	bool TakeoverCard::start( ) {
		if( m_sources.m_actions.m_start( m_sources.m_context ) )
			return true;

		toast( "The chamber starts without the takeover: its run can't be played" );
		return false;
	}

	void TakeoverCard::pick_start( std::int32_t take_over ) {
		choose( take_over != 0 );
	}

	// -- the run --

	void TakeoverCard::retry( ) {
		if( !m_chosen )
			return;

		m_sources.m_actions.m_retry( m_sources.m_context );
		refresh( );
	}

	// -- the point --

	void TakeoverCard::pick_point( std::int32_t ticks ) {
		if( !m_chosen || !m_ready )
			return;

		m_sources.m_actions.m_pick( m_sources.m_context, ticks );
		refresh( );
	}

	void TakeoverCard::type_point( const char* text ) {
		pick_point( m_timeline.typed( text ) );
	}

	void TakeoverCard::press_point( control_steps_t steps ) {
		pick_point( m_timeline.stepped( steps.m_count ) );
	}

	void TakeoverCard::slide_point( float place ) {
		pick_point( m_timeline.at( place ) );
	}

	void TakeoverCard::jump_point( std::int32_t direction ) {
		pick_point( m_timeline.jumped( direction ) );
	}

	// -- the lead-in --

	// from the longest back to the shortest.
	void TakeoverCard::longer_lead_in( ) {
		const card_row_t& row = m_lead_in.row( );
		if( row.m_number >= row.m_maximum )
			m_lead_in.set( row.m_minimum );
		else
			m_lead_in.press( { 1.0 } );

		refresh( );
	}

	// -- the keyboard --

	bool TakeoverCard::key( std::int32_t key ) {
		if( !m_offered )
			return false;

		if( key == ui_key::t ) {
			choose( !m_chosen );
			return true;
		}

		// the rest is there only with a takeover.
		if( !m_chosen )
			return false;

		switch( key ) {
		case ui_key::page_up:
			jump_point( -1 );
			return true;
		case ui_key::page_down:
			jump_point( 1 );
			return true;
		case ui_key::comma:
			press_point( { -fine_steps } );
			return true;
		case ui_key::period:
			press_point( { fine_steps } );
			return true;
		case ui_key::l:
			longer_lead_in( );
			return true;
		case ui_key::d:
			if( m_run.m_demo == ghost::demo_state_t::failed )
				retry( );

			return true;
		default:
			return false;
		}
	}
}
