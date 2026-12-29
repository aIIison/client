#pragma once

#include "component.h"
#include "hook.h"
#include "tier1/convar.h"

#include <cstdint>
#include <iterator>

namespace p2sr {

	// what becomes of the part of the game's format that is for the help text (sdk::help_formats).
	inline constexpr std::uint8_t help_format_full[]{ '%', 's', '\n', '\0' };

	// a console command's or variable's help text in full (docs/re/console.md). the game prints it with a
	// format that stops after 80 characters: one copy in the engine (help, a variable typed without a
	// value) and one in vstdlib (find). while installed, both print all of it. always on.
	class HelpText : public SelfAdding< HelpText, Component > {
	public:
		HelpText( );
		~HelpText( ) override;

		void install( ) override;
		void remove( ) override;

	private:
		// patches each module on its own. false when the format wasn't found in one of them.
		bool patch( );

		BytePatch m_patches[ std::size( sdk::help_formats ) ];
	};

}
