#include "takeover_card.h"

#include "callback.h"
#include "display_format.h"
#include "elements/number_steps.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "settings/row_steps.h"
#include "settings/setting_binds.h"
#include "takeover/takeover.h"
#include "text.h"

#include <algorithm>
#include <cstring>

namespace p2sr::practice {
	namespace {
		using row_t = TakeoverCard::row_t;

		constexpr const char* needs_challenge{ "A takeover needs challenge mode." };

		// as the p2sr-dropdown and p2sr-number-field templates read them.
		const ui_field_t row_fields[]{
		    { "id", ui_value_t::integer, offsetof( row_t, m_id ), 0 },
		    { "value", ui_value_t::text, offsetof( row_t, m_value ), sizeof( row_t::m_value ) },
		    { "number", ui_value_t::decimal, offsetof( row_t, m_number ), 0 },
		    { "minimum", ui_value_t::decimal, offsetof( row_t, m_minimum ), 0 },
		    { "maximum", ui_value_t::decimal, offsetof( row_t, m_maximum ), 0 },
		    { "along", ui_value_t::decimal, offsetof( row_t, m_along ), 0 },
		    { "slider", ui_value_t::toggle, offsetof( row_t, m_slider ), 0 },
		    { "locked", ui_value_t::toggle, offsetof( row_t, m_locked ), 0 },
		};
	}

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
		bind.value( "takeover_run", m_comparison );
		bind.value( "takeover_pb", m_run.m_pb_offered );
		bind.value( "takeover_pick", m_run.m_pick_offered );
		bind.value( "takeover_known", m_known );
		bind.value( "takeover_runners", m_run.m_runners );
		bind.value( "takeover_timed", m_timed );
		bind.value( "takeover_time", m_time );
		bind.value( "takeover_state", m_state );
		bind.value( "takeover_demo", m_demo );

		// the point and the lead-in, a list of one row each: the theme's templates want one.
		bind.list( "takeover_points", row_fields, &m_point, m_row_count );
		bind.list( "takeover_lead_ins", row_fields, &m_lead_in, m_row_count );

		Dropdown::source_t points{ };
		points.m_fill    = member_callback< &TakeoverCard::fill_points >;
		points.m_pick    = member_callback< &TakeoverCard::pick_point >;
		points.m_step    = member_callback< &TakeoverCard::step_point_row >;
		points.m_context = this;
		bind.also( m_points.bind( *m_sources.m_ui, m_model, points ) );

