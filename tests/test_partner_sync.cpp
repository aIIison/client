#include "coop/chat_logic.h"
#include "challenge_mode/cm_finish.h"
#include "recorded_partner/partner_sync.h"
#include "tests.h"

#include <cstdio>
#include <cstring>

// the recorded partner's sync: its words, the level's log of waits,
// and the run-finished panel's rows from it.
namespace p2sr::tests {
	namespace {
		using partner_sync::kind_t;
		using partner_sync::wait_t;

		// a level starts the log over; short waits are left out; a rewind drops
		// what came after our run's time; a full log keeps its first waits.
		bool test_log( ) {
			// an empty log, and a way to note a wait in it.
			partner_sync::log_t log{ };
			const auto          waited = [ & ]( std::int32_t ticks, std::int32_t at, wait_t wait ) {
                partner_sync::record( log, { kind_t::waited, ticks, at, wait } );
			};

			// a new level drops the wait before it.
			waited( 30, 100, wait_t::press );
			partner_sync::record( log, { kind_t::level } );
			const bool started = log.m_wait_count == 0;

			// the wait under the minimum is left out.
			waited( 30, 150, wait_t::portal );
			waited( partner_sync::min_wait_ticks - 1, 160, wait_t::door );
			waited( 18, 400, wait_t::press );
			const bool kept = log.m_wait_count == 2 && log.m_waits[ 1 ].m_wait == wait_t::press &&
			                  log.m_waits[ 1 ].m_at == 400;

			// going back before the second wait drops it.
			partner_sync::record( log, { kind_t::rewind, 399 } );
			const bool rewound = log.m_wait_count == 1 && log.m_waits[ 0 ].m_wait == wait_t::portal;

			// twenty more than fill it.
			for( std::int32_t more = 0; more < 20; ++more )
				waited( 30, 500 + more, wait_t::door );

			const bool full = log.m_wait_count == partner_sync::max_waits &&
			                  log.m_waits[ partner_sync::max_waits - 1 ].m_at == 500 + 14;
			if( !( started && kept && rewound && full ) )
				std::printf( "    log: started %d kept %d rewound %d full %d\n", started, kept, rewound, full );

			return started && kept && rewound && full;
		}

		// the Splits tab's rows: each wait in order, what for, our run's time
		// when it was over and how long it was.
		bool test_finish_rows( ) {
			// two waits of this level.
			partner_sync::log_t log{ };
			partner_sync::record( log, { kind_t::waited, 30, 150, wait_t::portal } );
			partner_sync::record( log, { kind_t::waited, 18, 400, wait_t::come_through } );

			// the finish panel is built with them.
			cm::finish_input_t input{ };
			input.m_map          = "mp_coop_doors";
			input.m_ticks        = 620;
			input.m_previous_pb  = no_time;
			input.m_partner_sync = &log;
			static cm::finish_view_t view{ };
			cm::build_finish( input, view );

			// one row each, in order.
			const auto is = []( const cm::finish_wait_t& row, const char* name, const char* time, const char* waited ) {
				return std::strcmp( row.m_name, name ) == 0 && std::strcmp( row.m_time, time ) == 0 &&
				       std::strcmp( row.m_waited, waited ) == 0;
			};

			const bool rows = view.m_wait_count == 2 && is( view.m_waits[ 0 ], "Portal", "2.50", "0.50" ) &&
			                  is( view.m_waits[ 1 ], "Hold", "6.66", "0.30" );
			if( !rows )
				std::printf( "    finish rows: %zu, %s %s %s\n", view.m_wait_count, view.m_waits[ 0 ].m_name,
				             view.m_waits[ 0 ].m_time, view.m_waits[ 0 ].m_waited );

			// without a log there are no rows.
			input.m_partner_sync = nullptr;
			cm::build_finish( input, view );

			return rows && view.m_wait_count == 0;
		}

		// every wait has its line and the finish row's name; a fall has one for
		// what the partner falls for.
		bool test_words( ) {
			// what each wait says and is called.
			const struct {
				wait_t      m_wait;
				const char* m_line;
				const char* m_fell;
				const char* m_name;
			} words[]{
			    { wait_t::portal, "Waiting for your portals", "Fell, no portals", "Portal" },
			    { wait_t::door, "Waiting for the door", "Fell, the door was shut", "Door" },
			    { wait_t::fizzler, "Waiting for the fizzler", nullptr, "Fizzler" },
			    { wait_t::press, "Waiting for your press", nullptr, "Press" },
			    { wait_t::object, "Waiting for the cube", nullptr, "Object" },
			    { wait_t::contact, "Waiting for you to get in place", nullptr, "Position" },
			    { wait_t::come_through, "Keeping this for you", nullptr, "Hold" },
			    { wait_t::pass, "Waiting for you to pass", nullptr, "Pass" },
			    { wait_t::bridge, "Waiting for your bridge", nullptr, "Bridge" },
			    { wait_t::funnel, "Waiting for the funnel", "Fell, no funnel", "Funnel" },
			    { wait_t::gel, "Waiting for the gel", nullptr, "Gel" },
			    { wait_t::way, "You're in my way", "Fell, you were in my way", "In the way" },
			    { wait_t::blocked, "A bridge is in my way", "Fell, a bridge was in my way", "Bridge" },
			    { wait_t::floor, "I have nothing to stand on", "Fell, nothing to stand on", "Floor" },
			    { wait_t::jump, "Waiting for your jump", nullptr, "Jump" },
			};

			// every row of the table is checked, and each wrong one named.

			for( const auto& word : words ) {
				const char* fell = partner_sync::fell_line( word.m_wait );

				const bool same = std::strcmp( partner_sync::waits_line( word.m_wait ), word.m_line ) == 0 &&
				                  std::strcmp( partner_sync::wait_name( word.m_wait ), word.m_name ) == 0 &&
				                  ( fell && word.m_fell ? std::strcmp( fell, word.m_fell ) == 0 : fell == word.m_fell );
				if( !same )
					std::printf( "    words: %s\n", word.m_name );

				if( !same )
					return false;
			}

			return true;
		}

