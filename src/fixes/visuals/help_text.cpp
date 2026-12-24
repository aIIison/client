#include "help_text.h"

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
		std::vector< std::uint8_t > original;
		std::vector< std::uint8_t > patched;
		if( !signature_patch( help_format, help_format_text, help_format_full, original, patched ) )
			return false;

		// both modules get their try, so one that is missing doesn't keep the other from working.
		const Address engine_format  = modules.m_engine.find( help_format ).add( help_format_text );
		const Address vstdlib_format = modules.m_vstdlib.find( help_format ).add( help_format_text );

		const bool engine  = m_engine.install( engine_format.as< void* >( ), original, patched );
		const bool vstdlib = m_vstdlib.install( vstdlib_format.as< void* >( ), original, patched );

		return engine && vstdlib;
	}

	void HelpText::remove( ) {
		m_engine.remove( );
		m_vstdlib.remove( );
	}

}
