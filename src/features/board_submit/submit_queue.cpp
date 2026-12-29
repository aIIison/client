#include "submit_queue.h"

#include "json.h"

#include <algorithm>
#include <iterator>
#include <utility>

// the queue's file and its rules: how often a run is tried, and which finished ones are kept.
namespace p2sr::board_submit {
	namespace {
		// one per state, in its order.
		constexpr const char* state_names[]{ "queued", "submitted", "not_pb", "rejected", "failed" };
		static_assert( std::size( state_names ) == static_cast< std::size_t >( run_state_t::count ),
		               "every state needs a name" );

		// count for a name that isn't one.
		run_state_t state_named( const std::string& name ) noexcept {
			const auto found = std::find( std::begin( state_names ), std::end( state_names ), name );
			return static_cast< run_state_t >( found - std::begin( state_names ) );
		}

		bool finished( const queued_run_t& run ) noexcept {
			return run.m_state != run_state_t::queued;
		}

		void write_run( json::Writer& file, const queued_run_t& run ) {
			file.begin_object( );
			file.member( "id", static_cast< std::int64_t >( run.m_id ) );
			file.member( "state", state_name( run.m_state ) );

			// the run.
			file.member( "map", run.m_map );
			file.member( "map_id", run.m_map_id );
			file.member( "ticks", static_cast< std::int64_t >( run.m_ticks ) );
			file.member( "score", run.m_score );
			file.member( "demo", run.m_demo );
			file.member( "profile", run.m_profile );

			// its tries.
			file.member( "tries", static_cast< std::int64_t >( run.m_tries ) );
			file.member( "next_try", run.m_next_try );
			file.member( "note", run.m_note );
			file.end_object( );
		}

		queued_run_t read_run( const json::value_t& item ) {
			queued_run_t run{ };
			run.m_id    = static_cast< std::uint64_t >( json::integer( item, "id" ) );
			run.m_state = state_named( json::text( item, "state" ) );

			// the run.
			run.m_map     = json::text( item, "map" );
			run.m_map_id  = json::text( item, "map_id" );
			run.m_ticks   = static_cast< std::int32_t >( json::integer( item, "ticks" ) );
			run.m_score   = json::integer( item, "score" );
			run.m_demo    = json::text( item, "demo" );
			run.m_profile = json::text( item, "profile" );

			// its tries.
			run.m_tries    = static_cast< std::uint32_t >( json::integer( item, "tries" ) );
			run.m_next_try = json::integer( item, "next_try" );
			run.m_note     = json::text( item, "note" );

			return run;
		}

		// whether the file said everything a run needs.
		bool whole( const queued_run_t& run ) noexcept {
			const bool known = run.m_id != 0 && run.m_state != run_state_t::count;
			const bool named = !run.m_map.empty( ) && !run.m_map_id.empty( ) && !run.m_profile.empty( );

			return known && named && run.m_ticks > 0 && run.m_score > 0;
		}
	}

	const char* state_name( run_state_t state ) noexcept {
		return state < run_state_t::count ? state_names[ static_cast< std::size_t >( state ) ] : "";
	}

	std::int64_t retry_delay( std::uint32_t tries ) noexcept {
		constexpr std::int64_t longest{ 60 * 60 };

		std::int64_t delay{ 30 };
		for( std::uint32_t step = 1; step < tries && delay < longest; ++step )
			delay *= 2;

		return std::min( delay, longest );
	}

	std::string write_queue( const std::vector< queued_run_t >& runs ) {
		json::Writer file;
		file.begin_object( );
		file.member( "version", std::int64_t{ 1 } );

		file.key( "runs" );
		file.begin_array( );
		for( const queued_run_t& run : runs )
			write_run( file, run );

		file.end_array( );
		file.end_object( );

		return file.str( ) + "\n";
	}

	bool read_queue( const std::string& text, std::vector< queued_run_t >& runs ) {
		runs.clear( );

		json::value_t root;
		if( !json::parse( text.data( ), text.size( ), root ) )
			return false;

		const json::value_t* list = json::member( root, "runs" );
		if( !list || list->m_type != json::type_t::array )
			return false;

		for( const json::value_t& item : list->m_items ) {
			queued_run_t run = read_run( item );
			if( whole( run ) )
				runs.push_back( std::move( run ) );
		}

		return true;
	}

	void trim_queue( std::vector< queued_run_t >& runs ) {
		auto over = std::count_if( runs.begin( ), runs.end( ), &finished ) - static_cast< std::ptrdiff_t >( max_kept );

		// they are in the order they were offered: the oldest first.
		for( auto run = runs.begin( ); over > 0 && run != runs.end( ); ) {
			if( !finished( *run ) ) {
				++run;
				continue;
			}

			run = runs.erase( run );
			--over;
		}
	}
}
