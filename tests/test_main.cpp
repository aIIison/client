#include "tests.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstring>

namespace p2sr::tests {
	namespace {
		// one of several equal shares of the tests, so programs side by side run them all.
		struct share_t {
			unsigned m_number{ 1 };
			unsigned m_of{ 1 };
		};

		// runs every test of the share with the wanted text in its name ("" for all) and prints its result. true when all
		// passed.
		bool run_all( const char* wanted, share_t share ) {
			bool     passed = true;
			unsigned place{ };

			for( const test_table_t& table : test_tables( ) ) {
				for( std::size_t i = 0; i < table.m_count; ++i ) {
					const test_t& test = table.m_tests[ i ];
					if( !std::strstr( test.m_name, wanted ) || place++ % share.m_of != share.m_number - 1 )
						continue;

					const bool holds = test.m_run( );
					std::printf( "%s=%s ", test.m_name, holds ? "ok" : "FAIL" );

					// a crash in the next one loses nothing.
					std::fflush( stdout );
					passed = passed && holds;

					// all tests share the UI's queue of commands: what this one left would fill it up for the others,
					// and a screen it opened would take their keys.
					UiBackend::instance( ).drop_commands( );
				}
			}

			std::printf( "\n" );

			return passed;
		}
	}
}

// p2sr_tests [text]: only the tests with that text in their name. p2sr_tests 2/4: the second quarter of them all.
int main( int count, char** arguments ) {
	const char*          wanted = count > 1 ? arguments[ 1 ] : "";
	p2sr::tests::share_t share;

	const bool shared = std::sscanf( wanted, "%u/%u", &share.m_number, &share.m_of ) == 2;
	if( shared && ( share.m_number == 0 || share.m_number > share.m_of ) ) {
		std::printf( "there is no share %s\n", wanted );
		return 1;
	}

	return p2sr::tests::run_all( shared ? "" : wanted, share ) ? 0 : 1;
}
