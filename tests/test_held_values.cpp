#include "config.h"
#include "settings/held_values.h"
#include "test_support.h"
#include "tests.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		using settings::held_kind_t;
		using settings::HeldValues;

		constexpr HeldValues::holder_t snap{ HeldValues::viewsnap };
		constexpr HeldValues::holder_t action{ 1 };

		// a game's options, whose commands run at the end of a frame, and a client's rows, which change at once.
		struct held_rig_t {
			Config                                               m_config;
			HeldValues                                           m_held;
			std::map< std::string, std::string >                 m_values{ { "sensitivity", "2" }, { "row", "5" } };
			std::vector< std::pair< std::string, std::string > > m_queued;
			bool                                                 m_locked{ };

			held_rig_t( ) {
				m_held.install( m_config, { this, read, send } );
			}

			static bool read( void* context, held_kind_t, const char* name, std::string& text ) {
				text = static_cast< held_rig_t* >( context )->m_values[ name ];
				return true;
			}

			static bool send( void* context, held_kind_t kind, const char* name, const char* text, bool locks ) {
				auto& self = *static_cast< held_rig_t* >( context );

				if( kind == held_kind_t::option )
					self.m_queued.emplace_back( name, text );
				else if( locks && self.m_locked )
					return false;
				else
					self.m_values[ name ] = text;

				return true;
			}

			void frame( bool loading = false ) {
				for( const auto& [ name, text ] : m_queued )
					m_values[ name ] = text;

				m_queued.clear( );
				m_held.frame( loading );
			}

			void frames( ) {
				for( int count = 0; count < 40; ++count )
					frame( );
			}

			void hold( HeldValues::holder_t holder, const char* text, held_kind_t kind = held_kind_t::option,
			           const char* name = "sensitivity" ) {
				const HeldValues::change_t change = m_held.begin( holder, kind, name );
				send( this, kind, name, text, true );
				m_held.end( change, text );
			}

			std::string record( ) const {
				return m_config.text( m_config.find( HeldValues::record_setting ) );
			}

			// what the game's config gets for the option.
			std::string written( ) {
				player_cvars_t held;
				m_held.add_held( held );

				return held.empty( ) ? m_values[ "sensitivity" ] : held[ 0 ].m_text;
			}

			// the option after the next start, which had it at live.
			std::string next_start( const std::string& live ) const {
				held_rig_t next;
				next.m_values[ "sensitivity" ] = live;
				next.m_config.set_text( next.m_config.find( HeldValues::record_setting ), record( ).c_str( ) );
				next.m_held.put_back_record( );
				next.frame( );

				// the game runs its config again, then a level starts.
				next.m_values[ "sensitivity" ] = live;
				next.frame( );
				next.frame( );
				next.m_held.end_record( );

				return next.record( ).empty( ) ? next.m_values[ "sensitivity" ] : "a record left";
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
					expect( rig.m_values[ "sensitivity" ] == ( leaves == second ? "0.5" : "1" ) );
					expect( rig.written( ) == "2" && rig.next_start( rig.m_values[ "sensitivity" ] ) == "2" );

					rig.m_held.release( leaves == snap ? action : snap );
					expect( rig.written( ) == "2" );
					rig.frame( );
					expect( rig.m_values[ "sensitivity" ] == "2" && rig.record( ).empty( ) );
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
			rig.m_values[ "sensitivity" ] = "3";
			expect( rig.written( ) == "3" && rig.record( ).empty( ) );

			rig.m_held.release( action );
			rig.frames( );
			expect( rig.m_values[ "sensitivity" ] == "3" );

			// one made after a crash, without the client, too.
			rig.hold( action, "1" );
			rig.frame( );
			expect( rig.next_start( "4" ) == "4" );

			// a snap over it goes back to it.
			rig.m_values[ "sensitivity" ] = "6";
			rig.hold( snap, "0.5" );
			rig.frame( );
			expect( rig.m_held.without( snap, held_kind_t::option, "sensitivity" ) == "6" );
			rig.m_held.release( snap );
			rig.frame( );
			expect( rig.m_values[ "sensitivity" ] == "6" );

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
			expect( rig.written( ) == "2" && rig.m_values[ "sensitivity" ] == "0.25" );

			// a load resets it.
			rig.frame( true );
			rig.m_values[ "sensitivity" ] = "9";
			rig.frames( );
			expect( rig.written( ) == "2" );

			// a change after that is the player's again.
			rig.m_values[ "sensitivity" ] = "3";
			expect( rig.written( ) == "3" );

			return expect.m_passed;
		}

		// a client row goes back at the quit past its lock; one that refused before waits for it.
		bool test_held_rows( ) {
			checks_t   expect;
			held_rig_t rig;

			rig.hold( action, "7", held_kind_t::row, "row" );
			rig.m_locked = true;
			rig.m_held.release( action );
			rig.frames( );
			expect( rig.m_values[ "row" ] == "7" && !rig.record( ).empty( ) );

			rig.m_held.end_rows( );
			expect( rig.m_values[ "row" ] == "5" && rig.record( ).empty( ) );

			return expect.m_passed;
		}

		// a damaged record sets nothing and is gone.
		bool test_damaged_record( ) {
			checks_t   expect;
			held_rig_t rig;

			for( const char* record : { "x", "osensitivity|2", "osensitivity|2|quit;", "xsensitivity|2|1;",
			                            "osensitivity;quit|2|1;", "|||;;;" } ) {
				rig.m_config.set_text( rig.m_config.find( HeldValues::record_setting ), record );
				rig.m_held.put_back_record( );
				rig.frame( );
				expect( rig.m_queued.empty( ) && rig.record( ).empty( ) );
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

	test_table_t held_values_tests( ) noexcept {
		return make_table( tests );
	}
}
