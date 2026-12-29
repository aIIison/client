#pragma once

// the D3D9 API the renderer speaks to DXVK. <d3d9.h> is the Windows SDK's on
// Windows and DXVK-native's (third_party/dxvk_native_headers) on Linux, so
// code including this needs no per-OS branches (docs/style.md).
#include <d3d9.h>

#include <cstdint>

namespace p2sr {
	// for D3DRS_COLORWRITEENABLE: a draw writes the colour and the alpha.
	inline constexpr unsigned long all_colours{ D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
	                                            D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA };

	// an owning COM reference that works on both OSes (WRL's ComPtr exists
	// only on Windows). Release on destruction or reset.
	template < typename interface_t >
	class com_ptr {
	public:
		~com_ptr( ) {
			reset( );
		}

		com_ptr( ) = default;

		com_ptr( const com_ptr& )            = delete;
		com_ptr& operator=( const com_ptr& ) = delete;

		com_ptr( com_ptr&& other ) noexcept : m_pointer{ other.m_pointer } {
			other.m_pointer = nullptr;
		}

		com_ptr& operator=( com_ptr&& other ) noexcept {
			if( this != &other ) {
				reset( );
				m_pointer       = other.m_pointer;
				other.m_pointer = nullptr;
			}

			return *this;
		}

		interface_t* get( ) const noexcept {
			return m_pointer;
		}

		interface_t* operator->( ) const noexcept {
			return m_pointer;
		}

		explicit operator bool( ) const noexcept {
			return m_pointer != nullptr;
		}

		// release the current object and hand out the slot for a create call.
		interface_t** put( ) noexcept {
			reset( );
			return &m_pointer;
		}

		void reset( ) noexcept {
			if( m_pointer ) {
				m_pointer->Release( );
				m_pointer = nullptr;
			}
		}

	private:
		interface_t* m_pointer{ };
	};
}
