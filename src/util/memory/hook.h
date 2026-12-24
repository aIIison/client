#pragma once

#include "module.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// hooks that remove themselves. each writes only over the bytes it expects, and a later owner wins: bytes that changed
// after installing are never written over. removing returns false when the bytes were no longer ours, which ends the
// hook too, or when the page couldn't be written, which leaves it installed.
namespace p2sr {

	// replaces one virtual method, by its entry in the method table.
	class VmtHook {
	public:
		VmtHook( ) = default;
		~VmtHook( );
		VmtHook( const VmtHook& )            = delete;
		VmtHook& operator=( const VmtHook& ) = delete;

		bool install( void** method, void* replacement );
		bool remove( );

		// what the entry pointed at before: the method, or an earlier hook. it stays after a removal that another
		// tool's later hook prevented, as that hook still calls the replacement.
		void* previous( ) const noexcept {
			return m_previous;
		}

		template < typename function_t >
		function_t previous( ) const noexcept {
			return reinterpret_cast< function_t >( m_previous );
		}

		void** method( ) const noexcept {
			return m_method;
		}

		bool installed( ) const noexcept {
			return m_installed;
		}

	private:
		void**      m_method{ };
		void*       m_previous{ };
		void*       m_replacement{ };
		ModuleWatch m_owner;
		bool        m_installed{ };
	};

	// replaces a sequence of bytes, e.g. a conditional branch.
	class BytePatch {
	public:
		BytePatch( ) = default;
		~BytePatch( );
		BytePatch( const BytePatch& )            = delete;
		BytePatch& operator=( const BytePatch& ) = delete;

		// expected and replacement have the same length.
		bool install( void* address, const std::vector< std::uint8_t >& expected,
		              const std::vector< std::uint8_t >& replacement );
		bool remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

	private:
		std::uint8_t*               m_address{ };
		std::vector< std::uint8_t > m_original;
		std::vector< std::uint8_t > m_patched;
		ModuleWatch                 m_owner;
		bool                        m_installed{ };
	};

	// replaces the call at one place with a call to a function of ours.
	class CallSitePatch {
	public:
		// expected is every instruction the call replaces, at least the call's five bytes.
		bool install( void* address, const std::vector< std::uint8_t >& expected, void* replacement );

		bool remove( ) {
			return m_patch.remove( );
		}

		bool installed( ) const noexcept {
			return m_patch.installed( );
		}

	private:
		BytePatch m_patch;
	};
}
