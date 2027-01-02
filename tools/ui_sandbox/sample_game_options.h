#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "client.h"
#include "game_options/game_options_screen.h"

// the game's options and Keys & mouse in Settings over a made-up game, its cvars and a config.cfg's
// worth of binds. edits change the made-up game; the menu sounds' rows change the sandbox's own settings.
namespace p2sr::sandbox {
	class SampleGameOptions {
	public:
		SampleGameOptions( Client& client, tests::FakeGame& game );
		~SampleGameOptions( );
		SampleGameOptions( const SampleGameOptions& )            = delete;
		SampleGameOptions& operator=( const SampleGameOptions& ) = delete;

		// the settings screen is installed already; this adds the page.
		bool start( );

		// the menu sounds' rows are commands of the client, which the made-up game doesn't know.
		void frame( );

		// the rows before a page opened, as the client makes them once the
		// main menu shows (GameOptionsScreen::fill).
		void fill( ) {
			m_screen.fill( );
		}

		// a Settings row's bind from its menu, as the client hands it over.
		bool capture_setting_bind( const char* command ) {
			return m_screen.capture_setting_bind( command );
		}

		// a bind of the made-up game's config.cfg, on top of the sample's own.
		void add_bind( const char* key, const char* command );

		game_options::GameOptionsScreen& screen( ) noexcept {
			return m_screen;
		}

	private:
		// start's steps.
		void set_sample_variables( );
		void set_sample_binds( );

		Client&                          m_client;
		tests::FakeGame&                 m_game;
		game_options::GameOptionsScreen& m_screen;
	};
}
