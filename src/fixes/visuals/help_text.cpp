#include "help_text.h"

#include "client.h"
#include "fixes.h"
#include "signature_patch.h"

#include <cstdint>
#include <iterator>
#include <vector>

namespace p2sr {

	HelpText::HelpText( ) : SelfAdding{ "help_text", stage_t::first_frame } {
		needs< Fixes >( );
	}

	HelpText::~HelpText( ) {
		remove( );
	}

	void HelpText::install( ) {
		// one of the two still helps.
		client( ).require( patch( get< Fixes >( ).modules( ) ),
		                   "help text: the engine's or vstdlib's help format wasn't found on this build; descriptions "
		                   "printed with it stop after 80 characters" );
	}

	bool HelpText::patch( const portal2_modules_t& modules ) {
		// the end of the format, and what replaces it.
		const std::vector< std::uint8_t > full( std::begin( help_format_full ), std::end( help_format_full ) );
		std::vector< std::uint8_t >       original;
		if( !signature_patch( help_format, help_format_text, full, original ) )
			return false;

		// both modules get their try, so one that is missing doesn't keep the other from working.
		const Address engine_format  = modules.m_engine.find( help_format ).add( help_format_text );
		const Address vstdlib_format = modules.m_vstdlib.find( help_format ).add( help_format_text );

		const bool engine  = m_engine.install( engine_format.as< void* >( ), original, full );
		const bool vstdlib = m_vstdlib.install( vstdlib_format.as< void* >( ), original, full );

		return engine && vstdlib;
	}

	void HelpText::remove( ) {
		m_engine.remove( );
		m_vstdlib.remove( );
	}

}
