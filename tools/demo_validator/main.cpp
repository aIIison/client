#include "blake3.h"
#include "demos/stamp_format.h"
#include "demos/stamp_summary.h"
#include "files.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

// demo_validator [--approved <file>] [--allow-development] [--report] <demo>...:
// checks demos against the moderators' Plugin Demo Data format the way their verifier does.
// Exit 0 when every demo passes, 1 when one fails, 2 for a usage error.
// What passes and what --approved and --report do: docs/verification.md, "Checking a demo".
namespace {
	using namespace p2sr;
	namespace stamp = demos::stamp;

	struct approved_t {
		std::string m_hash;
		std::string m_file;
	};

	char lower_hex( unsigned char character ) noexcept {
		return static_cast< char >( character >= 'A' && character <= 'F' ? character - 'A' + 'a' : character );
	}

	// one "<blake3 hex> <file name>" per line; '#' starts a comment.
	bool read_approved( const char* path, std::vector< approved_t >& approved ) {
		std::string text;

		if( !read_file( path, text, 16 * 1024 * 1024 ) )
			return false;

		// lines without a hash are blank or a comment.
		std::istringstream lines{ text };
		std::string        line;

		while( std::getline( lines, line ) ) {
			const std::size_t  comment = line.find( '#' );
			std::istringstream fields{ line.substr( 0, comment ) };
			approved_t         entry;

			if( !( fields >> entry.m_hash ) )
				continue;

			// hashes compare in lower case.
			std::getline( fields >> std::ws, entry.m_file );
			std::transform( entry.m_hash.begin( ), entry.m_hash.end( ), entry.m_hash.begin( ), lower_hex );
			approved.push_back( std::move( entry ) );
		}

		return true;
	}

	const char* signed_text( stamp::signed_t signed_state ) noexcept {
		// as the verdict words it.
		switch( signed_state ) {
		case stamp::signed_t::release:
			return "valid (release key)";
		case stamp::signed_t::development:
			return "valid (development key)";
		case stamp::signed_t::invalid:
			return "INVALID";
		case stamp::signed_t::missing:
			break;
		}

		// the file has none.
		return "missing";
	}

	// every library with a hash has to be on the list.
	void check_approved( const stamp::report_t& report, const std::vector< approved_t >& approved,
	                     std::vector< std::string >& problems ) {
		// only what was hashed can be looked up.
		for( const stamp::plugin_entry_t& entry : report.m_summary ) {
			if( !stamp::hash_available( entry ) )
				continue;

			const std::string hash  = blake3_hex( entry.m_hash );
			const bool        known = std::any_of( approved.begin( ), approved.end( ),
			                                       [ & ]( const approved_t& item ) { return item.m_hash == hash; } );

			// name the library in the problem.
			if( !known )
				problems.push_back( "not approved: " + std::string( stamp::kind_name( entry.m_kind ) ) + " " +
				                    ( entry.m_name.empty( ) ? "" : entry.m_name + " " ) + entry.m_file + " " + hash );
		}
	}

	// the libraries the demo names, then the ones it has no hash for.
	void print_libraries( const stamp::report_t& report ) {
		for( const stamp::plugin_entry_t& entry : report.m_summary )
			std::printf( "  library: %s %s%s%s %s\n", stamp::kind_name( entry.m_kind ), entry.m_name.c_str( ),
			             entry.m_name.empty( ) ? "" : " ", entry.m_file.c_str( ),
			             stamp::hash_available( entry ) ? blake3_hex( entry.m_hash ).c_str( ) : "hash unavailable" );

		// summary first.
		const std::vector< stamp::missing_hash_t > missing = stamp::missing_hashes( report );

		if( !missing.empty( ) )
			std::printf( "  Library verification incomplete: %u hashes unavailable\n",
			             static_cast< unsigned >( missing.size( ) ) );

		// and why each is missing.
		for( const stamp::missing_hash_t& item : missing )
			std::printf( "  hash unavailable: %s %s%s%s: %s\n", stamp::kind_name( item.m_entry.m_kind ),
			             item.m_entry.m_name.c_str( ), item.m_entry.m_name.empty( ) ? "" : " ",
			             item.m_entry.m_file.c_str( ), item.m_reason.c_str( ) );
	}

