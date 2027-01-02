#include "takeover_card.h"

#include "boards/boards.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "display_format.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "takeover/takeover.h"
#include "text.h"

#include <cmath>

namespace p2sr::practice {
	const char* takeover_demo_text( ghost::demo_state_t demo, const char* problem ) noexcept {
		switch( demo ) {
		case ghost::demo_state_t::downloading:
			return "Downloading";
		case ghost::demo_state_t::ready:
			return problem ? problem : "Ready";
		case ghost::demo_state_t::no_demo:
			return "This run has no demo";
		case ghost::demo_state_t::failed:
			return "Couldn't be downloaded";
		default:
			return "No run here yet";
		}
	}

	// -- set up --

	void TakeoverCard::install( Client& client ) {
		m_client = &client;
		m_model  = invalid_model;
		m_map    = nullptr;
		m_lead_in.follow( client.config( ), takeover::lead_in_setting, lead_in_row );

		m_start_setting =
		    find_or_add( client.config( ),
		                 { start_setting, "client", "Menu", "Practice with a takeover",
		                   "The Practice screen's start choice: chambers start with the run up to the point while on.",
		                   setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );
	}

	bool TakeoverCard::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;
		model_binder_t bind{ ui, model, this };

		bind.value( "takeover", m_offered );
		bind.value( "take_over", m_chosen );
		bind.value( "takeover_ready", m_ready );

		// the run.
		bind.value( "takeover_known", m_known );
		bind.value( "takeover_runners", m_runners );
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
		m_ui->toast( text, toast_t::info );
	}

	void TakeoverCard::publish( ) {
		if( m_model != invalid_model )
			m_ui->dirty_all( m_model );
	}

	// -- what it shows --

	void TakeoverCard::show( const char* map, const char* refusal, robot_t player, bool partner ) {
		m_map     = map;
		m_refusal = refusal;
		m_player  = player;
		m_partner = partner;
		m_offered = map && offered( );
		m_chosen  = m_offered && !m_refusal && m_client->config( ).toggle( m_start_setting );

		// without a takeover no demo is downloaded for one.
		if( m_chosen )
			build_run( );
		else
			look_away( );

		build_rows( );
	}

	// in run mode too: starting it switches to practice.
	bool TakeoverCard::offered( ) const {
		// a partner who is here can't be put where the run was.
		if( m_client->game_state( ).online_coop( ) )
			return false;

		const takeover::Takeover& takeover = m_client->get< takeover::Takeover >( );

		return takeover.works( ) && takeover.value( ) != 0;
	}

	void TakeoverCard::look_away( ) {
		m_client->get< takeover::Takeover >( ).look_away( );
	}

	void TakeoverCard::build_run( ) {
		takeover::Takeover& takeover = m_client->get< takeover::Takeover >( );

		// a recorded partner plays the other robot, else both are the player's.
		takeover::robots_t robots{ };

		if( cm::coop_map( m_map ) ) {
			robots.m_slot = m_player == robot_t::orange ? 1 : 0;
			robots.m_both = !m_partner;
		}

		// it is read from now on.
		takeover.look_ahead( m_map, robots );
		m_problem = takeover.run_problem( );

		const ghost::demo_state_t demo = takeover.demo_state( );

		// whose it is, and how fast, once the boards know that.
		timer::board_run_t record{ };
		m_client->get< boards::Boards >( ).board_run( m_map, timer::comparison_t::world_record, record );
		m_revision = takeover.revision( );

		m_known = record.m_label[ 0 ] != '\0';
		copy_text( m_runners, m_known ? record.m_label : display::missing_text );

		m_timed = record.m_ticks != no_time;
		display::format_time( record.m_ticks, m_time, sizeof( m_time ) );

		// and how its demo is doing.
		m_ready = !m_problem;
		m_state = static_cast< std::int32_t >( demo );
		copy_text( m_demo, takeover_demo_text( demo, m_problem ) );
	}

	void TakeoverCard::build_rows( ) {
		m_lead_in.read( );

		if( !m_chosen || !m_ready ) {
			m_timeline.clear( );
			return;
		}

		const takeover::Takeover& takeover = m_client->get< takeover::Takeover >( );
		const float               lead_in  = m_lead_in.row( ).m_number * ticks_per_second;

		m_timeline.show( takeover.timeline( ), takeover.point( ), static_cast< std::int32_t >( std::lround( lead_in ) ) );
	}

	void TakeoverCard::refresh( ) {
		show( m_map, m_refusal, m_player, m_partner );
		publish( );
	}

	bool TakeoverCard::tick( ) {
		if( !m_chosen || m_client->get< takeover::Takeover >( ).revision( ) == m_revision )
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

		m_client->config( ).set_toggle( m_start_setting, take_over );
		refresh( );
	}

	bool TakeoverCard::start( ) {
		if( m_client->get< takeover::Takeover >( ).start_ahead( ) )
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

		m_client->get< boards::Boards >( ).retry_partner_demo( );
		refresh( );
	}

	// -- the point --

	void TakeoverCard::pick_point( std::int32_t ticks ) {
		if( !m_chosen || !m_ready )
			return;

		m_client->get< takeover::Takeover >( ).set_point( ticks );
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
			if( m_state == static_cast< std::int32_t >( ghost::demo_state_t::failed ) )
				retry( );

			return true;
		default:
			return false;
		}
	}
}
