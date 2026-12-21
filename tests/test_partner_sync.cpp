#include "cm/cm_finish.h"
#include "display_format.h"
#include "hud/partner_sync.h"
#include "tests.h"

#include <cstdio>
#include <cstring>

// the recorded partner's sync (#1429): meeting point names, the level's log
// of meeting points and waits, and the run-finished panel's rows from it.
namespace p2sr::tests {
	namespace {
		using partner_sync::kind_t;
		using partner_sync::wait_t;

		bool test_meeting_label( ) {
			char one[ 24 ], second[ 24 ], exit[ 24 ];
			partner_sync::meeting_label( meetings::kind_t::airlock, 1, 1, one, sizeof( one ) );
			partner_sync::meeting_label( meetings::kind_t::airlock, 2, 3, second, sizeof( second ) );
			partner_sync::meeting_label( meetings::kind_t::exit, 1, 1, exit, sizeof( exit ) );
			const bool ok = std::strcmp( one, "Airlock" ) == 0 && std::strcmp( second, "Airlock 2" ) == 0 && std::strcmp( exit, "Exit" ) == 0;
			if( !ok )
				std::printf( "    labels: %s, %s, %s\n", one, second, exit );
			return ok;
		}

		// a level starts the log over; a meeting point met again (a retry)
		// drops it and those after; short waits are left out; a rewind
		// drops what came after our run's time.
		bool test_log( ) {
			partner_sync::log_t log{ };
			partner_sync::record( log, { kind_t::meeting, 0, "Old", 100, 90 } );
			partner_sync::record( log, { kind_t::level, 0, nullptr, 0, 0, { }, true } );
			const bool started = log.m_meeting_count == 0 && log.m_orange;

			partner_sync::record( log, { kind_t::waited, 0, nullptr, 30, 150, wait_t::portal } );
			partner_sync::record( log, { kind_t::waited, 0, nullptr, partner_sync::min_wait_ticks - 1, 160, wait_t::door } );
			partner_sync::record( log, { kind_t::meeting, 0, "Airlock", 260, 236 } );
			partner_sync::record( log, { kind_t::meeting, 1, "Exit", 489, 501 } );
			const bool kept = log.m_wait_count == 1 && log.m_meeting_count == 2 && std::strcmp( log.m_meetings[ 1 ].m_name, "Exit" ) == 0;

			partner_sync::record( log, { kind_t::meeting, 0, "Airlock", 250, 236 } );
			const bool retried = log.m_meeting_count == 1 && log.m_meetings[ 0 ].m_ticks == 250;

			partner_sync::record( log, { kind_t::rewind, 0, nullptr, 100 } );
			const bool rewound = log.m_meeting_count == 0 && log.m_wait_count == 0;
			if( !( started && kept && retried && rewound ) )
				std::printf( "    log: started %d kept %d retried %d rewound %d\n", started, kept, retried, rewound );
			return started && kept && retried && rewound;
		}

		// the Splits tab's meeting points: the delta to the recording's runner
		// coloured as a split's, a dash without the recording's time, and each
		// wait as a pill under the first meeting point after it.
		bool test_finish_rows( ) {
			partner_sync::log_t log{ };
			partner_sync::record( log, { kind_t::level, 0, nullptr, 0, 0, { }, true } );
			partner_sync::record( log, { kind_t::waited, 0, nullptr, 30, 150, wait_t::portal } );
			partner_sync::record( log, { kind_t::meeting, 0, "Airlock", 260, 236 } );
			partner_sync::record( log, { kind_t::waited, 0, nullptr, 18, 400, wait_t::press } );
			partner_sync::record( log, { kind_t::meeting, 1, "Exit", 489, 501 } );
			partner_sync::record( log, { kind_t::meeting, 2, "Airlock 2", 600, no_time } );

			cm::finish_input_t input{ };
			input.m_map          = "mp_coop_doors";
			input.m_ticks        = 620;
			input.m_previous_pb  = no_time;
			input.m_partner_sync = &log;
			static cm::finish_view_t view{ };
			cm::build_finish( input, view );

			const cm::finish_meeting_t& airlock = view.m_meetings[ 0 ];
			const cm::finish_meeting_t& exit    = view.m_meetings[ 1 ];
			const cm::finish_meeting_t& unknown = view.m_meetings[ 2 ];
			const bool                  rows    = view.m_meeting_count == 3 && view.m_partner_orange;
			const bool                  behind  = std::strcmp( airlock.m_delta, "+0.40" ) == 0 && airlock.m_behind && !airlock.m_ahead && std::strcmp( airlock.m_time, "4.33" ) == 0 &&
			                    std::strcmp( airlock.m_recording, "3.93" ) == 0;
			const bool ahead   = std::strcmp( exit.m_delta, "-0.20" ) == 0 && exit.m_ahead && !exit.m_behind;
			const bool missing = !unknown.m_compared && !unknown.m_ahead && !unknown.m_behind && std::strcmp( unknown.m_recording, display::missing_text ) == 0;
			const bool pills   = airlock.m_has_wait[ 0 ] && !airlock.m_has_wait[ 1 ] && std::strcmp( airlock.m_waits[ 0 ], "Portal 0.50" ) == 0 && exit.m_has_wait[ 0 ] &&
			                   std::strcmp( exit.m_waits[ 0 ], "Press 0.30" ) == 0 && !unknown.m_has_wait[ 0 ];

			input.m_partner_sync = nullptr;
			cm::build_finish( input, view );
			const bool none = view.m_meeting_count == 0;
			if( !( rows && behind && ahead && missing && pills && none ) )
				std::printf( "    finish rows: rows %d behind %d (%s %s %s) ahead %d (%s) missing %d pills %d (%s) none %d\n", rows, behind, airlock.m_delta, airlock.m_time,
				             airlock.m_recording, ahead, exit.m_delta, missing, pills, airlock.m_waits[ 0 ], none );
			return rows && behind && ahead && missing && pills && none;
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
			};
			for( const auto& stand : stands )
				ok = ok && std::strcmp( partner_sync::stands_for( stand.m_wait ), stand.m_cue ) == 0;
			return ok && !partner_sync::stands_for( wait_t::press );
		}

		constexpr test_t tests[]{
		    { "partner sync words", test_words },
		    { "partner sync meeting label", test_meeting_label },
		    { "partner sync log", test_log },
		    { "partner sync finish rows", test_finish_rows },
		};
	}

	test_table_t partner_sync_tests( ) noexcept {
		return make_table( tests );
	}
}
