#include "client.h"
#include "components.h"
#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "report.h"
#include "test_support.h"
#include "text.h"
#include "tests.h"

#include <cstdio>
#include <regex>
#include <set>
#include <string>
#include <vector>

// what the client says it is doing: how a change is found, what a demo gets of it, and that the documentation lists the
// same states.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;
		using texts_t   = std::vector< std::string >;

		void keep_text( void* context, const char* name, const char* text ) {
			static_cast< texts_t* >( context )->push_back( std::string{ name } + ": " + text );
		}

		bool same( const char* what, const texts_t& found, const texts_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& text : found )
				std::printf( "    %s\n", text.c_str( ) );

			return false;
		}

		// -- a pass --

		// a feature as a component would tell of it, and one that never changes.
		struct limiter_t {
			const char* m_word{ "precise" };
			int         m_cap{ 300 };
			double      m_carry{ 0.5 };
			bool        m_fixed{ };
			std::string m_source{ "own setting" };

			void report( Report& report ) const {
				report.state( "limiter", m_word );
				report.value( "cap", m_cap );
				report.value( "carry", m_carry );
				report.value( "fixed", m_fixed );
				report.value( "source", m_source.c_str( ) );

				report.state( "other", "off" );
			}
		};

		texts_t pass( Report& report, const limiter_t& limiter ) {
			texts_t texts;
			report.start( &keep_text, &texts );
			limiter.report( report );
			report.finish( );

			return texts;
		}

		// the first pass tells of every state, the next ones only of what changed since.
		bool test_report_changes( ) {
			Report        report;
			limiter_t     limiter;
			const texts_t all{ "limiter: precise cap=300 carry=0.5 fixed=off source=own_setting", "other: off" };

			const bool first = same( "first", pass( report, limiter ), all );
			const bool still = same( "still", pass( report, limiter ), { } );

			limiter.m_cap      = 0;
			limiter.m_source   = "";
			const bool changed = same( "changed", pass( report, limiter ),
			                           { "limiter: precise cap=0 carry=0.5 fixed=off source=none" } );

			limiter.m_word = "off";
			const bool off = same( "off", pass( report, limiter ), { "limiter: off cap=0 carry=0.5 fixed=off source=none" } );

			report.forget( );
			const bool again = pass( report, limiter ).size( ) == 2;

			return first && still && changed && off && again && report.cut_states( ) == 0;
		}

		// a state with too many values or too long a text keeps what there is room for and says so. the next one is whole.
		bool test_report_limits( ) {
			Report  report;
			texts_t texts;
			report.start( &keep_text, &texts );
			report.state( "many", "on" );

			for( std::size_t index = 0; index <= Report::max_values; ++index )
				report.value( "v", 1 );

			report.state( "long", "on" );
			report.value( "text", std::string( Report::max_text, 'x' ).c_str( ) );
			report.state( "next", "on" );
			report.value( "whole", true );
			report.finish( );

			const std::string cut{ " [cut here]" };
			const bool        many = texts.size( ) == 3 && ends_with( texts[ 0 ], "v=1" + cut );

			return many && report.cut_states( ) == 2 && texts[ 1 ] == "long: on" + cut && texts[ 2 ] == "next: on whole=on";
		}

		// -- in a demo --

		// a recorded level whose client has one limiter.
		class ReportedRun {
		public:
			ReportedRun( ) {
				demos::stamps_sources_t sources = stamp_sources( m_events, m_sink );
				sources.m_context               = this;
				sources.m_report                = &report_now;

				m_game.m_interval_per_tick = default_interval_per_tick;
				copy_text( m_game.m_map, "sp_a1_intro3" );
				m_stamps.install( sources );
				m_stamps.flush_hashes( );
				m_sink.open( );
			}

			~ReportedRun( ) {
				m_stamps.remove( );
			}

			ReportedRun( const ReportedRun& )            = delete;
			ReportedRun& operator=( const ReportedRun& ) = delete;

			// a frame of the game at a tick.
			void frame( std::int32_t tick ) {
				m_sink.m_tick = tick;
				m_game.m_tick = tick;
				m_events.dispatch( frame_event_t{ m_frames++, 0.016f, &m_game } );
			}

			// the demo's states of the limiter, in its order.
			texts_t close( ) {
				const std::string path = m_folder.file( "demo.dem" );
				stamp::report_t   report;
				texts_t           found;

				m_sink.close( path, false );
				m_stamps.flush_hashes( );

				if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
					return { "the demo couldn't be read" };

				m_history = stamp::history( report );

				for( const stamp::entry_t& entry : report.m_entries ) {
					if( entry.m_type == stamp::message_state && entry.m_name == "limiter" )
						found.push_back( std::to_string( entry.m_tick ) + " " + entry.m_value );
				}

				return found;
			}

			limiter_t        m_limiter;
			std::size_t      m_passes{ };
			FakeSink         m_sink;
			stamp::history_t m_history{ };  // of the demo closed last

		private:
			static void report_now( void* context, Report& report ) {
				auto& run = *static_cast< ReportedRun* >( context );

				++run.m_passes;
				run.m_limiter.report( report );
			}

			Events            m_events;
			demos::DemoStamps m_stamps;
			game_state_t      m_game{ };
			TempFolder        m_folder{ "reports" };
			std::uint64_t     m_frames{ };
		};

		// a demo has the state at its start, and each change once, off and back on included, at the tick it came with.
		bool test_report_stamps( ) {
			ReportedRun run;
			run.m_limiter.m_source = "x";
			run.frame( 5 );
			run.frame( 6 );

			run.m_limiter.m_word = "off";
			run.frame( 7 );
			run.frame( 8 );

			run.m_limiter.m_word = "precise";
			run.frame( 9 );

			const texts_t expected{
			    "0 precise cap=300 carry=0.5 fixed=off source=own_setting", "5 precise cap=300 carry=0.5 fixed=off source=x",
			    "7 off cap=300 carry=0.5 fixed=off source=x", "9 precise cap=300 carry=0.5 fixed=off source=x" };

			return same( "stamps", run.close( ), expected );
		}

		// however many frames a tick has, the states are looked at once in it.
		bool test_report_once_a_tick( ) {
			ReportedRun run;
			run.frame( 5 );
			const std::size_t before = run.m_passes;

			run.frame( 6 );
			run.frame( 6 );
			run.frame( 6 );

			return run.m_passes == before + 1;
		}

		// the change a file closes with is still in it.
		bool test_report_last_change( ) {
			ReportedRun run;
			run.frame( 5 );
			run.m_limiter.m_cap = 60;

			const texts_t found = run.close( );
			return !found.empty( ) && found.back( ) == "5 precise cap=60 carry=0.5 fixed=off source=own_setting";
		}

		// a state without room for all its values is told as cut until it has room again, and that demo is incomplete. the
		// next one isn't.
		bool test_report_cut( ) {
			ReportedRun run;
			run.frame( 5 );
			run.m_limiter.m_source = std::string( Report::max_text, 'x' );
			run.frame( 6 );
			run.frame( 7 );
			run.m_limiter.m_source = "x";
			run.frame( 8 );

			const std::string start{ " precise cap=300 carry=0.5 fixed=off" };
			const bool        told       = same( "cut", run.close( ),
			                                     { "0" + start + " source=own_setting", "6" + start + " [cut here]", "8" + start + " source=x" } );
			const bool        incomplete = run.m_history == stamp::history_t::incomplete;

			run.m_sink.open( );
			const bool next = run.close( ).size( ) == 1 && run.m_history == stamp::history_t::complete;

			return told && incomplete && next;
		}

		// a savestate load that takes the file back may have taken a state with it: all of them come again.
		bool test_report_rewound( ) {
			ReportedRun run;
			run.frame( 5 );
			run.m_sink.m_files.m_rewound( run.m_sink.m_files.m_context );

			const texts_t found = run.close( );
			return found.size( ) == 2 && found.front( ).substr( 2 ) == found.back( ).substr( 2 );
		}

		// -- the documentation --

		void keep_name( void* context, const char* name, const char* ) {
			static_cast< std::set< std::string >* >( context )->insert( name );
		}

		// what every part of a client that hasn't started calls its states.
		std::set< std::string > reported_names( ) {
			std::set< std::string > names;
			Client                  client;
			Report                  report;

			report.start( &keep_name, &names );
			client.report( report );
			report.finish( );

			return names;
		}

		// the states that docs/verification.md's table names as `0x37 name`.
		std::set< std::string > documented_names( ) {
			const std::string       text = read_text( fixture_path( "../docs/verification.md" ) );
			const std::regex        state{ "`0x37 (\\w+)`" };
			std::set< std::string > names;

			for( auto match = std::sregex_iterator{ text.begin( ), text.end( ), state }; match != std::sregex_iterator{ };
			     ++match )
				names.insert( ( *match )[ 1 ] );

			return names;
		}

		bool all_in( const std::set< std::string >& names, const std::set< std::string >& others, const char* missing ) {
			bool all = true;

			for( const std::string& name : names ) {
				if( others.count( name ) )
					continue;

				std::printf( "  %s: %s\n", missing, name.c_str( ) );
				all = false;
			}

			return all;
		}

		bool test_report_documented( ) {
			const std::set< std::string > reported   = reported_names( );
			const std::set< std::string > documented = documented_names( );

			const bool written = all_in( reported, documented, "not in docs/verification.md" );
			const bool real    = all_in( documented, reported, "no class reports it" );

			return !reported.empty( ) && written && real;
		}

		constexpr test_t tests[]{
		    { "report finds changes", test_report_changes },
		    { "report has limits", test_report_limits },
		    { "report in a demo", test_report_stamps },
		    { "report once a tick", test_report_once_a_tick },
		    { "report of a last change", test_report_last_change },
		    { "report without room", test_report_cut },
		    { "report after a rewind", test_report_rewound },
		    { "report states are documented", test_report_documented },
		};
	}

	const add_tests_t add{ tests };
}
