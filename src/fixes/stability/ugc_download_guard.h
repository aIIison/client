#pragma once

#include "client/workshop.h"
#include "typed_hook.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// how the guard keeps workshop maps from downloading. paused: the game's workshop manager doesn't run,
	// so it asks Steam for nothing. dropped, for when that manager wasn't found: Steam fetches each file,
	// but the game never reads it.
	enum class ugc_guard_mode_t : std::uint8_t {
		off,
		paused,
		dropped,
	};

	// the mode for the hooks that went in: the manager's update wins over the finished handler.
	ugc_guard_mode_t ugc_guard_mode( bool update_hooked, bool finished_hooked ) noexcept;

	// whether to tell the game a finished download failed: only in the fallback, with the row on, and when
	// Steam says it worked. one that failed already takes the game's own way.
	bool ugc_drop_finished( ugc_guard_mode_t mode, bool enabled, bool io_failure ) noexcept;

	// the row's text for p2sr_status: the mode, and how many downloads the fallback dropped.
	void ugc_guard_status( ugc_guard_mode_t mode, std::uint32_t dropped, char* out, std::size_t size ) noexcept;

	// ugc_download_guard (docs/re/steam_ugc.md): workshop maps don't download while the client runs, as reading a big
	// one whole into 32-bit memory used to stop the game. while the row is on, the workshop manager's update doesn't
	// run, so the requests stay queued. finished downloads are handed over as failed without it. game thread only.
	class UgcDownloadGuard {
	public:
		UgcDownloadGuard( ) = default;
		~UgcDownloadGuard( );
		UgcDownloadGuard( const UgcDownloadGuard& )            = delete;
		UgcDownloadGuard& operator=( const UgcDownloadGuard& ) = delete;

		// hooks the manager's update, or the finished handler when that isn't found. false, changing nothing, when
		// neither is on this OS or build.
		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return mode( ) != ugc_guard_mode_t::off;
		}

		ugc_guard_mode_t mode( ) const noexcept {
			return ugc_guard_mode( m_Update.installed( ), m_Steam_OnUGCDownload.installed( ) );
		}

		// finished downloads dropped so far (the fallback).
		std::uint32_t dropped_count( ) const noexcept {
			return m_dropped.load( std::memory_order_relaxed );
		}

	private:
		static void Update( sdk::CWorkshopManager* manager );
		static void Steam_OnUGCDownload( sdk::CUGCFileRequest* request, const void* result, bool io_failure );

		static UgcDownloadGuard* m_instance;

		static inline Hook< void( sdk::CWorkshopManager* ) >                   m_Update;
		static inline Hook< void( sdk::CUGCFileRequest*, const void*, bool ) > m_Steam_OnUGCDownload;

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_dropped{ };

		// the pause was logged, once for the session.
		bool m_paused_logged{ };
	};

}
