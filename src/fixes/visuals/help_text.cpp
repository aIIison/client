#include "help_text.h"

#include "client.h"

#include <cstddef>
#include <vector>

namespace p2sr {

	HelpText::HelpText( ) : SelfAdding{ "help_text", stage_t::first_frame } {
	}

	HelpText::~HelpText( ) {
		remove( );
	}

	void HelpText::install( ) {
		// one of the two still helps.
		client( ).require( patch( ),
		                   "help text: the engine's or vstdlib's help format wasn't found on this build; descriptions "
		                   "printed with it stop after 80 characters" );
	}

	bool HelpText::patch( ) {
		const std::vector< std::uint8_t > full( std::begin( help_format_full ), std::end( help_format_full ) );
		bool                              patched = true;

		// both modules get their try, so one that is missing doesn't keep the other from working.
		for( std::size_t index = 0; index < std::size( m_patches ); ++index ) {
			const Address text = sdk::help_formats[ index ].find( ).mark( 1 ).m_start;
			if( !text ) {
				patched = false;
				continue;
			}

			// the bytes there now, as the signature matched them.
			const auto*                       bytes = text.as< const std::uint8_t* >( );
			const std::vector< std::uint8_t > original( bytes, bytes + full.size( ) );
			patched = m_patches[ index ].install( text.as< void* >( ), original, full ) && patched;
		}

		return patched;
	}

	void HelpText::remove( ) {
		for( BytePatch& patch : m_patches )
			patch.remove( );
	}

}
