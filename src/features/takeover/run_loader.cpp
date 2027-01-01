#include "run_loader.h"

#include "boards/board_runs.h"
#include "files.h"
#include "vector_maths.h"

#include <algorithm>
#include <array>
#include <system_error>
#include <utility>

namespace p2sr::takeover {
	namespace {
		using recorded_partner::replay_demo_t;

		// -- is it whole? --

		bool finite_path( const std::vector< demos::demo_moment_t >& path ) noexcept {
			return std::all_of( path.begin( ), path.end( ), []( const demos::demo_moment_t& moment ) {
				return finite( moment.m_position ) && finite( moment.m_velocity ) && finite( moment.m_angles );
			} );
		}

		// what the player does: where they look, how they move and how fast they are.
		bool finite_player( const replay_demo_t& demo ) noexcept {
			for( const demos::demo_usercmd_t& one : demo.m_commands ) {
				const demos::usercmd_t& command = one.m_command;
				const vector_t          moves{ command.m_forward, command.m_side, command.m_up };

				if( !finite( command.m_angles ) || !finite( moves ) )
					return false;
			}

			for( const demos::runner_state_t& state : demo.m_runner_states ) {
				if( !finite( state.m_velocity ) )
					return false;
			}

			return finite_path( demo.m_moments );
		}

		// the objects and portals that are put where the run had them.
		bool finite_objects( const replay_demo_t& demo ) noexcept {
			for( const recorded_partner::partner_held_t& held : demo.m_held ) {
				if( !finite_path( held.m_path ) || !finite_path( held.m_coming ) )
					return false;
			}

			for( const recorded_partner::partner_drop_t& drop : demo.m_drops ) {
				if( !finite_path( drop.m_path ) )
					return false;
			}

			for( const recorded_partner::partner_fall_t& fall : demo.m_falls ) {
				if( !finite_path( fall.m_path ) )
					return false;
			}

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( !finite( gate.m_position ) || !finite( gate.m_angles ) )
					return false;
			}

			return true;
		}

		// -- one robot's part --

		// a coop run is read with the other robot's demo, which knows its timer and doors better.
		bool read_demo( const recorded_partner::run_files_t& files, std::int32_t slot, replay_demo_t& demo ) {
			if( !files.m_other.empty( ) )
				return recorded_partner::read_run_demo( files, slot, "takeover", demo );

			std::string bytes;

			if( !read_file( files.m_path, bytes, recorded_partner::max_demo_bytes ) )
				return false;

			const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			return recorded_partner::read_replay( data, bytes.size( ), slot, files.m_ticks, demo );
		}

		// null, or why it can't be played.
		const char* read_robot( const recorded_partner::run_files_t& files, std::int32_t slot, const std::string& map,
		                        replay_demo_t& demo ) {
			if( !read_demo( files, slot, demo ) )
				return "This run's demo can't be read.";

			// the game would take any number for the player's place.
			if( !finite_player( demo ) || !finite_objects( demo ) )
				return "This run's demo is broken.";

			// is it a run of this chamber?
			if( map != demo.m_map )
				return "This run's demo is of another map.";

			return nullptr;
		}

		// -- its timeline --

		// the splits come from the demo itself, played through the chamber's split triggers.
		run_timeline_t run_timeline( const run_file_t& file, const replay_demo_t& demo ) {
			const std::string&                      root = file.m_files.m_game_root;
			std::array< split_t, max_store_splits > splits{ };

			boards::demo_replay_t replay{ };
			replay.m_path        = file.m_files.m_path.c_str( );
			replay.m_user_data   = file.m_user_data.c_str( );
			replay.m_map         = file.m_map.c_str( );
			replay.m_game_root   = root.empty( ) ? nullptr : root.c_str( );
			replay.m_final_ticks = file.m_files.m_ticks;
			replay.m_splits      = splits.data( );
			replay.m_capacity    = splits.size( );

			boards::replayed_run_t replayed{ };
			boards::replay_demo( replay, replayed );

			const std::int32_t ticks = file.m_files.m_ticks;
			return read_timeline( demo, ticks, find_points( demo, ticks, splits.data( ), replayed.m_count ) );
		}
	}

	const char* read_run( const run_file_t& file, loaded_run_t& run ) {
		if( const char* problem = read_robot( file.m_files, file.m_robots.m_slot, file.m_map, run.m_demo ) )
			return problem;

		run.m_timeline = run_timeline( file, run.m_demo );

		if( !file.m_robots.m_both )
			return nullptr;

		// the same run from the other robot's side.
		recorded_partner::run_files_t files = file.m_files;
		std::swap( files.m_path, files.m_other );

		return read_robot( files, 1 - file.m_robots.m_slot, file.m_map, run.m_other );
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
