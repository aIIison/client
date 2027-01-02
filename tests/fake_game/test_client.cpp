#include "test_client.h"

#include "components.h"
#include "events.h"
#include "leaderboard.h"
#include "private_member.h"
#include "settings/keyboard.h"
#include "settings/open_settings.h"

namespace p2sr::tests {
	namespace {
		// how the client was started, and whether one of its parts works.
		std::string Client::* g_user_data{ };
		std::string Client::* g_test_script{ };
		bool Client::* g_safe_mode{ };
		bool Component::* g_works{ };

		// adds a toast and a line's end to the text.
		void keep_toast( void* context, const char* toast ) {
			*static_cast< std::string* >( context ) += std::string{ toast } + "\n";
		}
	}

	template struct private_member_t< g_user_data, &Client::m_user_data >;
	template struct private_member_t< g_test_script, &Client::m_test_script >;
	template struct private_member_t< g_safe_mode, &Client::m_safe_mode >;
	template struct private_member_t< g_works, &Component::m_works >;

	TestClient::~TestClient( ) {
		stop( );
	}

	// the snapshot is the client's, and only its game writes it.
	TestClient::TestClient( ) : m_game{ m_client->game( ), const_cast< game_state_t& >( m_client->game_state( ) ) } {
		m_client->features( ) = default_features( );
		m_client->ui( ).tell_toasts( &keep_toast, &m_toasts );

		// a US keyboard, whichever one this computer has or an earlier test set.
		settings::set_keyboard( nullptr, 0 );
	}

	void TestClient::set_user_data( const char* folder ) {
		*m_client.*g_user_data = folder;
	}

	void TestClient::set_test_mode( ) {
		*m_client.*g_test_script = "unit tests";
	}

	void TestClient::set_safe_mode( ) {
		*m_client.*g_safe_mode = true;
	}

	bool TestClient::start_settings( ) {
		auto& settings = get< settings::OpenSettings >( );

		return settings.*g_works = settings.screen( ).install( );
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

	// as Client::shutdown does it: the boards' worker first, as it still runs what the others gave it.
	void TestClient::stop( ) {
		get< Leaderboard >( ).remove( );
		m_client->components( ).remove( stage_t::start, stage_t::display );
	}
}
