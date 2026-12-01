#include "ugc_download_guard.h"

#include "console.h"
#include "fixes_signatures.h"

#include <cstdio>
#include <cstring>

namespace p2sr {

	namespace {
		// the request state the game's own failure path sets: the request
		// manager then logs its download error and drops the request.
		constexpr int request_failed{ -1 };
	}

	UgcDownloadGuard*                                UgcDownloadGuard::m_instance{ };
	std::atomic< UgcDownloadGuard::subscribed_fn_t > UgcDownloadGuard::m_subscribed_original{ };
	std::atomic< UgcDownloadGuard::start_fn_t >      UgcDownloadGuard::m_start_original{ };
	std::atomic< UgcDownloadGuard::finished_fn_t >   UgcDownloadGuard::m_finished_original{ };

	ugc_guard_mode_t ugc_guard_mode( bool start_hooked, bool finished_hooked ) noexcept {
		if( start_hooked )
			return ugc_guard_mode_t::refused;
		if( finished_hooked )
			return ugc_guard_mode_t::dropped;

		return ugc_guard_mode_t::off;
	}

	bool ugc_drop_finished( ugc_guard_mode_t mode, bool enabled, bool io_failure ) noexcept {
		return mode == ugc_guard_mode_t::dropped && enabled && !io_failure;
	}

	void ugc_guard_status( ugc_guard_mode_t mode, bool sync_stopped, std::uint32_t count, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		switch( mode ) {
		case ugc_guard_mode_t::refused:
			std::snprintf( out, size, "%s, %u downloads refused before Steam was asked", sync_stopped ? "workshop sync stopped" : "workshop sync runs", count );
			break;
		case ugc_guard_mode_t::dropped:
			std::snprintf( out, size, "fallback, %u finished downloads dropped unread", count );
			break;
		default:
			out[ 0 ] = '\0';
			break;
		}
	}

	UgcDownloadGuard::~UgcDownloadGuard( ) {
		remove( );
	}

	bool UgcDownloadGuard::install( const portal2_modules_t& modules ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || installed( ) || !modules.m_client || !game )
			return false;

		m_count.store( 0, std::memory_order_relaxed );
		m_sync_logged = false;
		m_instance    = this;

		// the download start stops every download; the subscribed-files
		// handler keeps the sync from queueing any, so nothing is refused
		// (and logged by the game) one by one.
		const Address start = game->ugc_download_start ? modules.m_client.find( game->ugc_download_start ) : Address{ };
		if( start && m_started.install( start.as< void* >( ), game->ugc_download_start_prologue, reinterpret_cast< void* >( &Start ) ) ) {
			m_request_state = game->ugc_request_state;
			m_start_original.store( reinterpret_cast< start_fn_t >( m_started.trampoline( ) ), std::memory_order_release );

			const Address subscribed = game->ugc_subscribed_files ? modules.m_client.find( game->ugc_subscribed_files ) : Address{ };
			if( subscribed && m_subscribed.install( subscribed.as< void* >( ), game->ugc_subscribed_files_prologue, reinterpret_cast< void* >( &Subscribed ) ) ) {
				m_subscribed_total = game->ugc_subscribed_total;
				m_subscribed_original.store( reinterpret_cast< subscribed_fn_t >( m_subscribed.trampoline( ) ), std::memory_order_release );
			}
			return true;
		}

		// fail closed: without the start, Steam still fetches each file, but
		// the game never reads one.
		const Address finished = game->ugc_download_finished ? modules.m_client.find( game->ugc_download_finished ) : Address{ };
		if( finished && m_finished.install( finished.as< void* >( ), game->ugc_download_finished_prologue, reinterpret_cast< void* >( &Finished ) ) ) {
			m_finished_original.store( reinterpret_cast< finished_fn_t >( m_finished.trampoline( ) ), std::memory_order_release );
			return true;
		}

		m_instance = nullptr;
		return false;
	}

	void UgcDownloadGuard::remove( ) {
		if( m_subscribed.remove( ) )
			m_subscribed_original.store( nullptr, std::memory_order_release );
		if( m_started.remove( ) )
			m_start_original.store( nullptr, std::memory_order_release );
		if( m_finished.remove( ) )
			m_finished_original.store( nullptr, std::memory_order_release );
		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK UgcDownloadGuard::Subscribed( void* panel P2SR_EDX, const void* result, bool io_failure ) {
		const subscribed_fn_t original = m_subscribed_original.load( std::memory_order_acquire );
		UgcDownloadGuard*     guard    = m_instance;
		if( !guard || !guard->enabled( ) ) {
			if( original )
				original( panel, result, io_failure );
			return;
		}

		// the list is dropped whole, and with it the next page's query the
		// handler would send: BaseModPanel queues nothing.
		if( !guard->m_sync_logged && result && !io_failure ) {
			std::int32_t total{ };
			std::memcpy( &total, static_cast< const std::uint8_t* >( result ) + guard->m_subscribed_total, sizeof( total ) );
			console_print( "[p2sr] ugc_download_guard: the game's workshop sync was stopped; none of the %d subscribed workshop maps download while the client runs\n", total );
			guard->m_sync_logged = true;
		}
	}

	int P2SR_THISCALL_HOOK UgcDownloadGuard::Start( void* request P2SR_EDX, std::uint32_t handle_low, std::uint32_t handle_high, const char* folder, const char* file, int priority, bool force ) {
		const start_fn_t  original = m_start_original.load( std::memory_order_acquire );
		UgcDownloadGuard* guard    = m_instance;
		if( !guard || !guard->enabled( ) || !request )
			return original ? original( request, handle_low, handle_high, folder, file, priority, force ) : request_failed;

		// what the game does when Steam won't start a download: the request
		// fails, and the manager reports and drops it on its next update.
		std::memcpy( static_cast< std::uint8_t* >( request ) + guard->m_request_state, &request_failed, sizeof( request_failed ) );
		guard->m_count.fetch_add( 1, std::memory_order_relaxed );
		console_print( "[p2sr] ugc_download_guard: refused the workshop download of %s/%s; workshop maps are paused while the client runs\n", folder ? folder : "", file ? file : "" );
		return request_failed;
	}

	void P2SR_THISCALL_HOOK UgcDownloadGuard::Finished( void* request P2SR_EDX, const void* result, bool io_failure ) {
		const finished_fn_t original = m_finished_original.load( std::memory_order_acquire );
		if( !original )
			return;

		// the handler's own failure path: it logs its download error, drops
		// the request and reads nothing.
		UgcDownloadGuard* guard = m_instance;
		if( guard && ugc_drop_finished( guard->mode( ), guard->enabled( ), io_failure ) ) {
			guard->m_count.fetch_add( 1, std::memory_order_relaxed );
			console_print( "[p2sr] ugc_download_guard: dropped a finished workshop download unread; workshop maps are paused while the client runs\n" );
			io_failure = true;
		}

		original( request, result, io_failure );
	}

}
