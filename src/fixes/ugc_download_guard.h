#pragma once

#include "abi.h"
#include "detour.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// how the guard keeps workshop maps from downloading: it holds the
	// game's workshop manager, so nothing queued is ever asked of Steam
	// (paused), or, when that manager wasn't found, lets Steam fetch each
	// file and drops it before the game reads it (dropped, the fail-closed
	// fallback).
	enum class ugc_guard_mode_t : std::uint8_t {
		off,
		paused,
		dropped,
	};

	// the mode the hooks found give: the manager's update wins, the finished
	// handler is the fallback. Pure, for the tests.
	ugc_guard_mode_t ugc_guard_mode( bool update_hooked, bool finished_hooked ) noexcept;

	// whether the finished handler hands the game a failed download: only in
	// the fallback, with the row on, for a download Steam says it finished
	// (one that failed already takes the game's own failure path). Pure, for
	// the tests.
	bool ugc_drop_finished( ugc_guard_mode_t mode, bool enabled, bool io_failure ) noexcept;

	// the row's p2sr_status detail: which mode is active, and in the
	// fallback how many downloads were dropped.
	void ugc_guard_status( ugc_guard_mode_t mode, std::uint32_t dropped, char* out, std::size_t size ) noexcept;

	// ugc_download_guard (#193, #382, docs/re/steam_ugc.md): workshop maps
	// don't download while the client runs. the stock game syncs the
	// player's workshop maps in the background: BaseModPanel lists the
	// subscribed, published and played files and queues a request for each,
	// and the game's workshop manager, updated every frame, asks Steam for
	// each file's details and then downloads the map and its thumbnail. a big
	// map read whole into the 32-bit game's memory used to stop the game
	// (#193). while the row is on, the manager's update doesn't run: the
	// requests stay queued and nothing is asked of Steam or downloaded. only
	// when that update isn't found does the guard fall back to handing the
	// game every finished download as failed, so nothing downloaded is read.
	// everything on the game thread.
	class UgcDownloadGuard {
	public:
		UgcDownloadGuard( ) = default;
		~UgcDownloadGuard( );
		UgcDownloadGuard( const UgcDownloadGuard& )            = delete;
		UgcDownloadGuard& operator=( const UgcDownloadGuard& ) = delete;

		// detours the workshop manager's update, or the download-finished
		// handler when the update isn't found; false, changing nothing, when
		// neither is on this OS or build.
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
		// the file request's handler of a finished download: given Steam's
		// call result and whether Steam's I/O failed.
		using finished_fn_t = void( P2SR_THISCALL* )( void* request, const void* result, bool io_failure );

		static void P2SR_THISCALL_HOOK Update( void* manager P2SR_EDX );
		static void P2SR_THISCALL_HOOK Finished( void* request P2SR_EDX, const void* result, bool io_failure );

		static UgcDownloadGuard* m_instance;
		// a detour's trampoline outlives a remove( ) that another tool's
		// later patch keeps in place, so each hook reaches it on its own.
		static std::atomic< update_fn_t >   m_update_original;
		static std::atomic< finished_fn_t > m_finished_original;

		Detour                       m_update;
		Detour                       m_finished;
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_dropped{ };
		// the first held update logs that the sync is paused, once.
		bool m_paused_logged{ };
	};

}
