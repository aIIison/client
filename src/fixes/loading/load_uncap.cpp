#include "load_uncap.h"

#include "bridge/engine_bridge.h"
#include "fixes.h"
#include "load_hooks.h"
#include "report.h"

#include <cstdio>

namespace p2sr {

	bool LoadUncapValue::lift( const char* text, float value ) noexcept {
		if( m_lifted )
			return false;

		m_saved[ 0 ] = '\0';

		if( !text || value == 0.0f )
			return false;

		const int written = std::snprintf( m_saved, sizeof( m_saved ), "%s", text );
		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( m_saved ) )
			return false;

		m_lifted = true;
		return true;
	}

	const char* LoadUncapValue::restore( float value ) noexcept {
		if( !m_lifted )
			return nullptr;

		m_lifted = false;
		return value == 0.0f ? m_saved : nullptr;
	}

	LoadUncap::LoadUncap( )
	    : Feature{ "load_uncap",
	               "lift the frame cap (fps_max) while a level loads and put your value back when it's over" } {
		row( "Loading", "Uncapped frame rate during loads",
		     "Lifts the frame cap while a level loads, so it loads quicker, and puts your cap back after." );
		performance( "performance_loading" );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	LoadUncap::~LoadUncap( ) {
		remove( );
	}

	void LoadUncap::install( ) {
		m_fps_max       = get< Fixes >( ).commands( ).find_variable( "fps_max" );
		m_engine_client = get< Fixes >( ).interfaces( ).engine_client( );

		if( !m_fps_max || !m_engine_client ) {
			fail( "fps_max wasn't found; loads keep the frame cap" );
			return;
		}

		listen< &LoadUncap::on_frame >( );
	}

	void LoadUncap::remove( ) {
		restore( );
		m_engine_client = nullptr;
		m_fps_max       = nullptr;
	}

	void LoadUncap::set_enabled( bool on ) {
		if( !on )
			restore( );
	}

	std::string LoadUncap::detail( ) const {
		return std::to_string( m_lifts ) + " loads uncapped" + ( lifted( ) ? ", lifted now" : "" );
	}

	void LoadUncap::report( Report& report ) const {
		const char* const word = lifted( ) ? "lifted" : "ready";

		report.state( "load_uncap", on( ) ? word : state_word( ) );
		report.value( "cap", m_value.saved( ) );
		report.value( "last_for", m_lifted_for );
		report.value( "lifts", static_cast< int >( m_lifts ) );
	}

	void LoadUncap::on_frame( const frame_event_t& event ) {
		// a load lasts from the loading screen (the load hooks) until the player is in the level or back at the menu. a
		// rushed stretch of a demo counts as one.
		const game_state_t& state   = *event.m_state;
		const bool          loading = state.m_loading || get< LoadHooks >( ).loading( );
		const bool          hurries = game( ).rush( ).hurries( );

		// the rule decides, and this only does it.
		switch( load_uncap_step( m_value.lifted( ), on( ), loading || hurries, state.m_demo_playback ) ) {
		case load_uncap_action_t::lift:
			lift( loading ? "load" : "rush" );
			break;
		case load_uncap_action_t::restore:
			restore( );
			break;
		case load_uncap_action_t::none:
			break;
		}
	}

	bool LoadUncap::cap( float& value ) const noexcept {
		if( !m_fps_max )
			return false;

		value = m_fps_max->GetFloat( );

		return true;
	}

	void LoadUncap::lift( const char* reason ) noexcept {
		if( !m_value.lift( m_fps_max->GetString( ), m_fps_max->GetFloat( ) ) )
			return;

		set_fps_max( "0" );
		m_lifted_for = reason;
		++m_lifts;
	}

	void LoadUncap::restore( ) noexcept {
		if( !m_fps_max )
			return;

		if( const char* value = m_value.restore( m_fps_max->GetFloat( ) ) )
			set_fps_max( value );
	}

	void LoadUncap::set_fps_max( const char* value ) noexcept {
		char command[ 64 ];

		if( format_cvar_command( "fps_max", value, command, sizeof( command ) ) )
			CommandWatch::run_now( m_engine_client, command );
	}

}
