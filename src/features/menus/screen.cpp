#include "screen.h"

#include "callback.h"
#include "screen_shared.h"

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
		}

		fail( "the UI refused its document or its values" );
	}

	void ScreenBase::remove( ) {
		close( );

		if( m_model != invalid_model )
			ui( ).destroy_model( m_model );

		m_model = invalid_model;
	}

	bool ScreenBase::open( ) {
		return show( false );
	}

	bool ScreenBase::show( bool again ) {
		if( m_model == invalid_model || m_open )
			return m_open;

		prepare( again );
		publish( );

		m_open = show_screen( ui( ), &events( ), name( ), member_callback< &ScreenBase::on_frame >, this );
		return m_open;
	}

	void ScreenBase::close( ) {
		if( !m_open )
			return;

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
		ui( ).dirty_all( m_model );
	}

	void ScreenBase::on_frame( const frame_event_t& event ) {
		frame( event );
	}
}
