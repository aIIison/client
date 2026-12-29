#include "ugc_download_guard.h"

#include "console.h"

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

	std::string ugc_guard_status( ugc_guard_mode_t mode, std::uint32_t dropped ) {
		if( mode == ugc_guard_mode_t::paused )
			return "the game's own workshop sync is paused";

		if( mode == ugc_guard_mode_t::dropped )
			return "fallback, " + std::to_string( dropped ) + " finished downloads dropped unread";

		// no hook is in.
		return { };
	}

	UgcDownloadGuard::UgcDownloadGuard( )
	    : Feature{ "ugc_download_guard",
	               "the game doesn't download your subscribed workshop maps by itself while the client runs; the ones "
	               "you pick still download" } {
		goes_in( stage_t::first_frame );
	}

	UgcDownloadGuard::~UgcDownloadGuard( ) {
		remove( );
	}

	void UgcDownloadGuard::install( ) {
		// the hooks find this object through m_instance, so that comes first.
		m_dropped.store( 0, std::memory_order_relaxed );
		m_paused_logged = false;
		m_instance      = this;

		// hold the workshop manager, when its update is found.
		if( m_Update.install< &Update >( &sdk::CWorkshopManager::Update ) )
			return;

		// else Steam still fetches each file, but the game never reads one.
		if( m_Steam_OnUGCDownload.install< &Steam_OnUGCDownload >( &sdk::CUGCFileRequest::Steam_OnUGCDownload ) )
			return;

		fail( "neither the game's workshop update nor its download-finished handler was found on this build; workshop "
		      "maps download and a big one can stop the game" );
	}

	void UgcDownloadGuard::remove( ) {
		m_Update.remove( );
		m_Steam_OnUGCDownload.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::string UgcDownloadGuard::detail( ) const {
		return ugc_guard_status( mode( ), m_dropped.load( std::memory_order_relaxed ) );
	}

	void UgcDownloadGuard::Update( sdk::CWorkshopManager* manager ) {
		// on hold: the queued requests wait, and Steam is asked for nothing.
		UgcDownloadGuard* guard = m_instance;
		if( guard && guard->on( ) ) {
			if( !guard->m_paused_logged ) {
				console_detail( "[p2sr] ugc_download_guard: the game's own workshop sync is paused; only maps you "
				                "pick are downloaded\n" );
				guard->m_paused_logged = true;
			}

			return;
		}

		m_Update.original( manager );
	}

	void UgcDownloadGuard::Steam_OnUGCDownload( sdk::CUGCFileRequest* request, const void* result, bool io_failure ) {
		// a failed download makes the handler log its error, drop the request and read nothing.
		UgcDownloadGuard* guard = m_instance;

		if( guard && ugc_drop_finished( guard->mode( ), guard->on( ), io_failure ) ) {
			guard->m_dropped.fetch_add( 1, std::memory_order_relaxed );
			console_detail( "[p2sr] ugc_download_guard: dropped a finished workshop download of the game's own unread; only maps "
			                "you pick are downloaded\n" );
			io_failure = true;
		}

		m_Steam_OnUGCDownload.original( request, result, io_failure );
	}

}
