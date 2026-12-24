#include "ugc_download_guard.h"

#include "console.h"

#include <cstdio>

namespace p2sr {

	UgcDownloadGuard* UgcDownloadGuard::m_instance{ };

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

	bool UgcDownloadGuard::install( ) {
		if( m_instance || installed( ) )
			return false;

		// the hooks find this object through m_instance, so that comes first.
		m_dropped.store( 0, std::memory_order_relaxed );
		m_paused_logged = false;
		m_instance      = this;

		// hold the workshop manager, when its update is found.
		if( m_Update.install< &Update >( &sdk::CWorkshopManager::Update ) )
			return true;

		// else Steam still fetches each file, but the game never reads one.
		if( m_Steam_OnUGCDownload.install< &Steam_OnUGCDownload >( &sdk::CUGCFileRequest::Steam_OnUGCDownload ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void UgcDownloadGuard::remove( ) {
		m_Update.remove( );
		m_Steam_OnUGCDownload.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void UgcDownloadGuard::Update( sdk::CWorkshopManager* manager ) {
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

		m_Update.original( manager );
	}

	void UgcDownloadGuard::Steam_OnUGCDownload( sdk::CUGCFileRequest* request, const void* result, bool io_failure ) {
		// a failed download makes the handler log its error, drop the request and read nothing.
		UgcDownloadGuard* guard   = m_instance;
		const bool        enabled = guard && guard->m_enabled.load( std::memory_order_relaxed );

		if( guard && ugc_drop_finished( guard->mode( ), enabled, io_failure ) ) {
			guard->m_dropped.fetch_add( 1, std::memory_order_relaxed );
			console_detail( "[p2sr] ugc_download_guard: dropped a finished workshop download unread; workshop maps are "
			                "paused while the client runs\n" );
			io_failure = true;
		}

		m_Steam_OnUGCDownload.original( request, result, io_failure );
	}

}
