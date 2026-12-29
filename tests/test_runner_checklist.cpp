#include "config.h"
#include "fullgame/speedrun_board.h"
#include "menus/runner_checklist.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		using menu::checklist_step_count;
		using menu::checklist_step_t;

		constexpr std::size_t place( checklist_step_t step ) noexcept {
			return static_cast< std::size_t >( step );
		}

		// a checklist whose lines stand as a test says, and what it was asked to do.
		struct checklist_test_t : menu::RunnerChecklist {
			Events                                                      m_events;
			Ui                                                          m_ui;
			Config                                                      m_config;
			std::array< menu::checklist_state_t, checklist_step_count > m_states{ };
			std::string                                                 m_asked;

			~checklist_test_t( ) override {
				remove( );
			}

			bool start( ) {
				// the lines with a button.
				for( checklist_step_t step : { checklist_step_t::sar, checklist_step_t::livesplit,
				                               checklist_step_t::auto_submit, checklist_step_t::hud } )
					m_states[ place( step ) ].m_button = "Open";

				m_config.add( { speedrun::name_setting, "client", "Leaderboards", "Your speedrun.com name", "",
				                setting_type_t::text, 0.0, 0.0, 0.0, "" } );

				use( { &m_events, &m_config, nullptr, &m_ui } );
				install( );
				return problem( ).empty( );
			}

			bool at( checklist_step_t step ) const {
				return picked( ) == place( step );
			}

			// -- what it asks the client --

			void add_settings_row( ) override {
			}

			bool opens_by_itself( ) const override {
				return false;
			}

			void look_for_setup( ) override {
			}

			menu::checklist_state_t state_of( checklist_step_t step ) override {
				return m_states[ place( step ) ];
			}

			void act( checklist_step_t step ) override {
				m_asked += std::to_string( place( step ) ) + " ";
			}

			std::string restart_keys( ) const override {
				return "R";
			}
		};

		// the first start: it opens at the first line that is pressed, and is remembered.
		bool test_checklist_opens( ) {
			checklist_test_t test;
			if( !test.start( ) || test.shown_before( ) )
				return false;

			const bool opened = test.open( ) && test.showing( );
			const bool first  = test.at( checklist_step_t::sar );

			test.key( ui_key::escape );
			const bool closed = !test.showing( ) && test.shown_before( );

			// it can be opened again, past what is done or isn't for this player.
			test.m_states[ place( checklist_step_t::sar ) ].m_there      = false;
			test.m_states[ place( checklist_step_t::livesplit ) ].m_done = true;

			const bool again = test.open( ) && test.at( checklist_step_t::auto_submit );

			// the HUD's editor brings it back at its own line, not at one that was skipped before it.
			test.pick( place( checklist_step_t::hud ) );
			test.step_aside( );
			test.m_states[ place( checklist_step_t::hud ) ].m_done = true;

			const bool aside = !test.showing( );
			test.come_back( );
			const bool back = aside && test.showing( ) && test.picked( ) == checklist_step_count;

			return opened && first && closed && again && back;
		}

		// Down skips a line, Up goes back, Enter does it, and Enter at Done closes.
		bool test_checklist_keys( ) {
			checklist_test_t test;
			if( !test.start( ) || !test.open( ) )
				return false;

			// nothing above the first line that is pressed.
			test.key( ui_key::up );
			const bool top = test.at( checklist_step_t::sar );

			test.key( ui_key::enter );
			test.key( ui_key::down );
			test.key( ui_key::enter );
			const bool did = test.m_asked == "1 2 ";

			for( int press = 0; press < 5; ++press )
				test.key( ui_key::down );

			const bool at_done = test.picked( ) == checklist_step_count;

			test.key( ui_key::up );
			const bool back = test.at( checklist_step_t::hud );

			test.key( ui_key::down );
			test.key( ui_key::enter );

			return top && did && at_done && back && !test.showing( );
		}

		// a line that gets done hands on to the next open one; one that was done before doesn't.
		bool test_checklist_moves_on( ) {
			checklist_test_t test;
			if( !test.start( ) || !test.open( ) )
				return false;

			test.m_states[ place( checklist_step_t::livesplit ) ].m_done = true;
			test.refresh( );
			const bool other_line = test.at( checklist_step_t::sar );

			test.m_states[ place( checklist_step_t::sar ) ].m_done = true;
			test.refresh( );
			const bool moved = test.at( checklist_step_t::auto_submit ) &&
			                   test.line( checklist_step_t::sar ).m_done;

			// one that has nothing to press for a while keeps its place, and hands on once it is done.
			test.m_states[ place( checklist_step_t::auto_submit ) ].m_button = "";
			test.refresh( );
			const bool waits = test.at( checklist_step_t::auto_submit );

			test.m_states[ place( checklist_step_t::auto_submit ) ].m_done = true;
			test.refresh( );
			const bool linked = test.at( checklist_step_t::speedrun_name );

			// back on a done line, it stays there.
			test.pick( place( checklist_step_t::sar ) );
			test.refresh( );

			return other_line && moved && waits && linked && test.at( checklist_step_t::sar );
		}

		// the name typed in its line is the setting's; an empty one or a cancelled edit changes nothing.
		bool test_checklist_name( ) {
			checklist_test_t test;
			if( !test.start( ) || !test.open( ) )
				return false;

			const setting_id_t name = test.m_config.find( speedrun::name_setting );

			test.pick( place( checklist_step_t::speedrun_name ) );
			test.set_name( "  a runner " );
			const bool set = std::strcmp( test.m_config.text( name ), "a runner" ) == 0 &&
			                 test.at( checklist_step_t::hud );

			test.pick( place( checklist_step_t::speedrun_name ) );
			test.set_name( "" );
			const bool kept = std::strcmp( test.m_config.text( name ), "a runner" ) == 0 &&
			                  test.at( checklist_step_t::speedrun_name );

			// its line isn't an action of the client's.
			test.key( ui_key::enter );

			return set && kept && test.m_asked.empty( );
		}

		constexpr test_t tests[]{
		    { "checklist opens", test_checklist_opens },
		    { "checklist keys", test_checklist_keys },
		    { "checklist moves on", test_checklist_moves_on },
		    { "checklist name", test_checklist_name },
		};
	}

	const add_tests_t add{ tests };
}
