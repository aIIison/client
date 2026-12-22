#include "cm/cm_finish.h"
#include "hud/partner_sync.h"
#include "tests.h"

#include <cstdio>
#include <cstring>

// the recorded partner's sync (#1429): its words, the level's log of waits,
// and the run-finished panel's rows from it.
namespace p2sr::tests {
	namespace {
		using partner_sync::kind_t;
		using partner_sync::wait_t;

		// a level starts the log over; short waits are left out; a rewind drops
		// what came after our run's time; a full log keeps its first waits.
		bool test_log( ) {
			partner_sync::log_t log{ };
			const auto          waited = [ & ]( std::int32_t ticks, std::int32_t at, wait_t wait ) {
                partner_sync::record( log, { kind_t::waited, 0, nullptr, ticks, at, wait } );
			};
			waited( 30, 100, wait_t::press );
			partner_sync::record( log, { kind_t::level } );
			const bool started = log.m_wait_count == 0;

			waited( 30, 150, wait_t::portal );
			waited( partner_sync::min_wait_ticks - 1, 160, wait_t::door );
			waited( 18, 400, wait_t::press );
			const bool kept = log.m_wait_count == 2 && log.m_waits[ 1 ].m_wait == wait_t::press && log.m_waits[ 1 ].m_at == 400;

			partner_sync::record( log, { kind_t::rewind, 0, nullptr, 399 } );
			const bool rewound = log.m_wait_count == 1 && log.m_waits[ 0 ].m_wait == wait_t::portal;

			for( std::int32_t more = 0; more < 20; ++more )
				waited( 30, 500 + more, wait_t::door );
			const bool full = log.m_wait_count == partner_sync::max_waits && log.m_waits[ partner_sync::max_waits - 1 ].m_at == 500 + 14;
			if( !( started && kept && rewound && full ) )
				std::printf( "    log: started %d kept %d rewound %d full %d\n", started, kept, rewound, full );
			return started && kept && rewound && full;
		}

		// the Splits tab's rows: each wait in order, what for, our run's time
		// when it was over and how long it was.
		bool test_finish_rows( ) {
			partner_sync::log_t log{ };
			partner_sync::record( log, { kind_t::waited, 0, nullptr, 30, 150, wait_t::portal } );
			partner_sync::record( log, { kind_t::waited, 0, nullptr, 18, 400, wait_t::come_through } );

			cm::finish_input_t input{ };
			input.m_map          = "mp_coop_doors";
			input.m_ticks        = 620;
			input.m_previous_pb  = no_time;
			input.m_partner_sync = &log;
			static cm::finish_view_t view{ };
			cm::build_finish( input, view );

			const auto is = []( const cm::finish_wait_t& row, const char* name, const char* time, const char* waited ) {
				return std::strcmp( row.m_name, name ) == 0 && std::strcmp( row.m_time, time ) == 0 && std::strcmp( row.m_waited, waited ) == 0;
			};
			const bool rows = view.m_wait_count == 2 && is( view.m_waits[ 0 ], "Portal", "2.50", "0.50" ) && is( view.m_waits[ 1 ], "Hold", "6.66", "0.30" );
			if( !rows )
				std::printf( "    finish rows: %zu, %s %s %s\n", view.m_wait_count, view.m_waits[ 0 ].m_name, view.m_waits[ 0 ].m_time, view.m_waits[ 0 ].m_waited );

			input.m_partner_sync = nullptr;
			cm::build_finish( input, view );
			return rows && view.m_wait_count == 0;
		}

		// the plan's words, by wait: the cue and status line, the pill of a
		// wait that ended (only the hold reads otherwise) and the finish row's name.
		bool test_words( ) {
			const struct {
				wait_t      m_wait;
				const char* m_cue;
				const char* m_pill;
				const char* m_name;
			} words[]{
			    { wait_t::portal, "for your portal", "for your portal", "Portal" },
			    { wait_t::door, "for the door", "for the door", "Door" },
			    { wait_t::fizzler, "for the fizzler", "for the fizzler", "Fizzler" },
			    { wait_t::press, "for your press", "for your press", "Press" },
			    { wait_t::object, "for the cube", "for the cube", "Object" },
			    { wait_t::join, "for you", "for you", "Join" },
			    { wait_t::contact, "for you to get in place", "for you to get in place", "Position" },
			    { wait_t::come_through, "for you to come through", "to let you through", "Hold" },
			    { wait_t::pass, "for you to pass", "for you to pass", "Pass" },
			    { wait_t::bridge, "for your bridge", "for your bridge", "Bridge" },
			    { wait_t::funnel, "for your funnel", "for your funnel", "Funnel" },
			    { wait_t::gel, "for the gel", "for the gel", "Gel" },
			    { wait_t::way, "for you to move", "for you to move", "In the way" },
			    { wait_t::blocked, "for the bridge to go", "for the bridge to go", "Bridge" },
			    { wait_t::floor, "for a floor", "for a floor", "Floor" },
			    { wait_t::jump, "for your jump", "for your jump", "Jump" },
			};
			bool ok = true;
			for( const auto& word : words ) {
				const bool same = std::strcmp( partner_sync::waits_for( word.m_wait ), word.m_cue ) == 0 && std::strcmp( partner_sync::waited_for( word.m_wait ), word.m_pill ) == 0 &&
				                  std::strcmp( partner_sync::wait_name( word.m_wait ), word.m_name ) == 0;
				if( !same )
					std::printf( "    words: %s\n", word.m_name );
				ok = ok && same;
			}
			const struct {
				wait_t      m_wait;
				const char* m_cue;
			} stands[]{
			    { wait_t::portal, "Partner waits for your portals" },
			    { wait_t::way, "You are in the partner's way" },
			    { wait_t::door, "Partner waits at a shut door" },
			    { wait_t::blocked, "A bridge is in the partner's way" },
			    { wait_t::floor, "Partner has nothing to stand on" },
			    { wait_t::funnel, "Partner waits for the funnel" },
			    { wait_t::contact, "Partner waits for you to be in place" },
			    { wait_t::come_through, "Partner keeps this for you" },
			    { wait_t::jump, "Partner waits for your jump" },
			};
			for( const auto& stand : stands )
				ok = ok && std::strcmp( partner_sync::stands_for( stand.m_wait ), stand.m_cue ) == 0;
			for( const wait_t wait : { wait_t::portal, wait_t::way, wait_t::door, wait_t::blocked, wait_t::floor, wait_t::funnel } )
				ok = ok && partner_sync::fell_for( wait ) && std::strncmp( partner_sync::fell_for( wait ), "Partner fell: ", 14 ) == 0;
			return ok && !partner_sync::stands_for( wait_t::press ) && !partner_sync::fell_for( wait_t::press );
		}

		constexpr test_t tests[]{
		    { "partner sync words", test_words },
		    { "partner sync log", test_log },
		    { "partner sync finish rows", test_finish_rows },
		};
	}

	test_table_t partner_sync_tests( ) noexcept {
		return make_table( tests );
	}
}