	// how much the demo holds, and from whom.
	void print_records( const stamp::report_t& report ) {
		std::vector< std::string > names;

		for( const stamp::plugin_message_t& message : report.m_plugin_data ) {
			// each sender once.
			if( std::find( names.begin( ), names.end( ), message.m_name ) == names.end( ) )
				names.push_back( message.m_name );
		}

		// one line: the counts, then each sender.
		std::printf( "  %u records, %u client messages", static_cast< unsigned >( report.m_records.size( ) ),
		             static_cast< unsigned >( report.m_entries.size( ) ) );

		for( const std::string& name : names )
			std::printf( ", data from %s", name.c_str( ) );

		std::printf( "\n" );
	}

	void print_events( const stamp::report_t& report ) {
		for( const stamp::entry_t& entry : report.m_entries ) {
			// a save start's file, for comparing with the approved save.
			if( entry.m_type == stamp::message_run_save )
				std::printf( "  run save at tick %d: %s\n", static_cast< int >( entry.m_tick ),
				             entry.m_value.c_str( ) );

			// the event history may be incomplete there.
			else if( entry.m_type == stamp::message_dropped )
				std::printf(
				    "  messages dropped at a level change (tick %d): %s; the event history there may be incomplete\n",
				    static_cast< int >( entry.m_tick ), entry.m_value.c_str( ) );
		}
	}

	bool validate( const char* path, const std::vector< approved_t >* approved, bool allow_development,
	               bool report_all ) {
		stamp::report_t report;

		if( !stamp::read_file( path, report ) ) {
			std::printf( "%s: FAIL\n  not a demo whose frames read to their stop\n", path );
			return false;
		}

		// what the reader found wrong, then what this tool asks on top.
		std::vector< std::string > problems = report.m_problems;

		if( report.m_signed == stamp::signed_t::development && !allow_development )
			problems.emplace_back( "signed with the development key, which only development builds have" );

		if( approved )
			check_approved( report, *approved, problems );

		// the verdict, then what the demo says about itself.
		const bool passed = stamp::valid( report ) && problems.empty( );
		std::printf( "%s: %s\n  signature: %s, client binaries %08x\n", path, passed ? "PASS" : "FAIL",
		             signed_text( report.m_signed ), static_cast< unsigned >( report.m_client_crc ) );

		print_libraries( report );
		print_records( report );
		print_events( report );

		for( const std::string& problem : problems )
			std::printf( "  problem: %s\n", problem.c_str( ) );

		// for the verifier to judge: they don't fail the format.
		for( const std::string& flag : stamp::input_flags( report ) )
			std::printf( "  flag: %s\n", flag.c_str( ) );

		if( report_all )
			demos::print_report(
			    report, []( void*, const char* line ) { std::printf( "  report: %s\n", line ); }, nullptr );

		return passed;
	}

	// the command line: the options, and the demos to check.
	struct options_t {
		std::vector< approved_t >  m_approved;
		std::vector< const char* > m_demos;
		bool                       m_use_approved{ };
		bool                       m_allow_development{ };
		bool                       m_report_all{ };
	};

	// anything that isn't an option is a demo; an unknown option leaves no demos, so the usage shows. false when the
	// approved list couldn't be read.
	bool read_options( int count, char** arguments, options_t& options ) {
		// one argument at a time; --approved takes the next one too.
		for( int index = 1; index < count; ++index ) {
			const char* argument = arguments[ index ];

			// the approved list comes with its file.
			if( std::strcmp( argument, "--approved" ) == 0 && index + 1 < count ) {
				if( !read_approved( arguments[ ++index ], options.m_approved ) ) {
					std::fprintf( stderr, "demo_validator: %s couldn't be read\n", arguments[ index ] );
					return false;
				}

				options.m_use_approved = true;
			}

			// the plain flags.
			else if( std::strcmp( argument, "--allow-development" ) == 0 )
				options.m_allow_development = true;

			else if( std::strcmp( argument, "--report" ) == 0 )
				options.m_report_all = true;

			else if( argument[ 0 ] == '-' && argument[ 1 ] == '-' ) {
				options.m_demos.clear( );
				break;
			}

			else
				options.m_demos.push_back( argument );
		}

		return true;
	}
}

int main( int count, char** arguments ) {
	options_t options;

	if( !read_options( count, arguments, options ) )
		return 2;

	// no demo: say how it is used.
	if( options.m_demos.empty( ) ) {
		std::fprintf( stderr,
		              "usage: demo_validator [--approved <file>] [--allow-development] [--report] <demo>...\n" );

		return 2;
	}

	// check them all, even after one fails.
	bool all = true;

	for( const char* demo : options.m_demos )
		all = validate( demo, options.m_use_approved ? &options.m_approved : nullptr, options.m_allow_development,
		                options.m_report_all ) &&
		      all;

	return all ? 0 : 1;
}
