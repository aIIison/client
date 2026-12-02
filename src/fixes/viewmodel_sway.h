#pragma once

#include "address.h"
#include "hook.h"
#include "portal2_context.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// the entry no_weapon_sway rewrites, from the signatures' text: original
	// is the function's first bytes as the signature fixes them, patched the
	// replacement, as many bytes. false, leaving both empty, when the
	// replacement is empty, longer than the signature or meets a wildcard.
	bool entry_patch( const char* signature, const char* replacement, std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& patched );

	// no_weapon_sway (#546): the portal gun no longer lags behind the view
	// as the player turns. The client's view model calls CalcViewModelLag
	// each frame to move itself back along the last facing; while the row is
	// on, the function returns at once and leaves the position and angles it
	// was given as they are. Off, the game's bytes are back: nothing is
	// patched and nothing runs. Only this client's view changes. Everything
	// on the game thread.
	class ViewmodelSway {
	public:
		ViewmodelSway( ) = default;
		~ViewmodelSway( );
		ViewmodelSway( const ViewmodelSway& )            = delete;
		ViewmodelSway& operator=( const ViewmodelSway& ) = delete;

		// finds the function; patches nothing until set_enabled( true ).
		// false when the signature isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		// on writes the return over the entry, off puts the game's bytes back.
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
