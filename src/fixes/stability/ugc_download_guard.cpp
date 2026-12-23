#include "ugc_download_guard.h"

#include "console.h"
#include "fixes_signatures.h"

#include <cstdio>

namespace p2sr {

	UgcDownloadGuard*                              UgcDownloadGuard::m_instance{ };
	std::atomic< UgcDownloadGuard::update_fn_t >   UgcDownloadGuard::m_update_original{ };
	std::atomic< UgcDownloadGuard::finished_fn_t > UgcDownloadGuard::m_finished_original{ };

	ugc_guard_mode_t ugc_guard_mode( bool update_hooked, bool finished_hooked ) noexcept {
		if( update_hooked )
			return ugc_guard_mode_t::paused;

		if( finished_hooked )
			return ugc_guard_mode_t::dropped;

		return ugc_guard_mode_t::off;
	}

	bool ugc_drop_finished( ugc_guard_mode_t mode, bool enabled, bool io_failure ) noexcept {
		return mode == ugc_guard_mode_t::dropped && enabled && !io_failure;
	}

	void ugc_guard_status( ugc_guard_mode_t mode, std::uint32_t dropped, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		// the mode in words, or nothing while no hook is in.
		switch( mode ) {
		case ugc_guard_mode_t::paused:
			std::snprintf( out, size, "workshop sync paused, nothing downloads" );
			break;
		case ugc_guard_mode_t::dropped:
			std::snprintf( out, size, "fallback, %u finished downloads dropped unread", dropped );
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
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_client || !game )
			return false;

		// the detours find this object through m_instance, so that comes first.
		m_dropped.store( 0, std::memory_order_relaxed );
		m_paused_logged = false;
		m_instance      = this;

		// hold the workshop manager, when its update is found.
		const Address update = game->ugc_workshop_update ? modules.m_client.find( game->ugc_workshop_update )
		                                                 : Address{ };
		if( update && m_update.install( update.as< void* >( ), game->ugc_workshop_update_prologue,
		                                reinterpret_cast< void* >( &Update ) ) ) {
			m_update_original.store( reinterpret_cast< update_fn_t >( m_update.trampoline( ) ),
			                         std::memory_order_release );

			return true;
		}

		// else Steam still fetches each file, but the game never reads one.
		const Address finished = game->ugc_download_finished ? modules.m_client.find( game->ugc_download_finished )
		                                                     : Address{ };
		if( finished && m_finished.install( finished.as< void* >( ), game->ugc_download_finished_prologue,
		                                    reinterpret_cast< void* >( &Finished ) ) ) {
			m_finished_original.store( reinterpret_cast< finished_fn_t >( m_finished.trampoline( ) ),
			                           std::memory_order_release );

			return true;
		}

		m_instance = nullptr;
		return false;
	}

	void UgcDownloadGuard::remove( ) {
		if( m_update.remove( ) )
			m_update_original.store( nullptr, std::memory_order_release );

		if( m_finished.remove( ) )
			m_finished_original.store( nullptr, std::memory_order_release );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK UgcDownloadGuard::Update( void* manager P2SR_EDX ) {
		// on hold: the queued requests wait, and Steam is asked for nothing.
		UgcDownloadGuard* guard = m_instance;
		if( guard && guard->m_enabled.load( std::memory_order_relaxed ) ) {
			if( !guard->m_paused_logged ) {
				console_detail( "[p2sr] ugc_download_guard: the game's workshop sync is paused; workshop maps don't "
				                "download while the client runs\n" );
				guard->m_paused_logged = true;
			}

			return;
		}

		if( const update_fn_t original = m_update_original.load( std::memory_order_acquire ) )
			original( manager );
	}

	void P2SR_THISCALL_HOOK UgcDownloadGuard::Finished( void* request P2SR_EDX, const void* result, bool io_failure ) {
		const finished_fn_t original = m_finished_original.load( std::memory_order_acquire );
		if( !original )
			return;

		// a failed download makes the handler log its error, drop the request and read nothing.
		UgcDownloadGuard* guard   = m_instance;
		const bool        enabled = guard && guard->m_enabled.load( std::memory_order_relaxed );

		if( guard && ugc_drop_finished( guard->mode( ), enabled, io_failure ) ) {
			guard->m_dropped.fetch_add( 1, std::memory_order_relaxed );
			console_detail( "[p2sr] ugc_download_guard: dropped a finished workshop download unread; workshop maps are "
			                "paused while the client runs\n" );
			io_failure = true;
		}

		original( request, result, io_failure );
	}

}
