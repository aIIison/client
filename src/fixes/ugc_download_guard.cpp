#include "ugc_download_guard.h"

#include "console.h"
#include "fixes_signatures.h"
#include "os.h"

#include <cstring>
#include <limits>

namespace p2sr {

	namespace {
		// Steamworks' EResult for a successful call.
		constexpr std::int32_t steam_result_ok{ 1 };
	}

	UgcDownloadGuard*                                  UgcDownloadGuard::m_instance{ };
	std::atomic< UgcDownloadGuard::downloaded_fn_t > UgcDownloadGuard::m_original{ };

	bool ugc_download_fits( std::uint64_t size ) noexcept {
		const std::uint64_t block = size + ugc_download_headroom;
		if( block > ( std::numeric_limits< std::size_t >::max )( ) )
			return false;

		void* held[ ugc_download_blocks ]{ };
		bool  fits = true;
		for( std::size_t index = 0; index < ugc_download_blocks && fits; ++index ) {
			held[ index ] = os::allocate_pages( static_cast< std::size_t >( block ), os::protection_t::none );
			fits          = held[ index ] != nullptr;
		}
		for( void* pages : held )
			os::free_pages( pages, static_cast< std::size_t >( block ) );

		return fits;
	}

	UgcDownloadGuard::~UgcDownloadGuard( ) {
		remove( );
	}

	bool UgcDownloadGuard::install( const portal2_modules_t& modules ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || installed( ) || !modules.m_client || !game || !game->ugc_download_finished )
			return false;

		const Address handler = modules.m_client.find( game->ugc_download_finished );
		if( !handler )
			return false;

		m_result_offset = game->ugc_download_result;
		m_size_offset   = game->ugc_download_size;
		m_name_offset   = game->ugc_download_name;
		m_dropped.store( 0, std::memory_order_relaxed );
		m_instance = this;
		if( !m_downloaded.install( handler.as< void* >( ), game->ugc_download_finished_prologue, reinterpret_cast< void* >( &Downloaded ) ) ) {
			m_instance = nullptr;
			return false;
		}
		m_original.store( reinterpret_cast< downloaded_fn_t >( m_downloaded.trampoline( ) ), std::memory_order_release );
		return true;
	}

	void UgcDownloadGuard::remove( ) {
		if( m_downloaded.remove( ) )
			m_original.store( nullptr, std::memory_order_release );
		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK UgcDownloadGuard::Downloaded( void* request P2SR_EDX, const void* result, bool io_failure ) {
		const downloaded_fn_t original = m_original.load( std::memory_order_acquire );
		if( !original )
			return;

		// the handler itself turns away a failed call or a size of 0 or less;
		// only a download it would read is checked.
		UgcDownloadGuard* guard = m_instance;
		if( guard && result && !io_failure && guard->m_enabled.load( std::memory_order_relaxed ) ) {
			const auto*  bytes = static_cast< const std::uint8_t* >( result );
			std::int32_t code{ };
			std::int32_t size{ };
			std::memcpy( &code, bytes + guard->m_result_offset, sizeof( code ) );
			std::memcpy( &size, bytes + guard->m_size_offset, sizeof( size ) );
			if( code == steam_result_ok && size > 0 && !ugc_download_fits( static_cast< std::uint64_t >( size ) ) ) {
				guard->m_dropped.fetch_add( 1, std::memory_order_relaxed );
				char name[ 64 ]{ };
				std::memcpy( name, bytes + guard->m_name_offset, sizeof( name ) - 1 );
				console_print( "[p2sr] ugc_download_guard: a %d-byte workshop download (%s) doesn't fit in the game's memory now; handed to the game as failed instead of stopping the game\n",
				               size, name );
				io_failure = true;
			}
		}

		original( request, result, io_failure );
	}

}
