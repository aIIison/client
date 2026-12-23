#pragma once

#include "address.h"
#include "hook.h"
#include "portal2_context.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// no_weapon_sway: the portal gun doesn't lag behind the view as the player turns. the client's view
	// model moves itself back along the last facing in CalcViewModelLag, each frame. while the row is on,
	// that function returns at once and leaves the position and angles alone. off, the game's bytes are
	// back. only this client's view changes. game thread only.
	class ViewmodelSway {
	public:
		ViewmodelSway( ) = default;
		~ViewmodelSway( );
		ViewmodelSway( const ViewmodelSway& )            = delete;
		ViewmodelSway& operator=( const ViewmodelSway& ) = delete;

		// finds the function, but patches nothing until set_enabled( true ). false when the signature isn't
		// on this OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		// on writes a return over the function's start, off puts the game's bytes back.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return static_cast< bool >( m_function );
		}

		bool enabled( ) const noexcept {
			return m_patch.installed( );
		}

	private:
		Address                     m_function;
		std::vector< std::uint8_t > m_original;
		std::vector< std::uint8_t > m_return;
		BytePatch                   m_patch;
	};

}
