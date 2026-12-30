#include "client.h"
#include "component.h"
#include "events.h"
#include "game_modules.h"
#include "report.h"
#include "snapshot_memory.h"
#include "thread_storage.h"

#include <atomic>
#include <cstring>
#include <iterator>

namespace p2sr {
	namespace {
		// these libraries keep their thread variables through level changes and disconnects. The first four
		// own the blocks in use. The others ask for tier0's block (docs/re/thread-blocks.md).
		constexpr const char* callers[]{ sdk::module_files::engine, sdk::module_files::tier0,
		                                 sdk::module_files::material_system, sdk::module_files::physics, sdk::module_files::data_cache,
		                                 sdk::module_files::client, sdk::module_files::server };
		constexpr std::size_t owner_count{ 4 };

		std::atomic< std::uintptr_t > g_loaded[ std::size( callers ) ]{ };
		std::atomic< const char* >    g_problem{ };

		[[maybe_unused]] bool all_loaded( ) {
			for( const auto& library : g_loaded )
				if( !library.load( ) )
					return false;

			return true;
		}

		// under the loader lock, before the library runs. The watch stays until exit. If a library comes back
		// after all, a module number could mean a different block now, so leave every lookup to the loader.
		[[maybe_unused]] void library_loaded( const char* name, std::uintptr_t base, std::size_t, void* ) {
			if constexpr( os::linux_build ) {
				for( std::size_t index = 0; index < std::size( callers ); ++index ) {
					if( std::strcmp( name, callers[ index ] ) != 0 )
						continue;

					if( g_loaded[ index ].exchange( base ) )
						g_problem = "a game library loaded again";
					else if( !os::thread_storage::redirect( base ) )
						g_problem = "the game's thread storage import couldn't be redirected";

					if( g_problem.load( ) )
						os::thread_storage::disable( );

					return;
				}
			}
		}
	}

	class ThreadBlocks : public SelfAdding< ThreadBlocks, Component > {
	public:
		ThreadBlocks( ) : SelfAdding{ "thread_blocks", stage_t::start } {
		}

		~ThreadBlocks( ) override {
			remove( );
		}

		void install( ) override {
			if constexpr( os::linux_build ) {
				if( &client( ) != &g_client )
					return;

				if( !os::thread_storage::prepare( ) )
					fail( "the loader has no ___tls_get_addr" );
				else if( !os::watch_library_loads( &library_loaded, nullptr ) )
					fail( "module loads can't be watched" );
				else
					listen< &ThreadBlocks::on_shutdown >( );
			}
		}

		void first_frame( ) override {
			if constexpr( os::linux_build ) {
				if( !game::active( ) || g_problem.load( ) )
					return;

				// a missing library must never match a main executable at base zero.
				if( !all_loaded( ) ) {
					g_problem = "a game library wasn't seen loading";
					return;
				}

				// resolve the owners by their loaded addresses, never by a saved module number.
				std::uintptr_t owners[ owner_count ];
				for( std::size_t index = 0; index < owner_count; ++index )
					owners[ index ] = g_loaded[ index ].load( );

				if( !os::thread_storage::used( ) )
					g_problem = "the game didn't call ___tls_get_addr";
				else if( !os::thread_storage::enable( owners, owner_count ) )
					g_problem = "a thread storage module wasn't found or its number is too large";
				else if( g_problem.load( ) )
					os::thread_storage::disable( );
				else
					m_active = true;
			}
		}

		void remove( ) override {
			if constexpr( os::linux_build ) {
				if( m_active )
					os::thread_storage::disable( );

				m_active = false;
			}
		}

		void on_shutdown( const client_shutdown_event_t& ) {
			remove( );
		}

		std::string status( ) const override {
			if( !os::linux_build )
				return { };

			if( const char* why = g_problem.load( ) )
				return std::string{ "thread_blocks: off, " } + why;

			return m_active ? "thread_blocks: on" : "thread_blocks: off";
		}

		void report( Report& report ) const override {
			if( os::linux_build )
				report.state( "thread_blocks", m_active && !g_problem.load( ) ? "on" : "unavailable" );
		}

	private:
		bool m_active{ };
	};
}
