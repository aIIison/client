#include "board_run_test_support.h"

#include "challenge_mode/cm_model.h"
#include "private_member.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstring>

namespace p2sr::tests {
	namespace {
		constexpr std::uint64_t player{ 76561198000000042 };

		bool Component::* g_works{ };
		boards::RunCache boards::Boards::* g_runs{ };
		std::uint32_t boards::Boards::* g_revision{ };

		// what the boards fetch for one part of the client is of a type of their own.
		template < auto fetch, auto demo >
		struct board_fetches_t {
			friend boards::run_key_t& timer_key( boards::Boards& from ) {
				return ( from.*fetch ).m_key;
			}

			friend boards::run_key_t& ghost_key( boards::Boards& from ) {
				return ( from.*demo ).m_key;
			}

			friend void set_demo( boards::Boards& from, const boards::run_key_t& key, const std::string& path ) {
				from.*demo               = { };
				( from.*demo ).m_key     = key;
				( from.*demo ).m_path    = path;
				( from.*demo ).m_request = path.empty( ) ? 1 : invalid_board_request;
			}
		};

		template struct board_fetches_t< &boards::Boards::m_compare_fetch, &boards::Boards::m_ghost_demo >;

		boards::run_key_t& timer_key( boards::Boards& from );
		boards::run_key_t& ghost_key( boards::Boards& from );
		void               set_demo( boards::Boards& from, const boards::run_key_t& key, const std::string& path );

		// the run at a place has ids of its own, which tell it from the others.
		boards::run_key_t key_of( const char* map, std::size_t place, bool demo = true ) {
			const auto id = static_cast< std::int64_t >( 500 + place );

			return { cm::map_index( map ), demo ? id : 0, leaderboard::source_t::new_boards, id };
		}

		leaderboard::board_entry_t entry_of( const known_run_t& run, const boards::run_key_t& key, std::size_t place ) {
			leaderboard::board_entry_t entry{ };
			entry.m_rank         = static_cast< std::int32_t >( place + 1 );
			entry.m_score        = static_cast< std::int32_t >( ticks_to_centiseconds( run.m_ticks, default_interval_per_tick ) );
			entry.m_runner_count = 1;

			leaderboard::runner_t& runner = entry.m_runners[ 0 ];
			runner.m_demo_id              = key.m_demo;
			runner.m_changelog_id         = key.m_changelog;
			copy_text( runner.m_name, run.m_name );

			if( std::strcmp( run.m_name, "you" ) == 0 )
				copy_text( runner.m_profile, std::to_string( player ).c_str( ) );

			return entry;
		}

		// how far its splits got.
		boards::run_status_t status_of( const known_run_t& run ) {
			if( !run.m_splits.empty( ) )
				return boards::run_status_t::ready;

			return run.m_path.empty( ) ? boards::run_status_t::no_demo : boards::run_status_t::path_only;
		}
	}

	template struct private_member_t< g_works, &Component::m_works >;
	template struct private_member_t< g_runs, &boards::Boards::m_runs >;
	template struct private_member_t< g_revision, &boards::Boards::m_runs_revision >;

	void set_board_runs( Client& client, const char* map, const std::vector< known_run_t >& runs ) {
		auto& boards = client.get< boards::Boards >( );

		// not installed, so that nothing of them asks the network, but on, also after a mode switch.
		boards.*g_works                                                               = true;
		client.available( )[ static_cast< std::size_t >( boards::Boards::which( ) ) ] = true;
		boards.switch_to( true );
		boards.set_steam_id( player );

		// each run with what the boards worked out from its demo.
		std::vector< leaderboard::board_entry_t > entries;

		for( std::size_t place = 0; place < runs.size( ); ++place ) {
			const known_run_t&      run = runs[ place ];
			const boards::run_key_t key = key_of( map, place, run.m_demo );
			entries.push_back( entry_of( run, key, place ) );

			boards::cached_run_t& kept = ( boards.*g_runs ).take( key );
			kept.m_status              = status_of( run );
			kept.m_splits              = run.m_splits;
			kept.m_path                = run.m_path;
		}

		boards.set_board( map, entries, board_status_t::ok, leaderboard::source_t::new_boards, 1 );
	}

	void set_ghost_demo( Client& client, const char* map, std::size_t place, const std::string& path ) {
		auto& boards = client.get< boards::Boards >( );
		set_demo( boards, key_of( map, place ), path );
		++( boards.*g_revision );
	}

	bool timer_asked_for( Client& client, const char* map, std::size_t place ) {
		return same_run( timer_key( client.get< boards::Boards >( ) ), key_of( map, place ) );
	}

	bool ghost_asked_for( Client& client, const char* map, std::size_t place ) {
		return same_run( ghost_key( client.get< boards::Boards >( ) ), key_of( map, place ) );
	}
}
