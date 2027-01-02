#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the boot step's game-independent logic: reading the command line Steam hands
// p2sr.exe and building the one the game sees, Steam's library files, and the client's
// switches, which the core reads too. no OS calls, so the tests run it directly.
namespace p2sr::boot {
	// the game's executable; Steam's %command% starts with its full path.
	inline constexpr const char* game_executable_name = "portal2.exe";

	// what a Linux command runs for Portal 2: the start script, or the game
	// binary when someone starts it directly.
	inline constexpr const char* linux_game_programs[]{ "portal2.sh", "portal2_linux" };

	// Portal 2's Steam app id.
	inline constexpr const char* game_app_id = "620";

	// the switches the boot step adds unless the user already set them: no intro videos,
	// no background movie in the stock menu (the client's covers it), and the only
	// renderer we support.
	inline constexpr const char* default_switches[]{ "-novid", "-nomenuvid", "-vulkan" };

	// one argument of a command line, unquoted, with where it sits in the line.
	struct argument_t {
		std::string m_value;
		std::size_t m_begin;  // first character of the argument in the line
		std::size_t m_end;    // one past its last character
	};

	// what Steam (or the user) asked p2sr.exe to start.
	struct launch_t {
		std::string m_game_executable;  // the portal2.exe path from %command%, or empty
		std::string m_game_arguments;   // every argument after it, exactly as written
	};

	// splits a command line the way the MSVC runtime builds argv: the program
	// name ends at the next quote or blank, later arguments follow the
	// backslash and quote rules.
	std::vector< argument_t > split_command_line( const std::string& command_line );

	// splits arguments that don't start with a program name.
	std::vector< argument_t > split_arguments( const std::string& arguments );

	// the path's file name is portal2.exe, in any case.
	bool game_executable( const std::string& path );

	// p2sr.exe's own command line, split into the game it should start and
	// the arguments for it. without a portal2.exe path every argument is the
	// game's, and the game is found through Steam instead.
	launch_t parse_launch( const std::string& command_line );

	// a switch is present, compared without case the way tier0 does.
	bool switch_given( const std::string& arguments, const char* name );

	// what the client reads from the game's command line.
	struct launch_options_t {
		std::string m_data;            // -p2sr_data <path>: the user data folder; empty when absent
		std::string m_test_script;     // -p2sr_test <script>: a scripted in-game check (tests/in_game/)
		bool        m_safe;            // -p2sr_safe: start with every mod disabled
		bool        m_ui_test;         // -p2sr_ui_test: open the UI test document and capture the screen
		bool        m_no_focus_sleep;  // -p2sr_no_focus_sleep: turn no_focus_sleep on (background games)
	};

	// the client's switches in the game's argv (the program first). they
	// compare without case, as tier0 does; a value is the next argument
	// unless that is missing, empty or another switch ('-' or '+').
	launch_options_t parse_launch_options( const std::vector< std::string >& arguments );

	// the game's arguments with every missing default switch put in front, so
	// the user's own last argument still parses the way they wrote it.
	std::string with_default_switches( const std::string& arguments );

	// the command line the game sees: its own quoted path, then the arguments
	// with the default switches.
	std::string game_command_line( const std::string& game_executable, const std::string& arguments );

	// where Portal 2 sits in p2sr's Linux arguments: %command% may start with Steam's
	// runtime or other tools. command.size( ) when they are only switches for the game
	// (a start from the desktop entry), which is then found through Steam.
	std::size_t linux_game_index( const std::vector< std::string >& command );

	// the game's own part of such a command: from the start script (or the game binary) on, without Steam's tools in
	// front of it. a command without either stays whole.
	std::vector< std::string > linux_game_part( const std::vector< std::string >& command );

	// puts the start script of the game in game_folder in front of switches alone, and tells it which game to start, as
	// Steam's own line does: on Linux the engine starts "hl2" without a -game.
	void add_linux_game( std::vector< std::string >& command, const std::string& game_folder );

	// whether the game in such a command would get this system's libraries alone: nothing of Steam's runtime stands in
	// front of it. false for a command without the game.
	bool lacks_steam_runtime( const std::vector< std::string >& command );

	// puts the runtime's start script right in front of the game.
	void add_steam_runtime( std::vector< std::string >& command, const std::string& start_script );

	// inserts the default switches the game's arguments (those after
	// game_index) lack right after the game, so the user's own arguments keep
	// the last word.
	void add_default_switches( std::vector< std::string >& command, std::size_t game_index );

	// the folders that Steam's container keeps writable, ':' between them: those already listed, then the client's and
	// the user data folder, each once. one with a ':' in its name can't be listed.
	std::string writable_folders( std::string listed, const std::string& client_folder, const std::string& data_folder );

	// the library folders listed in Steam's libraryfolders.vdf, both the
	// current format ("path" keys) and the old one (numbered keys).
	std::vector< std::string > steam_library_folders( const std::string& library_folders );

	// the "installdir" of an appmanifest_<id>.acf; empty when it has none.
	std::string steam_install_dir( const std::string& manifest );

	// copies a module path into a caller's buffer the way GetModuleFileName does: always
	// terminated, and cut to size - 1 characters when it doesn't fit. returns the
	// characters copied, or size when it was cut.
	template < typename char_t >
	std::uint32_t copy_module_path( const char_t* path, std::size_t length, char_t* buffer, std::uint32_t size,
	                                bool& truncated ) noexcept {
		truncated = length >= size;

		if( size == 0 || !buffer )
			return 0;

		const std::size_t count = truncated ? size - 1 : length;
		for( std::size_t index = 0; index < count; ++index )
			buffer[ index ] = path[ index ];

		buffer[ count ] = 0;

		return truncated ? size : static_cast< std::uint32_t >( count );
	}
}
