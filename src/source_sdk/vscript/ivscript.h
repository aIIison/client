#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// a script that a machine compiled.
	struct HSCRIPT__;
	using HSCRIPT = HSCRIPT__*;

	enum ScriptLanguage_t : int {
		SL_NONE,
		SL_GAMEMONKEY,
		SL_SQUIRREL,
	};

	enum ScriptStatus_t : int {
		SCRIPT_ERROR = -1,
		SCRIPT_DONE,
		SCRIPT_RUNNING,
	};

	// a machine that compiles and runs scripts (docs/re/vscript.md). the server has one per level, and so has the client.
	// MSVC puts the overloads of Run in the reverse of the header's order, GCC doesn't.
	class IScriptVM final : public Interface {
	public:
		union {
			Virtual< const char*( ), 5 > GetLanguageName;

			// a text that is compiled and run at once, without a name.
			Virtual< ScriptStatus_t( const char* script, bool wait ), 10, 8 > Run;

			// id is the script's name in the game's messages; null for none.
			Virtual< HSCRIPT( const char* script, const char* id ), 11, 9 > CompileScript;
		};
	};
	static_assert( sizeof( IScriptVM ) == 1, "nothing may stand before a Virtual" );

	// vscript's maker of them.
	class IScriptManager final : public Interface {
	public:
		static constexpr const char* version{ "VScriptManager009" };

		union {
			Virtual< IScriptVM*( ScriptLanguage_t language ), 8 > CreateVM;
			Virtual< void( IScriptVM* vm ), 9 >                   DestroyVM;
		};
	};
	static_assert( sizeof( IScriptManager ) == 1, "nothing may stand before a Virtual" );

}
