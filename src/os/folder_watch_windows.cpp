#include "folder_watch.h"

#include "text_windows.h"

#include <windows.h>

#include <atomic>
#include <thread>

namespace p2sr::os {
	namespace {
		// what counts as a change: names (made, renamed, deleted), writes and
		// sizes. last access is left out, so reading a modpack never counts.
		constexpr DWORD change_filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
		                                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE;

		// one folder: its handle, the read in flight and where it writes.
		struct folder_t {
			HANDLE     m_handle{ INVALID_HANDLE_VALUE };
			OVERLAPPED m_overlapped{ };
			bool       m_pending{ };  // a read is in flight

			// DWORDs, so aligned as ReadDirectoryChangesW asks. the records
			// are never read: that something changed is all the count needs.
			DWORD m_buffer[ 1024 ];

			bool read( ) noexcept {
				m_pending = ReadDirectoryChangesW( m_handle, m_buffer, sizeof( m_buffer ), TRUE, change_filter, nullptr,
				                                   &m_overlapped, nullptr ) != FALSE;

				return m_pending;
			}
		};
	}

	struct FolderWatch::impl_t {
		std::vector< std::unique_ptr< folder_t > > m_folders;
		HANDLE                                     m_stop{ };
		std::thread                                m_thread;
		std::atomic< std::uint64_t >               m_changes{ };

		~impl_t( ) {
			// the thread is gone; cancel each read and wait for it to end
			// before its buffer goes.
			for( const auto& folder : m_folders ) {
				if( folder->m_pending ) {
					CancelIoEx( folder->m_handle, &folder->m_overlapped );
					DWORD bytes{ };
					GetOverlappedResult( folder->m_handle, &folder->m_overlapped, &bytes, TRUE );
				}

				CloseHandle( folder->m_overlapped.hEvent );
				CloseHandle( folder->m_handle );
			}

			if( m_stop )
				CloseHandle( m_stop );
		}

		void run( ) noexcept {
			HANDLE      events[ max_folders + 1 ];
			const DWORD count = static_cast< DWORD >( m_folders.size( ) );
			for( DWORD index = 0; index < count; ++index )
				events[ index ] = m_folders[ index ]->m_overlapped.hEvent;

			events[ count ] = m_stop;

			for( ;; ) {
				const DWORD woke = WaitForMultipleObjects( count + 1, events, FALSE, INFINITE );
				if( woke < WAIT_OBJECT_0 || woke >= WAIT_OBJECT_0 + count )
					return;

				// whatever the read ended with is a change: records, 0 bytes
				// (more changed than the buffer held) or an error (the folder
				// went). a folder whose read can't be issued again stops
				// counting: its event stays reset, and the others go on.
				folder_t& folder = *m_folders[ woke - WAIT_OBJECT_0 ];
				DWORD     bytes{ };
				GetOverlappedResult( folder.m_handle, &folder.m_overlapped, &bytes, FALSE );
				m_changes.fetch_add( 1, std::memory_order_relaxed );

				if( !folder.read( ) )
					ResetEvent( folder.m_overlapped.hEvent );
			}
		}
	};

	FolderWatch::FolderWatch( ) = default;

	FolderWatch::~FolderWatch( ) {
		stop( );
	}

	bool FolderWatch::start( const std::vector< std::string >& folders ) {
		stop( );

		auto impl    = std::make_unique< impl_t >( );
		impl->m_stop = CreateEventW( nullptr, TRUE, FALSE, nullptr );
		if( !impl->m_stop )
			return false;

		for( const std::string& path : folders ) {
			if( impl->m_folders.size( ) >= max_folders )
				break;

			auto folder = std::make_unique< folder_t >( );

			folder->m_handle = CreateFileW( to_wide_path( path ).c_str( ), FILE_LIST_DIRECTORY,
			                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr );
			if( folder->m_handle == INVALID_HANDLE_VALUE )
				continue;

			folder->m_overlapped.hEvent = CreateEventW( nullptr, TRUE, FALSE, nullptr );
			if( !folder->m_overlapped.hEvent || !folder->read( ) ) {
				if( folder->m_overlapped.hEvent )
					CloseHandle( folder->m_overlapped.hEvent );

				CloseHandle( folder->m_handle );
				continue;
			}

			impl->m_folders.push_back( std::move( folder ) );
		}

		if( impl->m_folders.empty( ) )
			return false;

		impl_t* running = impl.get( );
		impl->m_thread  = std::thread{ [ running ] { running->run( ); } };
		m_impl          = std::move( impl );

		return true;
	}

	void FolderWatch::stop( ) {
		if( !m_impl )
			return;

		SetEvent( m_impl->m_stop );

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
