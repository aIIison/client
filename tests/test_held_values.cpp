#include "config.h"
#include "events.h"
#include "fake_game/test_client.h"
#include "settings/held_values.h"
#include "settings/open_settings.h"
#include "test_support.h"
#include "tests.h"

#include <cstddef>
#include <string>

namespace p2sr::tests {
	namespace {
		using settings::held_kind_t;
		using settings::HeldValues;

		constexpr HeldValues::holder_t snap{ HeldValues::viewsnap };
		constexpr HeldValues::holder_t action{ 1 };

		// a game's option, whose commands run at the end of a frame, and a client's row, which changes at once. the client
		// starts with what the last game left.
		struct held_rig_t {
			TestClient   m_client;
			FakeGame&    m_game{ m_client.game( ) };
			Config&      m_config{ m_client.config( ) };
			HeldValues&  m_held{ m_client.get< HeldValues >( ) };
			std::string& m_sensitivity{ m_game.m_variables[ "sensitivity" ] };
			setting_id_t m_row{ };
			bool         m_locked{ };

			explicit held_rig_t( const char* sensitivity = "2", const std::string& left = "" ) {
				m_sensitivity = sensitivity;
				m_row         = m_config.add( { "row", "client", "Test", "Row", "", setting_type_t::integer, 5.0, 0.0,
				                                9.0, nullptr } );
				m_client.get< settings::OpenSettings >( ).screen( ).set_row_state( &row_locked, this );

				m_client.start< HeldValues >( );
				m_config.set_text( m_config.find( HeldValues::record_setting ), left.c_str( ) );
				m_client.frame( );
			}

			static bool row_locked( void* context, setting_id_t, char*, std::size_t ) {
				return static_cast< const held_rig_t* >( context )->m_locked;
			}

			void frame( bool loading = false ) {
				m_game.run_commands( );
				m_game.m_state.m_loading = loading;
				m_client.frame( );
			}

			void frames( ) {
				for( int count = 0; count < 40; ++count )
					frame( );
			}

			void hold( HeldValues::holder_t holder, const char* text ) {
				const HeldValues::change_t change = m_held.begin( holder, held_kind_t::option, "sensitivity" );
				m_client.client( ).run_command( ( std::string{ "sensitivity " } + text ).c_str( ) );
				m_held.end( change, text );
			}

			void hold_row( HeldValues::holder_t holder, int value ) {
				const HeldValues::change_t change = m_held.begin( holder, held_kind_t::row, "row" );
				m_config.set_integer( m_row, value );
				m_held.end( change, std::to_string( value ) );
			}

			std::string record( ) const {
				return m_config.text( m_config.find( HeldValues::record_setting ) );
			}

			// what the game's config gets for the option.
			std::string written( ) {
				player_cvars_t held;
				m_held.add_held( held );

				return held.empty( ) ? m_sensitivity : held[ 0 ].m_text;
			}

			// the option after the next start, which had it at live.
			std::string next_start( const std::string& live ) const {
				held_rig_t next{ live.c_str( ), record( ) };
				next.frame( );

				// the game runs its config again, then a level starts.
				next.m_sensitivity = live;
				next.frame( );
				next.frame( );
				next.m_client.events( ).dispatch( level_start_event_t{ "sp_a1_intro3", 0 } );

				return next.record( ).empty( ) ? next.m_sensitivity : "a record left";
			}
		};

