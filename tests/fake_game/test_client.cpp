#include "test_client.h"

#include "components.h"
#include "events.h"

namespace p2sr::tests {
	TestClient::~TestClient( ) {
		stop( );
	}

	// the snapshot is the client's, and only its game writes it.
	TestClient::TestClient( ) : m_game{ m_client->game( ), const_cast< game_state_t& >( m_client->game_state( ) ) } {
		m_client->features( ) = default_features( );
	}

	bool TestClient::start( std::initializer_list< Component* > components ) {
		bool all = true;

		for( Component* const component : components ) {
			m_client->components( ).install( *component );
			all = all && component->works( );
		}

		m_client->apply_enabled_state( );

		return all;
	}

	void TestClient::frame( ) {
		if( !m_ran )
			m_client->components( ).first_frame( );

		m_ran = true;
		m_client->events( ).dispatch( frame_event_t{ 0, 0.0f, &m_game.m_state } );
	}

	void TestClient::stop( ) {
		m_client->components( ).remove( stage_t::start, stage_t::display );
	}
}
