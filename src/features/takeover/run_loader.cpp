#include "run_loader.h"

#include "boards/board_runs.h"
#include "files.h"

#include <array>
#include <cstring>
#include <system_error>
#include <utility>

namespace p2sr::takeover {
	namespace {
		// the splits come from the demo itself, played through the chamber's split triggers.
		void find_run_points( const run_file_t& file, loaded_run_t& run ) {
			std::array< split_t, max_store_splits > splits{ };

			boards::demo_replay_t replay{ };
			replay.m_path        = file.m_path.c_str( );
			replay.m_user_data   = file.m_user_data.c_str( );
			replay.m_map         = file.m_map.c_str( );
			replay.m_game_root   = file.m_game_root.empty( ) ? nullptr : file.m_game_root.c_str( );
			replay.m_final_ticks = file.m_ticks;
			replay.m_splits      = splits.data( );
			replay.m_capacity    = splits.size( );

			boards::replayed_run_t replayed{ };
			boards::replay_demo( replay, replayed );

			run.m_points = find_points( run.m_demo, file.m_ticks, splits.data( ), replayed.m_count );
		}
	}

	const char* read_run( const run_file_t& file, loaded_run_t& run ) {
		constexpr const char* unreadable{ "This run's demo can't be read." };

		std::string bytes;

		if( !read_file( file.m_path, bytes, recorded_partner::max_demo_bytes ) )
			return unreadable;

		const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );

		if( !recorded_partner::read_replay( data, bytes.size( ), 0, file.m_ticks, run.m_demo ) )
			return unreadable;

		// is it a run of this chamber?
		if( std::strcmp( run.m_demo.m_map, file.m_map.c_str( ) ) != 0 )
			return "This run's demo is of another map.";

		find_run_points( file, run );
		return nullptr;
	}

	RunLoader::~RunLoader( ) {
		if( m_thread.joinable( ) )
			m_thread.join( );
	}

	bool RunLoader::start( run_file_t file ) {
		if( busy( ) )
			return false;

		m_file = std::move( file );

		// the system may have no thread left; then the next call tries again.
		try {
			m_thread = std::thread( &RunLoader::work, this );
		} catch( const std::system_error& ) {
			return false;
		}

		return true;
	}

	void RunLoader::work( ) {
		m_problem = read_run( m_file, m_run );
		m_done.store( true, std::memory_order_release );
	}

	const char* RunLoader::take( loaded_run_t& run ) {
		m_thread.join( );
		m_done.store( false, std::memory_order_relaxed );

		run   = std::move( m_run );
		m_run = { };

		return m_problem;
	}
}
