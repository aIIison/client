#pragma once

#include "client.h"
#include "fake_game.h"

#include <initializer_list>
#include <memory>
#include <string>

namespace p2sr::tests {
	// a client with a game of its own, for a test of one class or a few. it never starts, so only what start( ) names is in
	// it; the rest is there for get( ), but not installed.
	class TestClient {
	public:
		~TestClient( );
		TestClient( );
		TestClient( const TestClient& )            = delete;
		TestClient& operator=( const TestClient& ) = delete;

		// before start( ): the player's folder, and that the client was started for a scripted test or in safe mode.
		void set_user_data( const char* folder );
		void set_test_mode( );
		void set_safe_mode( );

		// before start( ): Settings as it is where the UI can draw. here it can't, so its own install( ) would fail.
		bool start_settings( );

		// puts these in, in this order, and every feature follows its row: start< Timer, Ghost >( ). before the first frame.
		// false when one of them couldn't; the client's errors( ) say why.
		template < typename... components_t >
		bool start( ) {
			return start( { &get< components_t >( )... } );
		}

		// one frame with the game as it is now. the first one is also each component's first_frame( ).
		void frame( );

		// takes them out, the last one first. the end of the test does it too.
		void stop( );

		FakeGame& game( ) noexcept {
			return m_game;
		}

		// every toast the player got, each with a line's end.
		const std::string& toasts( ) const noexcept {
			return m_toasts;
		}

		// the mode, the rows, the errors.
		Client& client( ) noexcept {
			return *m_client;
		}

		Events& events( ) noexcept {
			return m_client->events( );
		}

		Config& config( ) noexcept {
			return m_client->config( );
		}

		Store& store( ) noexcept {
			return m_client->store( );
		}

		Ui& ui( ) noexcept {
			return m_client->ui( );
		}

		template < typename component_t >
		component_t& get( ) const {
			return m_client->get< component_t >( );
		}

	private:
		bool start( std::initializer_list< Component* > components );

		std::unique_ptr< Client > m_client{ std::make_unique< Client >( ) };  // half a megabyte, too much for a stack
		FakeGame                  m_game;
		std::string               m_toasts;
		bool                      m_ran{ };  // the first frame was
	};
}
