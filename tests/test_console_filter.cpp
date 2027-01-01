#include "console/console_filters.h"
#include "console/console_logic.h"
#include "console_log.h"
#include "console_test_support.h"
#include "test_support.h"
#include "tests.h"

#include <cstddef>
#include <string>
#include <vector>

// which lines the client's console leaves out.
namespace p2sr::tests {
	namespace {
		// what a log with these rules keeps of what is printed, newest first.
		std::string kept_lines( const std::string& own, bool hide_known, const char* text ) {
			ConsoleLog log;
			log.set_filter( console::filter_rules( own, hide_known ) );
			log.append( console_kind_t::normal, 0, text );

			return newest_lines( log );
		}

		// the first rule that fits a line decides, and one with an end goes on up to that line.
		bool test_filter_rules( ) {
			const std::string own = "// a comment\n"
			                        "allow \"spam to keep\"\n"
			                        "block spam\n"
			                        "sar_con_filter_block \"^start$\" \"end$\" // as SAR has it\n"
			                        "cond \"game=infra\" sar_con_filter_block \"other\"\n"
			                        "block\n";

			const char* printed = "some spam\nspam to keep\nstart here\nstart\ninside\nspam to keep\nthe end\nother\n\n";
			if( kept_lines( own, false, printed ) != "|other|start here|spam to keep|" )
				return false;

			// only what is allowed.
			if( kept_lines( "allow \"^a\"\nblock \"\"\n", false, "a\nb\nab\n\n" ) != "ab|a|" )
				return false;

			// no rules: everything.
			return kept_lines( "", false, "a\n\nLoad took: 1\n" ) == "Load took: 1||a|";
		}

		// a hidden line frees its place, however long it is, and what it stood between stays apart.
		bool test_filtered_log( ) {
			ConsoleLog log;
			log.set_filter( console::filter_rules( "block \"^hide\"\nblock \"tail$\"\n", false ) );

			const std::string long_line = std::string( console_line_t::text_capacity * 2, 'a' ) + " tail\n";
			log.append( console_kind_t::normal, 0, "title\nhi" );
			log.append( console_kind_t::normal, 0, "de\n" );
			log.append( console_kind_t::normal, 0, "  not the title's\n" );
			log.append( console_kind_t::normal, 0, long_line.c_str( ) );
			log.append( console_kind_t::normal, 0, "again\nhide\nagain\n" );

			console::row_t rows[ 4 ]{ };
			console::build_view( log, { "", 0, 0, false, 5 }, rows, 4 );

			return newest_lines( log ) == "again|  not the title's|title|" && rows[ 0 ].m_times[ 0 ] &&
			       rows[ 2 ].m_fold.m_more == 0;
		}

		// the built-in list is srconfigs' for Portal 2, a line that our motion blur makes the game print, and blank lines.
		// the player's own rules come before it.
		bool test_known_messages( ) {
			const std::string                   path   = fixture_path( "fixtures/sar_import/srconfigs/srconfigs/con_filter.cfg" );
			const std::vector< console_rule_t > theirs = console::read_rules( read_text( path ) );
			const std::vector< console_rule_t > ours   = console::filter_rules( "", true );

			if( theirs.size( ) < 300 || ours.size( ) != theirs.size( ) + 2 || ours.back( ).m_text != "^$" )
				return false;

			for( std::size_t at = 0; at < theirs.size( ); ++at ) {
				const bool same_text = ours[ at ].m_text == theirs[ at ].m_text && ours[ at ].m_end == theirs[ at ].m_end;
				if( !same_text || ours[ at ].m_allow != theirs[ at ].m_allow )
					return false;
			}

			const char* printed = "Load took: 1.5\n\nPortal 2\nMap: sp_a1_intro1\n\n[p2sr] kept\n";
			return kept_lines( "", true, printed ) == "[p2sr] kept|" &&
			       kept_lines( "allow \"^Load took: \"", true, printed ) == "[p2sr] kept|Load took: 1.5|";
		}

		const test_t tests[]{
		    { "console filter rules", &test_filter_rules },
		    { "console filtered log", &test_filtered_log },
		    { "console known messages", &test_known_messages },
		};
	}

	const add_tests_t add{ tests };
}
