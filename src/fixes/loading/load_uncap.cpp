#include "load_uncap.h"

#include <cstdio>

namespace p2sr {

	bool LoadUncapValue::lift( const char* text, float value ) noexcept {
		if( m_lifted || !text || value == 0.0f )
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

	LoadUncap::~LoadUncap( ) {
		remove( );
	}

	bool LoadUncap::install( ConsoleCommandRegistry& commands, sdk::IVEngineClient* engine_client ) {
		remove( );

		sdk::ConVar* fps_max = commands.find_variable( "fps_max" );
		if( !fps_max || !engine_client )
			return false;

		m_fps_max       = fps_max;
		m_engine_client = engine_client;

		return true;
	}

	void LoadUncap::remove( ) {
		restore( );
		m_engine_client = nullptr;
		m_fps_max       = nullptr;
		m_enabled       = false;
	}

	void LoadUncap::set_enabled( bool enabled ) noexcept {
		m_enabled = enabled && m_engine_client != nullptr;
		if( !m_enabled )
			restore( );
	}

	void LoadUncap::frame( bool loading, bool demo_playback ) noexcept {
		if( !m_engine_client )
			return;

		// the rule decides, and this only does it.
		switch( load_uncap_step( m_value.lifted( ), m_enabled, loading, demo_playback ) ) {
		case load_uncap_action_t::lift:
			lift( );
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

	void LoadUncap::lift( ) noexcept {
		if( !m_value.lift( m_fps_max->GetString( ), m_fps_max->GetFloat( ) ) )
			return;

		set_fps_max( "0" );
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
			m_engine_client->ExecuteClientCmd( command );
	}

}
