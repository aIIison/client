#include "callback.h"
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
		struct checklist_test_t {
			Ui                                                          m_ui;
			Config                                                      m_config;
			std::array< menu::checklist_state_t, checklist_step_count > m_states{ };
			std::string                                                 m_asked;
			menu::RunnerChecklist                                       m_checklist;

			menu::checklist_state_t state( checklist_step_t step ) const {
				return m_states[ place( step ) ];
			}

			void act( checklist_step_t step ) {
				m_asked += std::to_string( place( step ) ) + " ";
			}

			std::string restart_keys( ) const {
				return "R";
			}

			bool install( ) {
				// the lines with a button.
				for( checklist_step_t step : { checklist_step_t::sar, checklist_step_t::livesplit,
				                               checklist_step_t::auto_submit, checklist_step_t::hud } )
					m_states[ place( step ) ].m_button = "Open";

				m_config.add( { speedrun::name_setting, "client", "Leaderboards", "Your speedrun.com name", "",
				                setting_type_t::text, 0.0, 0.0, 0.0, "" } );

				menu::RunnerChecklist::sources_t sources{ };
				sources.m_ui           = &m_ui;
				sources.m_config       = &m_config;
				sources.m_state        = member_callback< &checklist_test_t::state >;
				sources.m_act          = member_callback< &checklist_test_t::act >;
				sources.m_restart_keys = member_callback< &checklist_test_t::restart_keys >;
				sources.m_context      = this;

				return m_checklist.install( sources );
			}

			bool picked( checklist_step_t step ) const {
				return m_checklist.picked( ) == place( step );
			}
		};

		// the first start: it opens at the first line that is pressed, and is remembered.
		bool test_checklist_opens( ) {
			checklist_test_t test;
			if( !test.install( ) || test.m_checklist.shown_before( ) )
				return false;

			const bool opened = test.m_checklist.open( ) && test.m_checklist.showing( );
			const bool first  = test.picked( checklist_step_t::sar );

			test.m_checklist.key( ui_key::escape );
			const bool closed = !test.m_checklist.showing( ) && test.m_checklist.shown_before( );

			// it can be opened again, past what is done or isn't for this player.
			test.m_states[ place( checklist_step_t::sar ) ].m_there      = false;
			test.m_states[ place( checklist_step_t::livesplit ) ].m_done = true;

			const bool again = test.m_checklist.open( ) && test.picked( checklist_step_t::auto_submit );

			// the HUD's editor brings it back at its own line, not at one that was skipped before it.
			test.m_checklist.close( );
			test.m_states[ place( checklist_step_t::hud ) ].m_done = true;

			const bool back = test.m_checklist.open( place( checklist_step_t::hud ) ) &&
			                  test.m_checklist.picked( ) == checklist_step_count;

			return opened && first && closed && again && back;
		}

		// Down skips a line, Up goes back, Enter does it, and Enter at Done closes.
		bool test_checklist_keys( ) {
			checklist_test_t test;
			if( !test.install( ) || !test.m_checklist.open( ) )
				return false;

			// nothing above the first line that is pressed.
			test.m_checklist.key( ui_key::up );
			const bool top = test.picked( checklist_step_t::sar );

			test.m_checklist.key( ui_key::enter );
			test.m_checklist.key( ui_key::down );
			test.m_checklist.key( ui_key::enter );
			const bool did = test.m_asked == "1 2 ";

			for( int press = 0; press < 5; ++press )
				test.m_checklist.key( ui_key::down );

			const bool at_done = test.m_checklist.picked( ) == checklist_step_count;

			test.m_checklist.key( ui_key::up );
			const bool back = test.picked( checklist_step_t::hud );

			test.m_checklist.key( ui_key::down );
			test.m_checklist.key( ui_key::enter );

			return top && did && at_done && back && !test.m_checklist.showing( );
		}

		// a line that gets done hands on to the next open one; one that was done before doesn't.
		bool test_checklist_moves_on( ) {
			checklist_test_t test;
			if( !test.install( ) || !test.m_checklist.open( ) )
				return false;

			test.m_states[ place( checklist_step_t::livesplit ) ].m_done = true;
			test.m_checklist.refresh( );
			const bool other_line = test.picked( checklist_step_t::sar );

			test.m_states[ place( checklist_step_t::sar ) ].m_done = true;
			test.m_checklist.refresh( );
			const bool moved = test.picked( checklist_step_t::auto_submit ) &&
			                   test.m_checklist.line( checklist_step_t::sar ).m_done;

			// one that has nothing to press for a while keeps its place, and hands on once it is done.
			test.m_states[ place( checklist_step_t::auto_submit ) ].m_button = "";
			test.m_checklist.refresh( );
			const bool waits = test.picked( checklist_step_t::auto_submit );

			test.m_states[ place( checklist_step_t::auto_submit ) ].m_done = true;
			test.m_checklist.refresh( );
			const bool linked = test.picked( checklist_step_t::speedrun_name );

			// back on a done line, it stays there.
			test.m_checklist.pick( place( checklist_step_t::sar ) );
			test.m_checklist.refresh( );

			return other_line && moved && waits && linked && test.picked( checklist_step_t::sar );
		}

		// the name typed in its line is the setting's; an empty one or a cancelled edit changes nothing.
		bool test_checklist_name( ) {
			checklist_test_t test;
			if( !test.install( ) || !test.m_checklist.open( ) )
				return false;

			const setting_id_t name = test.m_config.find( speedrun::name_setting );

			test.m_checklist.pick( place( checklist_step_t::speedrun_name ) );
			test.m_checklist.set_name( "  a runner " );
			const bool set = std::strcmp( test.m_config.text( name ), "a runner" ) == 0 &&
			                 test.picked( checklist_step_t::hud );

			test.m_checklist.pick( place( checklist_step_t::speedrun_name ) );
			test.m_checklist.set_name( "" );
			const bool kept = std::strcmp( test.m_config.text( name ), "a runner" ) == 0 &&
			                  test.picked( checklist_step_t::speedrun_name );

			// its line isn't an action of the client's.
			test.m_checklist.key( ui_key::enter );

			return set && kept && test.m_asked.empty( );
		}

		constexpr test_t tests[]{
		    { "checklist opens", test_checklist_opens },
		    { "checklist keys", test_checklist_keys },
		    { "checklist moves on", test_checklist_moves_on },
		    { "checklist name", test_checklist_name },
		};
	}

	test_table_t runner_checklist_tests( ) noexcept {
		return make_table( tests );
	}
}
