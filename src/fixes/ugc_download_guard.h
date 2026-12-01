#pragma once

#include "abi.h"
#include "detour.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// room a finished download of size bytes needs in the game's address
	// space before the game reads it: one block for the game's read buffer,
	// one for Steam's own read (a little bigger than the file), and one more
	// for what other threads allocate meanwhile (a load in progress), each
	// with headroom. two blocks with 16 MiB each still let Steam's read run
	// out of memory during a load (docs/re/steam_ugc.md), so the test errs on
	// dropping a download: one the game can't read now is retried at its
	// next start.
	inline constexpr std::size_t   ugc_download_blocks{ 3 };
	inline constexpr std::uint64_t ugc_download_headroom{ 64ull * 1024 * 1024 };

	// whether ugc_download_blocks blocks of size plus ugc_download_headroom
	// bytes can be committed side by side right now. each is committed, held
	// until all are and then freed, so the answer costs a few system calls
	// and no memory once it returns. false for a size no 32-bit block holds.
	bool ugc_download_fits( std::uint64_t size ) noexcept;

	// ugc_download_guard (#193): the stock game syncs the player's subscribed
	// workshop maps in the background (BaseModPanel through its UGC request
	// manager) and reads each finished download whole into one buffer.
	// a big map (a 242 MiB one on the account that found it) doesn't fit in
	// the 32-bit game's address space once a level is loaded, and tier0 then
	// stops the game ("OUT OF MEMORY", abort). the guard looks at the
	// download's size before the game's handler runs and, when room for it
	// isn't free, hands the handler a failed download instead: the game logs
	// its own download error, drops the request and tries again at its next
	// start. downloads that fit are untouched. everything on the game thread,
	// from Steam's callback dispatch.
	class UgcDownloadGuard {
	public:
		UgcDownloadGuard( ) = default;
		~UgcDownloadGuard( );
		UgcDownloadGuard( const UgcDownloadGuard& )            = delete;
		UgcDownloadGuard& operator=( const UgcDownloadGuard& ) = delete;

		// detours the game's download-finished handler; false, changing
		// nothing, when the signature isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_downloaded.installed( );
		}

		// downloads handed to the game as failed so far.
		std::uint32_t dropped_count( ) const noexcept {
			return m_dropped.load( std::memory_order_relaxed );
		}

	private:
		// the game's handler: a member of its file request, given Steam's
		// call result and whether Steam's I/O failed.
		using downloaded_fn_t = void( P2SR_THISCALL* )( void* request, const void* result, bool io_failure );

		static void P2SR_THISCALL_HOOK Downloaded( void* request P2SR_EDX, const void* result, bool io_failure );

		static UgcDownloadGuard* m_instance;
		// the detour's trampoline outlives a remove( ) that another tool's
		// later patch keeps in place, so the hook reaches it on its own.
		static std::atomic< downloaded_fn_t > m_original;

		Detour                       m_downloaded;
		std::ptrdiff_t               m_result_offset{ };
		std::ptrdiff_t               m_size_offset{ };
		std::ptrdiff_t               m_name_offset{ };
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_dropped{ };
	};

}
