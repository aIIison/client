#include "help_text.h"

#include "fixes_signatures.h"
#include "signature_patch.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	HelpText::~HelpText( ) {
		remove( );
	}

	bool HelpText::install( const portal2_modules_t& modules ) {
		remove( );

		// the end of the format, and what replaces it.
		const game::fixes_signatures_t* game = game::fixes( );
		std::vector< std::uint8_t >     original;
		std::vector< std::uint8_t >     patched;

		if( !game ||
		    !signature_patch( game->help_format, game->help_format_text, game->help_format_full, original, patched ) )
			return false;

		// both modules get their try, so one that is missing doesn't keep the other from working.
		const auto    offset         = static_cast< std::ptrdiff_t >( game->help_format_text );
		const Address engine_format  = modules.m_engine.find( game->help_format ).add( offset );
		const Address vstdlib_format = modules.m_vstdlib.find( game->help_format ).add( offset );

		const bool engine  = m_engine.install( engine_format.as< void* >( ), original, patched );
		const bool vstdlib = m_vstdlib.install( vstdlib_format.as< void* >( ), original, patched );

		return engine && vstdlib;
	}

	void HelpText::remove( ) {
		m_engine.remove( );
		m_vstdlib.remove( );
	}

}
