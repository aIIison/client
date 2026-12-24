#pragma once

#include "linux_build.h"
#include "on_linux.h"
#include "vmt.h"

namespace p2sr {

	// the entry of a virtual function in its class's method table. null for an object without one.
	template < typename function_t >
	struct slot_address_t {
		void** m_slot{ };

		explicit operator bool( ) const noexcept {
			return m_slot != nullptr;
		}
	};

	template < typename function_t, int slot_on_windows, int slot_on_linux = slot_on_windows >
	class Virtual;

	// a virtual function of one of the game's classes, by its slot. it holds no data, so all of a class's stand in one
	// union at the object's start, which is how each finds the object it belongs to.
	//     class IPanel {
	//     public:
	//         union {
	//             Virtual< void( bool visible ), 14 > SetVisible;
	//             Virtual< bool( ), 15 >              Visible;
	//         };
	//     };
	//     panel->Visible( );    calls it, and &panel->Visible is its slot, for a Hook
	template < typename return_t, typename... args_t, int slot_on_windows, int slot_on_linux >
	class Virtual< return_t( args_t... ), slot_on_windows, slot_on_linux > {
	public:
		return_t operator( )( args_t... arguments ) const {
			return call_virtual< return_t, args_t... >( object( ), slot, arguments... );
		}

		slot_address_t< return_t( args_t... ) > operator&( ) const noexcept {
			return { vmt_slot( object( ), slot ) };
		}

	private:
		static constexpr int slot{ os::linux_build ? slot_on_linux : slot_on_windows };

		void* object( ) const noexcept {
			return const_cast< Virtual* >( this );
		}
	};

}
