#include "folder_watch.h"

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>

namespace p2sr::os {
	namespace {
		// what counts as a change: made, written, renamed, deleted. opening and
		// reading don't, so reading a modpack never counts.
		constexpr std::uint32_t change_mask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_FROM |
		                                      IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF;

		// inotify watches one folder, not what is under it: the watch adds
		// one per folder below, and stops adding past this many.
		constexpr std::size_t max_watches{ 4096 };
	}

	struct FolderWatch::impl_t {
		int                                    m_inotify{ -1 };
		int                                    m_stop{ -1 };
		std::unordered_map< int, std::string > m_paths;  // watch descriptor -> folder
		std::thread                            m_thread;
		std::atomic< std::uint64_t >           m_changes{ };

		~impl_t( ) {
			if( m_inotify >= 0 )
				close( m_inotify );

			if( m_stop >= 0 )
				close( m_stop );
		}

		// the folder and every folder under it; false when the folder itself
		// can't be watched.
		bool add( const std::string& root ) {
			if( !add_one( root ) )
				return false;

			constexpr auto options = std::filesystem::directory_options::skip_permission_denied;

			std::error_code                                     error;
			std::filesystem::recursive_directory_iterator       it{ root, options, error };
			const std::filesystem::recursive_directory_iterator end{ };

			for( ; !error && it != end; it.increment( error ) ) {
				if( it->is_directory( error ) && !it->is_symlink( error ) )
					add_one( it->path( ).generic_string( ) );
			}

			return true;
		}

		bool add_one( const std::string& path ) {
			if( m_paths.size( ) >= max_watches )
				return false;

			const int watch = inotify_add_watch( m_inotify, path.c_str( ), change_mask | IN_ONLYDIR | IN_DONT_FOLLOW );
			if( watch < 0 )
				return false;

			m_paths[ watch ] = path;
			return true;
		}

		void run( ) {
			pollfd waits[ 2 ]{ { m_inotify, POLLIN, 0 }, { m_stop, POLLIN, 0 } };

			// inotify_event's records are aligned for its fields.
			alignas( inotify_event ) char buffer[ 16 * 1024 ];

			for( ;; ) {
				if( poll( waits, 2, -1 ) < 0 )
					continue;

				if( waits[ 1 ].revents != 0 )
					return;

				if( ( waits[ 0 ].revents & POLLIN ) == 0 )
					return;

				// one read holds several events, each with its name behind it.
				const ssize_t size = read( m_inotify, buffer, sizeof( buffer ) );
				if( size <= 0 )
					continue;

				for( ssize_t at = 0; at + static_cast< ssize_t >( sizeof( inotify_event ) ) <= size; ) {
					const auto& event = *reinterpret_cast< const inotify_event* >( buffer + at );
					at += static_cast< ssize_t >( sizeof( inotify_event ) + event.len );

					if( event.mask & IN_IGNORED ) {
						m_paths.erase( event.wd );
						continue;
					}

					// a full queue drops events: still a change.
					m_changes.fetch_add( 1, std::memory_order_relaxed );

					// a folder made or moved in is watched with all it holds.
					const bool appeared = ( event.mask & IN_ISDIR ) && ( event.mask & ( IN_CREATE | IN_MOVED_TO ) );
					const auto folder   = m_paths.find( event.wd );
					if( appeared && event.len > 0 && folder != m_paths.end( ) )
						add( folder->second + "/" + event.name );
				}
			}
		}
	};

	FolderWatch::FolderWatch( ) = default;

	FolderWatch::~FolderWatch( ) {
		stop( );
	}

	bool FolderWatch::start( const std::vector< std::string >& folders ) {
		stop( );

		auto impl       = std::make_unique< impl_t >( );
		impl->m_inotify = inotify_init1( IN_NONBLOCK | IN_CLOEXEC );

		impl->m_stop = eventfd( 0, EFD_NONBLOCK | EFD_CLOEXEC );
		if( impl->m_inotify < 0 || impl->m_stop < 0 )
			return false;

		std::size_t roots{ };

		for( const std::string& path : folders ) {
			if( roots >= max_folders )
				break;

			if( impl->add( path ) )
				++roots;
		}

		if( roots == 0 )
			return false;

		impl->m_thread = std::thread{ &impl_t::run, impl.get( ) };
		m_impl         = std::move( impl );

		return true;
	}

	void FolderWatch::stop( ) {
		if( !m_impl )
			return;

		// wakes the thread, which then returns.
		const std::uint64_t            one     = 1;
		[[maybe_unused]] const ssize_t written = write( m_impl->m_stop, &one, sizeof( one ) );

		if( m_impl->m_thread.joinable( ) )
			m_impl->m_thread.join( );

		m_impl.reset( );
	}

	bool FolderWatch::watching( ) const noexcept {
		return m_impl != nullptr;
	}

	std::uint64_t FolderWatch::changes( ) const noexcept {
		return m_impl ? m_impl->m_changes.load( std::memory_order_relaxed ) : 0;
	}
}