		// the line the partner says for a wait at a tick, if it says one.
		bool say_at( partner_sync::Lines& lines, std::int32_t tick, wait_t wait, bool fell, char ( &text )[ 160 ] ) {
			lines.waits( tick );
			return lines.say( "Nova", wait, fell, text, sizeof( text ) );
		}

		// each line once a wait, also when the partner goes on a few ticks
		// between; again in the next wait; nothing by itself after a restart. the
		// chat takes it as the runner's, for either robot.
		bool test_lines( ) {
			// the partner's lines, asked for at a tick.
			partner_sync::Lines lines;
			char                text[ 160 ]{ };
			const auto          says = [ & ]( std::int32_t tick, wait_t wait, bool fell ) {
                return say_at( lines, tick, wait, fell, text );
			};

			// the line comes once in its wait.
			if( !says( 1000, wait_t::way, false ) || std::strcmp( text, "Nova: You're in my way" ) != 0 ||
			    says( 1001, wait_t::way, false ) )
				return false;

			// another reason in the same wait, and back.
			if( !says( 1002, wait_t::door, false ) || says( 1003, wait_t::way, false ) )
				return false;

			// gone on for too short a time, then long enough for a new wait.
			if( says( 1003 + partner_sync::min_wait_ticks - 1, wait_t::way, false ) )
				return false;

			const std::int32_t next = 1008 + partner_sync::min_wait_ticks;

			if( !says( next, wait_t::way, false ) || !says( next + 1, wait_t::way, true ) ||
			    says( next + 2, wait_t::way, true ) || says( next + 3, wait_t::press, true ) )
				return false;

			// after a restart it may say it again.
			lines.clear( );
			if( !( says( 10, wait_t::way, true ) && std::strcmp( text, "Nova: Fell, you were in my way" ) == 0 ) )
				return false;

			// the chat shows it as the runner's own line.
			for( const std::int32_t player : { 1, 2 } ) {
				chat::History      history;
				static chat::row_t row{ };
				if( !( chat::judge_line( player, 0, text, { chat::default_filter_flags, nullptr, 0 } ) ==
				           chat::verdict_t::shown &&
				       history.add( text, player, 1.0, nullptr ) ) )
					return false;

				chat::make_row( history.newest( ), { }, row );
				if( !( std::strcmp( row.m_name_before, "Nova" ) == 0 && row.m_player == player ) )
					return false;
			}

			// without a name it is just the partner.
			lines.clear( );
			return lines.say( "", wait_t::portal, true, text, sizeof( text ) ) &&
			       std::strcmp( text, "Partner: Fell, no portals" ) == 0;
		}

		// what it says of its recoveries comes once a try, and doesn't use up a wait's line.
		bool test_recovery_lines( ) {
			using partner_sync::recovery_line_t;
			partner_sync::Lines lines;
			char                text[ 160 ]{ };

			if( !lines.say( "Nova", recovery_line_t::again, text, sizeof( text ) ) ||
			    std::strcmp( text, "Nova: Trying that again" ) != 0 ||
			    lines.say( "Nova", recovery_line_t::again, text, sizeof( text ) ) )
				return false;

			// one of its waits' and falls' in between.
			if( !say_at( lines, 1000, wait_t::portal, false, text ) || !say_at( lines, 1001, wait_t::portal, true, text ) )
				return false;

			if( !lines.say( "", recovery_line_t::rests, text, sizeof( text ) ) ||
			    std::strcmp( text, "Partner: I can't go on from here. Restart level gets us both going" ) != 0 )
				return false;

			// the next try, and one for the player.
			lines.tries( );

			if( !lines.say( "Nova", recovery_line_t::comes, text, sizeof( text ) ) ||
			    std::strcmp( text, "Nova: Coming back for you" ) != 0 ||
			    lines.say( "Nova", recovery_line_t::comes, text, sizeof( text ) ) )
				return false;

			return lines.say( "Nova", recovery_line_t::again, text, sizeof( text ) ) &&
			       !say_at( lines, 1002, wait_t::portal, true, text );
		}

		constexpr test_t tests[]{
		    { "partner sync words", test_words },
		    { "partner sync recovery lines", test_recovery_lines },
		    { "partner sync lines", test_lines },
		    { "partner sync log", test_log },
		    { "partner sync finish rows", test_finish_rows },
		};
	}

	test_table_t partner_sync_tests( ) noexcept {
		return make_table( tests );
	}
}