		bind_events( bind );
		return bind.m_bound;
	}

	void TakeoverCard::bind_events( model_binder_t& bind ) {
		bind.event< &TakeoverCard::pick_start >( "start_at" );
		bind.event< &TakeoverCard::pick_run >( "takeover_compare" );
		bind.event< &TakeoverCard::retry >( "takeover_retry" );

		// the lead-in's, named as its template names them.
		bind.event< &TakeoverCard::type_lead_in >( "set" );
		bind.event< &TakeoverCard::press_lead_in >( "step" );
		bind.event< &TakeoverCard::slide_lead_in >( "slide" );
	}

	void TakeoverCard::toast( const char* text ) {
		m_sources.m_ui->toast( text, toast_t::info );
	}

	void TakeoverCard::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// -- what it shows --

	void TakeoverCard::show( const char* map, bool challenge, bool partner ) {
		const takeover_actions_t& actions = m_sources.m_actions;

		// an open list has the points of the run before.
		if( m_map != map )
			m_points.close( );

		m_map       = map;
		m_challenge = challenge;
		m_partner   = partner;
		m_offered   = map && actions.m_offered && actions.m_offered( m_sources.m_context );

		const Config* config = m_sources.m_config;
		const bool    wanted = config && m_start_setting != invalid_setting && config->toggle( m_start_setting );
		m_chosen             = m_offered && m_challenge && wanted;

		// without a takeover no demo is downloaded for one.
		if( m_chosen )
			build_run( );
		else
			look_away( );

		build_rows( );
	}

	void TakeoverCard::look_away( ) {
		m_points.close( );

		if( m_sources.m_actions.m_look_away )
			m_sources.m_actions.m_look_away( m_sources.m_context );
	}

	void TakeoverCard::build_run( ) {
		const takeover_actions_t& actions = m_sources.m_actions;

		m_run         = { };
		m_run.m_ticks = no_time;
		actions.m_run( m_sources.m_context, m_map, m_partner, m_run );
		m_revision = actions.m_revision( m_sources.m_context );

		// whose it is, and how fast.
		m_comparison = static_cast< std::int32_t >( m_run.m_comparison );
		m_known      = m_run.m_runners[ 0 ] != '\0';
		if( !m_known )
			copy_text( m_run.m_runners, display::missing_text );

		m_timed = m_run.m_ticks != no_time;
		display::format_time( m_run.m_ticks, m_time, sizeof( m_time ) );

		// and how its demo is doing.
		m_ready = !m_run.m_problem;
		m_state = static_cast< std::int32_t >( m_run.m_demo );
		copy_text( m_demo, takeover_demo_text( m_run ) );
	}

	// the two settings; the takeover adds them after the screen is there.
	void TakeoverCard::build_rows( ) {
		const Config* config = m_sources.m_config;
		if( !config )
			return;

		m_point_setting   = config->find( takeover::point_setting );
		m_lead_in_setting = config->find( takeover::lead_in_setting );

		if( const setting_info_t* info = point_info( ) )
			copy_text( m_point.m_value, info->m_choices[ point_index( ) ].m_label );

		const setting_info_t* info = config->info( m_lead_in_setting );
		if( !info )
			return;

		const double seconds = config->decimal( m_lead_in_setting );

		copy_text( m_lead_in.m_value, settings::value_text( seconds ).c_str( ) );
		m_lead_in.m_slider  = true;
		m_lead_in.m_number  = static_cast< float >( seconds );
		m_lead_in.m_minimum = static_cast< float >( info->m_minimum );
		m_lead_in.m_maximum = static_cast< float >( info->m_maximum );
		m_lead_in.m_along   = static_cast< float >( slider_place(
            seconds, settings::row_steps( takeover::lead_in_setting ), info->m_minimum, info->m_maximum ) );
	}

	void TakeoverCard::refresh( ) {
		show( m_map, m_challenge, m_partner );
		publish( );
	}

	bool TakeoverCard::tick( ) {
		const takeover_actions_t& actions = m_sources.m_actions;
		if( !m_chosen || actions.m_revision( m_sources.m_context ) == m_revision )
			return false;

		// the points may be another run's now.
		m_points.close( );
		show( m_map, m_challenge, m_partner );
		return true;
	}

	// -- the start --

	void TakeoverCard::choose( bool take_over ) {
		if( !m_offered )
			return;

		if( take_over && !m_challenge ) {
			toast( needs_challenge );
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

	void TakeoverCard::compare( timer::comparison_t comparison ) {
		if( !m_chosen )
			return;

		if( comparison == timer::comparison_t::personal_best && !m_run.m_pb_offered ) {
			toast( "Your PB here has no demo of both robots" );
			return;
		}

		if( comparison == timer::comparison_t::board_run && !m_run.m_pick_offered ) {
			toast( "Pick a run with Compare on the chamber's board first" );
			return;
		}

		m_sources.m_actions.m_compare( m_sources.m_context, comparison );
		refresh( );
	}

	void TakeoverCard::pick_run( std::int32_t comparison ) {
		compare( static_cast< timer::comparison_t >( comparison ) );
	}

	// PB, WR, the picked one, and around; past those that aren't offered.
	void TakeoverCard::next_run( ) {
		switch( m_run.m_comparison ) {
		case timer::comparison_t::world_record:
			if( m_run.m_pick_offered )
				compare( timer::comparison_t::board_run );
			else if( m_run.m_pb_offered )
				compare( timer::comparison_t::personal_best );

			break;
		case timer::comparison_t::board_run:
			compare( m_run.m_pb_offered ? timer::comparison_t::personal_best : timer::comparison_t::world_record );
			break;
		default:
			compare( timer::comparison_t::world_record );
			break;
		}
	}

	void TakeoverCard::retry( ) {
		if( !m_chosen )
			return;

		m_sources.m_actions.m_retry( m_sources.m_context );
		refresh( );
	}

	// -- the point --

	const setting_info_t* TakeoverCard::point_info( ) const noexcept {
		return m_sources.m_config ? m_sources.m_config->info( m_point_setting ) : nullptr;
	}

	std::size_t TakeoverCard::point_index( ) const noexcept {
		const setting_choice_t* choices = point_info( )->m_choices;
		const char*             chosen  = m_sources.m_config->text( m_point_setting );

		for( std::size_t index = 0; choices[ index ].m_id; ++index ) {
			if( std::strcmp( choices[ index ].m_id, chosen ) == 0 )
				return index;
		}

		return 0;
	}

	bool TakeoverCard::fill_points( std::int32_t, Dropdown& list ) {
		const setting_info_t* info = point_info( );
		if( !info || !m_ready )
			return false;

		const std::size_t current = point_index( );

		for( std::size_t index = 0; info->m_choices[ index ].m_id; ++index )
			list.add( info->m_choices[ index ].m_label, index == current );

		return true;
	}

	void TakeoverCard::pick_point( std::int32_t, std::size_t index ) {
		const setting_info_t* info = point_info( );
		if( !info || !m_ready )
			return;

		m_sources.m_config->set_text( m_point_setting, info->m_choices[ index ].m_id );
		build_rows( );
		publish( );
	}

	void TakeoverCard::step_point_row( std::int32_t, std::int32_t direction ) {
		step_point( direction );
	}

	void TakeoverCard::step_point( std::int32_t direction ) {
		const setting_info_t* info = point_info( );
		if( !info || !m_ready )
			return;

		const std::size_t current = point_index( );

		if( direction < 0 && current > 0 )
			pick_point( 0, current - 1 );
		else if( direction > 0 && info->m_choices[ current + 1 ].m_id )
			pick_point( 0, current + 1 );
	}

	// -- the lead-in --

	void TakeoverCard::set_lead_in( double seconds ) {
		Config*               config = m_sources.m_config;
		const setting_info_t* info   = config ? config->info( m_lead_in_setting ) : nullptr;
		if( !info )
			return;

		const double kept = std::clamp( seconds, info->m_minimum, info->m_maximum );
		config->set_decimal( m_lead_in_setting, static_cast< float >( kept ) );
		build_rows( );
		publish( );
	}

	// text that isn't a number changes nothing, and the field shows the value again.
	void TakeoverCard::type_lead_in( std::int32_t, const char* text ) {
		double seconds = m_lead_in.m_number;
		parse_decimal( text, seconds );
		set_lead_in( seconds );
	}

	void TakeoverCard::press_lead_in( std::int32_t, control_steps_t steps ) {
		set_lead_in( step_number( m_lead_in.m_number, steps.m_count, settings::row_steps( takeover::lead_in_setting ),
		                          m_lead_in.m_minimum, m_lead_in.m_maximum, finest_decimal ) );
	}

	void TakeoverCard::slide_lead_in( std::int32_t, float place ) {
		set_lead_in( slider_value( place, settings::row_steps( takeover::lead_in_setting ), m_lead_in.m_minimum,
		                           m_lead_in.m_maximum, finest_decimal ) );
	}

	// from the longest back to the shortest.
	void TakeoverCard::longer_lead_in( ) {
		if( m_lead_in.m_number >= m_lead_in.m_maximum )
			set_lead_in( m_lead_in.m_minimum );
		else
			press_lead_in( 0, { 1.0 } );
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
		case ui_key::r:
			next_run( );
			return true;
		case ui_key::page_up:
			step_point( -1 );
			return true;
		case ui_key::page_down:
			step_point( 1 );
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
