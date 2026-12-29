#pragma once

#include "hook.h"
#include "portal2_context.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the game's format, "%-80s - %.80s\n", where the description starts in it, and what that becomes.
	inline constexpr const char*  help_format{ "25 2D 38 30 73 20 2D 20 25 2E 38 30 73 0A 00" };
	inline constexpr std::size_t  help_format_text{ 8 };
	inline constexpr std::uint8_t help_format_full[]{ '%', 's', '\n', '\0' };

	// a console command's or variable's help text in full (docs/re/console.md). the game prints it with a
	// format that stops after 80 characters: one copy in the engine (help, a variable typed without a
	// value) and one in vstdlib (find). while installed, both print all of it. always on.
	class HelpText {
	public:
		HelpText( ) = default;
		~HelpText( );
		HelpText( const HelpText& )            = delete;
		HelpText& operator=( const HelpText& ) = delete;

		// patches each module on its own. false when the format wasn't found in one of them.
		bool install( const portal2_modules_t& modules );
		void remove( );

	private:
		BytePatch m_engine;
		BytePatch m_vstdlib;
	};

}
