#pragma once

#include "abi.h"
#include "detour.h"
#include "portal2_context.h"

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

	// ugc_download_guard (docs/re/steam_ugc.md): workshop maps don't download while the client runs. the
	// stock game fetches every map the player subscribed to, published or played in the background, and
	// reading a big one whole into its 32-bit memory used to stop it. while the row is on, the workshop
	// manager's update doesn't run, so the requests stay queued. without that update, every finished
	// download is handed over as failed instead. game thread only.
	class UgcDownloadGuard {
	public:
		UgcDownloadGuard( ) = default;
		~UgcDownloadGuard( );
		UgcDownloadGuard( const UgcDownloadGuard& )            = delete;
		UgcDownloadGuard& operator=( const UgcDownloadGuard& ) = delete;

		// detours the manager's update, or the finished handler when that isn't found. false, changing
		// nothing, when neither is on this OS or build.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return mode( ) != ugc_guard_mode_t::off;
		}

		ugc_guard_mode_t mode( ) const noexcept {
			return ugc_guard_mode( m_update.installed( ), m_finished.installed( ) );
		}

		// finished downloads dropped so far (the fallback).
		std::uint32_t dropped_count( ) const noexcept {
			return m_dropped.load( std::memory_order_relaxed );
		}

	private:
		// the workshop manager's per-frame update.
		using update_fn_t = void( P2SR_THISCALL* )( void* manager );

		// a file request's handler of a finished download, given Steam's result and whether Steam's I/O
		// failed.
		using finished_fn_t = void( P2SR_THISCALL* )( void* request, const void* result, bool io_failure );

		static void P2SR_THISCALL_HOOK Update( void* manager P2SR_EDX );
		static void P2SR_THISCALL_HOOK Finished( void* request P2SR_EDX, const void* result, bool io_failure );

		static UgcDownloadGuard* m_instance;

		// static: when another tool patched over ours, remove( ) leaves the detour in, and it still needs
		// the original.
		static std::atomic< update_fn_t >   m_update_original;
		static std::atomic< finished_fn_t > m_finished_original;

		Detour                       m_update;
		Detour                       m_finished;
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_dropped{ };

		// the pause was logged, once for the session.
		bool m_paused_logged{ };
	};

}