		// a snap and an action on one option, whoever is first and whoever lets go first.
		bool test_two_holders( ) {
			checks_t expect;

			for( const HeldValues::holder_t first : { snap, action } ) {
				const HeldValues::holder_t second = first == snap ? action : snap;

				for( const HeldValues::holder_t leaves : { snap, action } ) {
					held_rig_t rig;
					rig.hold( first, "0.5" );
					rig.frame( );
					rig.hold( second, "1" );
					rig.frames( );

					// a crash or a quit now: the config gets the player's; without the writer's hook it gets the
					// held one, which the next start puts back.
					expect( rig.written( ) == "2" && rig.next_start( "2" ) == "2" );
					rig.m_held.end_rows( );
					expect( rig.next_start( "1" ) == "2" );

					// the one that is left has its value in the game.
					rig.m_held.release( leaves );
					rig.frames( );
					expect( rig.m_sensitivity == ( leaves == second ? "0.5" : "1" ) );
					expect( rig.written( ) == "2" && rig.next_start( rig.m_sensitivity ) == "2" );

					rig.m_held.release( leaves == snap ? action : snap );
					expect( rig.written( ) == "2" );
					rig.frame( );
					expect( rig.m_sensitivity == "2" && rig.record( ).empty( ) );
				}
			}

			return expect.m_passed;
		}

		// a value nobody here set is the player's: it is written, and nothing goes back over it.
		bool test_players_change( ) {
			checks_t   expect;
			held_rig_t rig;

			rig.hold( action, "1" );
			rig.frames( );
			rig.m_sensitivity = "3";
			expect( rig.written( ) == "3" && rig.record( ).empty( ) );

			rig.m_held.release( action );
			rig.frames( );
			expect( rig.m_sensitivity == "3" );

			// one made after a crash, without the client, too.
			rig.hold( action, "1" );
			rig.frame( );
			expect( rig.next_start( "4" ) == "4" );

			// a snap over it goes back to it.
			rig.m_sensitivity = "6";
			rig.hold( snap, "0.5" );
			rig.frame( );
			expect( rig.m_held.without( snap, held_kind_t::option, "sensitivity" ) == "6" );
			rig.m_held.release( snap );
			rig.frame( );
			expect( rig.m_sensitivity == "6" );

			return expect.m_passed;
		}

		// a hold right after a release, before the console ran it, still knows the player's value; and what a load
		// or the game makes of a held one isn't the player's.
		bool test_queued_and_loads( ) {
			checks_t   expect;
			held_rig_t rig;

			rig.hold( snap, "0.5" );
			rig.frame( );
			rig.m_held.release( snap );
			rig.hold( snap, "0.25" );
			expect( rig.written( ) == "2" );
			rig.frame( );
			expect( rig.written( ) == "2" && rig.m_sensitivity == "0.25" );

			// a load resets it.
			rig.frame( true );
			rig.m_sensitivity = "9";
			rig.frames( );
			expect( rig.written( ) == "2" );

			// a change after that is the player's again.
			rig.m_sensitivity = "3";
			expect( rig.written( ) == "3" );

			return expect.m_passed;
		}

		// a client row goes back at the quit past its lock; one that refused before waits for it.
		bool test_held_rows( ) {
			checks_t   expect;
			held_rig_t rig;

			rig.hold_row( action, 7 );
			rig.m_locked = true;
			rig.m_held.release( action );
			rig.frames( );
			expect( rig.m_config.integer( rig.m_row ) == 7 && !rig.record( ).empty( ) );

			rig.m_held.end_rows( );
			expect( rig.m_config.integer( rig.m_row ) == 5 && rig.record( ).empty( ) );

			return expect.m_passed;
		}

		// a damaged record sets nothing and is gone.
		bool test_damaged_record( ) {
			checks_t expect;

			for( const char* record : { "x", "osensitivity|2", "osensitivity|2|quit;", "xsensitivity|2|1;",
			                            "osensitivity;quit|2|1;", "|||;;;" } ) {
				const held_rig_t rig{ "2", record };
				expect( rig.m_game.m_commands.empty( ) && rig.record( ).empty( ) );
			}

			return expect.m_passed;
		}

		constexpr test_t tests[]{
		    { "held values: two holders", test_two_holders },
		    { "held values: the player's change", test_players_change },
		    { "held values: queued commands and loads", test_queued_and_loads },
		    { "held values: client rows", test_held_rows },
		    { "held values: a damaged record", test_damaged_record },
		};
	}

	const add_tests_t add{ tests };
}
