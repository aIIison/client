#include "run_demos.h"

#include "demo_files/demo_robot_track.h"
#include "demos/demos.h"
#include "files.h"
#include "game_maps.h"
#include "run_fetcher.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::run_demos {
	namespace {
		namespace fs = std::filesystem;

		std::string path_text( const fs::path& path ) {
			const auto text = path.generic_u8string( );

			return { text.begin( ), text.end( ) };
		}

		// a demo's map and robot, from the demo itself.
		void read_demo( demo_t& demo, std::string& bytes ) {
			if( !read_file( demo.m_path, bytes, max_demo ) )
				return;

			const auto*          data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			demos::demo_header_t header{ };
			if( demos::parse_header( data, bytes.size( ), header ) )
				demo.m_map = header.m_map;

			demo.m_robot = demos::recording_robot( data, bytes.size( ) ).m_robot;
		}

		status_t fetched_status( const result_t& result ) {
			if( result.m_demos.empty( ) )
				return status_t::none;

			return result.m_problems.empty( ) ? status_t::ok : status_t::partial;
		}
	}

	std::string run_folder( const char* user_data, const std::string& run_id ) {
		if( !user_data || !user_data[ 0 ] || !speedrun::valid_id( run_id.c_str( ) ) )
			return { };

		return path_text( fs::u8path( user_data ) / "run_demos" / run_id );
	}

	bool fetch( const speedrun::run_t& run, const options_t& options, result_t& result ) {
		result = { };

		const std::string folder = run_folder( options.m_user_data, run.m_id );
		if( folder.empty( ) )
			return false;

		// what an earlier fetch left is replaced.
		const fs::path  path = fs::u8path( folder );
		std::error_code error;
		fs::remove_all( path, error );
		fs::create_directories( path, error );

		if( error || !fs::is_directory( path, error ) )
			return false;

		result.m_folder = folder;

		// every link in turn; a video is no demo.
		Fetcher fetcher{ options, folder, result };
		bool    links_demos = false;

		for( const link_t& link : find_links( run.m_comment ) ) {
			if( fetcher.cancelled( ) )
				break;

			links_demos = links_demos || link.m_host != host_t::video;
			fetcher.fetch( link );
		}

		if( fetcher.cancelled( ) ) {
			result.m_status = status_t::cancelled;
			return true;
		}

		// a run without a link says so.
		if( !links_demos )
			result.m_problems.push_back( { { }, "The run links no demos: import a folder of them instead" } );

		// put what came into the run's order.
		std::string bytes;

		for( demo_t& demo : result.m_demos )
			read_demo( demo, bytes );

		sort_demos( result.m_demos );
		result.m_status = fetched_status( result );

		return true;
	}

	// -- the run's order --

	namespace {
		// a demo with where it comes in the run.
		struct keyed_t {
			std::size_t   m_order{ };   // its sequence's place in the game
			std::string   m_base;       // the sequence's name
			std::uint32_t m_number{ };  // its place in the sequence
			demo_t        m_demo;
		};

		// a map's place in the game; past them all when it isn't one of its maps.
		std::size_t game_order( const std::string& map ) {
			const cm_map_t* maps = game_maps( );
			std::size_t     index{ };
			while( index < game_map_count && map != maps[ index ].m_file )
				++index;

			return index;
		}

		// the run of digits at a place in a text, moved past it. leading zeros are left out.
		std::string take_number( const std::string& text, std::size_t& at ) {
			std::size_t end = at;
			while( end < text.size( ) && decimal_digit( text[ end ] ) )
				++end;

			std::size_t start = at;
			while( start + 1 < end && text[ start ] == '0' )
				++start;

			at = end;

			return text.substr( start, end - start );
		}

		// -1, 0 or 1, ignoring case and comparing runs of digits as numbers.
		int natural_compare( const std::string& left, const std::string& right ) {
			std::size_t left_at  = 0;
			std::size_t right_at = 0;

			while( left_at < left.size( ) && right_at < right.size( ) ) {
				// two numbers compare as numbers.
				if( decimal_digit( left[ left_at ] ) && decimal_digit( right[ right_at ] ) ) {
					const std::string left_number  = take_number( left, left_at );
					const std::string right_number = take_number( right, right_at );

					// the longer number is the bigger.
					if( left_number.size( ) != right_number.size( ) )
						return left_number.size( ) < right_number.size( ) ? -1 : 1;

					if( left_number != right_number )
						return left_number < right_number ? -1 : 1;

					continue;
				}

				// two letters compare in lower case.
				const char left_letter  = lowercase( left[ left_at ] );
				const char right_letter = lowercase( right[ right_at ] );
				if( left_letter != right_letter )
					return left_letter < right_letter ? -1 : 1;

				++left_at;
				++right_at;
			}

			// one ran out: the shorter comes first.
			if( left_at < left.size( ) )
				return 1;

			return right_at < right.size( ) ? -1 : 0;
		}

		// reads a number of up to nine digits; false for anything else.
		bool read_number( const std::string& text, std::uint32_t& number ) {
			if( text.empty( ) || text.size( ) > 9 || !std::all_of( text.begin( ), text.end( ), decimal_digit ) )
				return false;

			number = static_cast< std::uint32_t >( std::stoul( text ) );

			return true;
		}

		// a demo's place in its recording's sequence: sar_autorecord's x, x_2 ... x_10 (number 1, 2 ... 10, base
		// x) or the client's 01_map, 02_map (one base for all). a name in neither form is its own base, number 1.
		void split_name( const std::string& name, std::string& base, std::uint32_t& number ) {
			std::string stem = extension_is( name, ".dem" ) ? name.substr( 0, name.size( ) - 4 ) : name;

			// a copy's " (2)" from a second folder doesn't count.
			const std::size_t copy = stem.rfind( " (" );
			if( copy != std::string::npos && copy > 0 && stem.back( ) == ')' )
				stem.erase( copy );

			// 01_map.
			const std::size_t first = stem.find( '_' );
			if( first != std::string::npos && read_number( stem.substr( 0, first ), number ) ) {
				base.clear( );
				return;
			}

			// x_2.
			const std::size_t last = stem.rfind( '_' );
			if( last != std::string::npos && last > 0 && read_number( stem.substr( last + 1 ), number ) ) {
				base = stem.substr( 0, last );
				return;
			}

			base   = stem;
			number = 1;
		}

		bool comes_before( const keyed_t& left, const keyed_t& right ) {
			if( left.m_order != right.m_order )
				return left.m_order < right.m_order;

			if( const int bases = natural_compare( left.m_base, right.m_base ); bases != 0 )
				return bases < 0;

			if( left.m_number != right.m_number )
				return left.m_number < right.m_number;

			// blue before orange.
			if( left.m_demo.m_robot != right.m_demo.m_robot )
				return static_cast< int >( left.m_demo.m_robot ) < static_cast< int >( right.m_demo.m_robot );

			return natural_compare( left.m_demo.m_name, right.m_demo.m_name ) < 0;
		}
	}

	void sort_demos( std::vector< demo_t >& demos ) {
		std::vector< keyed_t > keyed;

		// each demo with what its name says.
		keyed.reserve( demos.size( ) );

		for( demo_t& demo : demos ) {
			keyed_t key{ };
			key.m_demo = std::move( demo );
			split_name( key.m_demo.m_name, key.m_base, key.m_number );
			keyed.push_back( std::move( key ) );
		}

		// a sequence goes where its first demo's map is: the demos after it may revisit maps (the coop hub) and
		// still come in the run's order.
		for( keyed_t& key : keyed ) {
			const keyed_t* first = &key;

			for( const keyed_t& other : keyed ) {
				if( other.m_base == key.m_base && other.m_number < first->m_number )
					first = &other;
			}

			key.m_order = game_order( first->m_demo.m_map );
		}

		// then back into the list.
		std::stable_sort( keyed.begin( ), keyed.end( ), comes_before );

		for( std::size_t index = 0; index < demos.size( ); ++index )
			demos[ index ] = std::move( keyed[ index ].m_demo );
	}
}
