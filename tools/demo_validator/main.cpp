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
// checks demos against the speedrun moderators' Plugin Demo Data format the
// way their verifier does (docs/verification.md, "Checking a demo"): exactly
// one PLUGIN_SIGNATURE after the stop whose signature holds under the
// client's release key, every loaded-plugin record entry in its summary,
// every PLUGIN_DATA from a name the record in effect lists, nothing on
// another callback or at a negative tick, and none of SAR's legacy
// messages. With --approved, every library the summary lists with its
// hash must also be on the list: one "<blake3 hex> <file name>" per line,
// '#' starts a comment. A library the client couldn't hash makes the
// library verification incomplete, listed with its reason, but doesn't fail
// the demo on its own: the verifier decides (#1340). A development build's signature passes only with
// --allow-development. --report also prints every client message with its
// tick (what p2sr_demo_verify prints). Every key press or release that ran
// more than one Action command is printed as a flag (#1342). Exit 0 when every demo passes, 1 when
// one fails, 2 for a usage error.
namespace {
	using namespace p2sr;
	namespace stamp = demos::stamp;

	struct approved_t {
		std::string m_hash;
		std::string m_file;
	};

	bool read_approved( const char* path, std::vector< approved_t >& approved ) {
		std::string text;

		if( !read_file( path, text, 16 * 1024 * 1024 ) )
			return false;

		std::istringstream lines{ text };
		std::string        line;
		while( std::getline( lines, line ) ) {
			const std::size_t  comment = line.find( '#' );
			std::istringstream fields{ line.substr( 0, comment ) };
			approved_t         entry;

			if( !( fields >> entry.m_hash ) )
				continue;

			std::getline( fields >> std::ws, entry.m_file );
			std::transform( entry.m_hash.begin( ), entry.m_hash.end( ), entry.m_hash.begin( ),
			                []( unsigned char character ) {
				                return static_cast< char >( character >= 'A' && character <= 'F' ? character - 'A' + 'a'
				                                                                                 : character );
			                } );
			approved.push_back( std::move( entry ) );
		}

		return true;
	}

	const char* signed_text( stamp::signed_t signed_state ) noexcept {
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

		return "missing";
	}

	bool validate( const char* path, const std::vector< approved_t >* approved, bool allow_development,
	               bool report_all ) {
		stamp::report_t report;

		if( !stamp::read_file( path, report ) ) {
			std::printf( "%s: FAIL\n  not a demo whose frames read to their stop\n", path );
			return false;
		}

		std::vector< std::string > problems = report.m_problems;

		if( report.m_signed == stamp::signed_t::development && !allow_development )
			problems.emplace_back( "signed with the development key, which only development builds have" );

		if( approved ) {
			for( const stamp::plugin_entry_t& entry : report.m_summary ) {
				if( !stamp::hash_available( entry ) )
					continue;

				const std::string hash = blake3_hex( entry.m_hash );

				const bool known = std::any_of( approved->begin( ), approved->end( ),
				                                [ & ]( const approved_t& item ) { return item.m_hash == hash; } );
				if( !known )
					problems.push_back( "not approved: " + std::string( stamp::kind_name( entry.m_kind ) ) + " " +
					                    ( entry.m_name.empty( ) ? "" : entry.m_name + " " ) + entry.m_file + " " +
					                    hash );
			}
		}

		const bool passed = stamp::valid( report ) && problems.empty( );
		std::printf( "%s: %s\n  signature: %s, client binaries %08x\n", path, passed ? "PASS" : "FAIL",
		             signed_text( report.m_signed ), static_cast< unsigned >( report.m_client_crc ) );

		for( const stamp::plugin_entry_t& entry : report.m_summary )
			std::printf( "  library: %s %s%s%s %s\n", stamp::kind_name( entry.m_kind ), entry.m_name.c_str( ),
			             entry.m_name.empty( ) ? "" : " ", entry.m_file.c_str( ),
			             stamp::hash_available( entry ) ? blake3_hex( entry.m_hash ).c_str( ) : "hash unavailable" );

		const std::vector< stamp::missing_hash_t > missing = stamp::missing_hashes( report );
		if( !missing.empty( ) )
			std::printf( "  Library verification incomplete: %u hashes unavailable\n",
			             static_cast< unsigned >( missing.size( ) ) );

		for( const stamp::missing_hash_t& item : missing )
			std::printf( "  hash unavailable: %s %s%s%s: %s\n", stamp::kind_name( item.m_entry.m_kind ),
			             item.m_entry.m_name.c_str( ), item.m_entry.m_name.empty( ) ? "" : " ",
			             item.m_entry.m_file.c_str( ), item.m_reason.c_str( ) );

		std::vector< std::string > names;

		for( const stamp::plugin_message_t& message : report.m_plugin_data ) {
			if( std::find( names.begin( ), names.end( ), message.m_name ) == names.end( ) )
				names.push_back( message.m_name );
		}

		std::printf( "  %u records, %u client messages", static_cast< unsigned >( report.m_records.size( ) ),
		             static_cast< unsigned >( report.m_entries.size( ) ) );

		for( const std::string& name : names )
			std::printf( ", data from %s", name.c_str( ) );

		std::printf( "\n" );

		// a save start's file, for comparing with the approved save (#1344).
		for( const stamp::entry_t& entry : report.m_entries ) {
			if( entry.m_type == stamp::message_run_save )
				std::printf( "  run save at tick %d: %s\n", static_cast< int >( entry.m_tick ),
				             entry.m_value.c_str( ) );

			// the event history may be incomplete there (#1345).
			else if( entry.m_type == stamp::message_dropped )
				std::printf(
				    "  messages dropped at a level change (tick %d): %s; the event history there may be incomplete\n",
				    static_cast< int >( entry.m_tick ), entry.m_value.c_str( ) );
		}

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
}

int main( int count, char** arguments ) {
	std::vector< approved_t >  approved;
	bool                       use_approved{ }, allow_development{ }, report_all{ };
	std::vector< const char* > demos;

	for( int index = 1; index < count; ++index ) {
		if( std::strcmp( arguments[ index ], "--approved" ) == 0 && index + 1 < count ) {
			if( !read_approved( arguments[ ++index ], approved ) ) {
				std::fprintf( stderr, "demo_validator: %s couldn't be read\n", arguments[ index ] );
				return 2;
			}

			use_approved = true;
		}
		else if( std::strcmp( arguments[ index ], "--allow-development" ) == 0 )
			allow_development = true;
		else if( std::strcmp( arguments[ index ], "--report" ) == 0 )
			report_all = true;
		else if( arguments[ index ][ 0 ] == '-' && arguments[ index ][ 1 ] == '-' ) {
			demos.clear( );
			break;
		}
		else
			demos.push_back( arguments[ index ] );
	}

	if( demos.empty( ) ) {
		std::fprintf( stderr,
		              "usage: demo_validator [--approved <file>] [--allow-development] [--report] <demo>...\n" );

		return 2;
	}

	bool all = true;

	for( const char* demo : demos )
		all = validate( demo, use_approved ? &approved : nullptr, allow_development, report_all ) && all;

	return all ? 0 : 1;
}
