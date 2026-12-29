#include "screen.h"

#include "callback.h"

#include <string>
#include <utility>

namespace p2sr {
	ScreenBase::ScreenBase( const char* id ) : Component( id, stage_t::menus ) {
	}

	ScreenBase::~ScreenBase( ) {
		remove( );
	}

	void ScreenBase::install( ) {
		const std::string document = std::string{ "screens/" } + name( ) + "/" + name( ) + ".rml";
		m_model                    = ui( ).create_model( name( ) );

		if( m_model != invalid_model ) {
			model_binder_t binder{ ui( ), m_model, this };
			bind_values( binder );

			if( binder.m_bound && ui( ).add_screen( name( ), document.c_str( ) ) )
				return;

			ui( ).destroy_model( m_model );
			m_model = invalid_model;
		}

		fail( "the UI refused its document or its values" );
	}

	void ScreenBase::bind_badge( model_binder_t& bind ) {
		bind.also( m_badge.bind( ui( ), m_model ) );
	}

	void ScreenBase::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	void ScreenBase::remove( ) {
		if( !installed( ) )
			return;

		close( );
		events( ).remove_listeners( this );

		ui( ).destroy_model( m_model );
		m_model = invalid_model;
	}

	void ScreenBase::follow( ) {
		set_enabled( needed_are_on( ) );
	}

	bool ScreenBase::open( ) {
		return show( false );
	}

	bool ScreenBase::show( bool again ) {
		if( !can_open( ) )
			return false;

		if( m_open )
			return true;

		// an answer it asks for now may come at once, so it counts as open from here on.
		m_open = true;
		prepare( again );
		publish( );

		m_open = show_screen( ui( ), &events( ), name( ), member_callback< &ScreenBase::on_frame >, this );

		if( !m_open )
			closing( );

		return m_open;
	}

	void ScreenBase::close( ) {
		if( !m_open )
			return;

		closing( );
		m_open = false;
		hide_screen( &ui( ), &events( ), name( ), member_callback< &ScreenBase::on_frame >, this );
	}

	void ScreenBase::step_aside( ) {
		m_aside = m_open;
		close( );
	}

	void ScreenBase::come_back( ) {
		if( std::exchange( m_aside, false ) )
			show( true );
	}

	void ScreenBase::publish( ) {
		if( m_model != invalid_model )
			ui( ).dirty_all( m_model );
	}

	void ScreenBase::on_frame( const frame_event_t& event ) {
		if( m_enabled )
			frame( event );
		else
			close( );
	}
}
