#pragma once

#include "abi.h"
#include "detour.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// how the guard keeps workshop maps from downloading: it turns every
	// download away before Steam is asked (refused), or, when the game's
	// download start wasn't found, lets Steam fetch the file and drops it
	// before the game reads it (dropped, the fail-closed fallback).
	enum class ugc_guard_mode_t : std::uint8_t {
		off,
		refused,
		dropped,
	};

	// the mode the hooks found give: the download start wins, the finished
	// handler is the fallback. Pure, for the tests.
	ugc_guard_mode_t ugc_guard_mode( bool start_hooked, bool finished_hooked ) noexcept;

	// whether the finished handler hands the game a failed download: only in
	// the fallback, with the row on, for a download Steam says it finished
	// (one that failed already takes the game's own failure path). Pure, for
	// the tests.
	bool ugc_drop_finished( ugc_guard_mode_t mode, bool enabled, bool io_failure ) noexcept;

	// the row's p2sr_status detail: which mode is active, whether the sync
	// itself is stopped, and how many downloads were refused or dropped.
	void ugc_guard_status( ugc_guard_mode_t mode, bool sync_stopped, std::uint32_t count, char* out, std::size_t size ) noexcept;

	// ugc_download_guard (#193, #382, docs/re/steam_ugc.md): workshop maps
	// don't download while the client runs. the stock game syncs the
	// player's subscribed workshop maps in the background (BaseModPanel asks
	// Steam for the subscribed files, then queues each map and thumbnail with
	// its UGC request manager, which starts a Steam download for each), and a
	// big map read whole into the 32-bit game's memory used to stop the game.
	// while the row is on, the guard
	// - drops Steam's list of subscribed files before BaseModPanel queues
	//   anything, so the sync never starts (and the game logs nothing);
	// - turns away every download the request manager would still start
	//   (the player's own published puzzles, a map subscribed while the game
	//   runs) the way the game fails one itself, before Steam is asked;
	// - only when the download start isn't found: hands the game every
	//   finished download as failed, so nothing downloaded is read.
	// everything on the game thread, from the menu's and Steam's callbacks.
	class UgcDownloadGuard {
	public:
		UgcDownloadGuard( ) = default;
		~UgcDownloadGuard( );
		UgcDownloadGuard( const UgcDownloadGuard& )            = delete;
		UgcDownloadGuard& operator=( const UgcDownloadGuard& ) = delete;

		// detours the download start and the subscribed-files handler, or
		// the finished handler when the start isn't found; false, changing
		// nothing, when no download can be stopped on this OS or build.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return mode( ) != ugc_guard_mode_t::off;
		}

		ugc_guard_mode_t mode( ) const noexcept {
			return ugc_guard_mode( m_started.installed( ), m_finished.installed( ) );
		}

		// whether the subscribed-files handler is detoured too.
		bool sync_stopped( ) const noexcept {
			return m_subscribed.installed( );
		}

		// downloads refused or dropped so far.
		std::uint32_t count( ) const noexcept {
			return m_count.load( std::memory_order_relaxed );
		}

	private:
		// BaseModPanel's handler of Steam's list of subscribed files: given
		// the call result and whether Steam's I/O failed.
		using subscribed_fn_t = void( P2SR_THISCALL* )( void* panel, const void* result, bool io_failure );
		// a UGC file request's start: the file's 64-bit handle, its folder
		// and name, a priority and whether to download even when the file is
		// on disk. returns the request's new state.
		using start_fn_t = int( P2SR_THISCALL* )( void* request, std::uint32_t handle_low, std::uint32_t handle_high, const char* folder, const char* file, int priority, bool force );
		// the request's handler of a finished download: given Steam's call
		// result and whether Steam's I/O failed.
		using finished_fn_t = void( P2SR_THISCALL* )( void* request, const void* result, bool io_failure );

		static void P2SR_THISCALL_HOOK Subscribed( void* panel P2SR_EDX, const void* result, bool io_failure );
		static int P2SR_THISCALL_HOOK  Start( void* request P2SR_EDX, std::uint32_t handle_low, std::uint32_t handle_high, const char* folder, const char* file, int priority, bool force );
		static void P2SR_THISCALL_HOOK Finished( void* request P2SR_EDX, const void* result, bool io_failure );

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		static UgcDownloadGuard* m_instance;
		// a detour's trampoline outlives a remove( ) that another tool's
		// later patch keeps in place, so each hook reaches it on its own.
		static std::atomic< subscribed_fn_t > m_subscribed_original;
		static std::atomic< start_fn_t >      m_start_original;
		static std::atomic< finished_fn_t >   m_finished_original;

		Detour                       m_subscribed;
		Detour                       m_started;
		Detour                       m_finished;
		std::ptrdiff_t               m_subscribed_total{ };
		std::ptrdiff_t               m_request_state{ };
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_count{ };
		bool                         m_sync_logged{ };
	};

}
