#pragma once

#include "config.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// commands a demo carries are blocked as it plays, as
// SourceAutoRecord's demo blacklist does (studied, not copied). A demo keeps
// the console commands its recording ran (dem_consolecmd) and runs them again
// on playback, so a demo can exec a config, rebind keys or change the
// player's sensitivity. The engine's demo player hands each one to filter( )
// before it runs (docs/re/demo_playback.md, "Blocking a demo's commands").
// Off, the commands on a list, or all of them (the default). Two kinds always
// run: +/- input commands, and the few commands coop timing needs. Playback
// only, so it is legal in run mode.
namespace p2sr::demos {
	enum class command_block_t : std::uint8_t {
		off,
		list,  // the commands on the player's list
		all,   // every command but input and the kept ones
	};

	// the list a player starts with: what changes the player's setup or
	// session. Command names, or the start of names ("m_" is every mouse
	// setting). Never an input command, nor anything playback needs.
	inline constexpr const char default_blocked_commands[]{
	    "exec, bind, unbind, alias, host_writeconfig, p2sr_, sensitivity, m_, joy_, cl_fov, fov_desired, volume, "
	    "snd_musicvolume, fps_max, connect, disconnect, quit, exit, "
	    "toggleconsole, showconsole, con_enable, sv_cheats" };

	// the commands that run whatever is blocked, as SAR keeps them: coop
	// timing needs them.
	inline constexpr const char* kept_commands[]{ "playvideo_end_level_transition", "stop_transition_videos_fadeout",
	                                              "ss_force_primary_fullscreen" };

	// a +/- command (+forward, -jump): a key's press or release.
	bool input_command( std::string_view statement ) noexcept;

	// the list as the player typed it: entries separated by commas or white
	// space, lower case, each once. +/- entries are left out: input commands
	// are never blocked.
	std::vector< std::string > parse_command_list( const char* text );

	// whether one statement (a command and its arguments) is blocked. names
	// match without case; an entry matches every name it starts. statement is
	// a string_view because filter_command_line passes slices of the line: no
	// copy (this runs for every demo command) and no terminating '\0'.
	bool command_blocked( command_block_t mode, const std::vector< std::string >& list,
	                      std::string_view statement ) noexcept;

	// the command line with its blocked statements left out ("a; b" is two),
	// into out; a ';' inside quotes doesn't split. returns how many were
	// left out; out is the line as it is when none were (or it didn't fit).
	std::size_t filter_command_line( command_block_t mode, const std::vector< std::string >& list, const char* line,
	                                 char* out, std::size_t size ) noexcept;

	// a command a demo carries and its tick: what the player typed and what
	// the server had the player run (a movie's playvideo line).
	struct console_command_t {
		std::int32_t m_tick;
		std::string  m_text;
	};

	// a demo's commands in file order. false for a file that isn't a
	// Portal 2 demo or ends inside a frame (commands then holds those read
	// before). reads the whole demo: on a reader thread.
	bool read_console_commands( const std::uint8_t* bytes, std::size_t size,
	                            std::vector< console_command_t >& commands );

	// the feature: its two settings in the Demos section, and the filter the
	// engine's demo player calls. game thread only.
	class CommandBlock {
	public:
		static constexpr const char* mode_setting{ "demo_commands_block" };
		static constexpr const char* list_setting{ "demo_commands_blocked" };

		CommandBlock( ) = default;
		~CommandBlock( );
		CommandBlock( const CommandBlock& )            = delete;
		CommandBlock& operator=( const CommandBlock& ) = delete;

		// adds the settings (a client started again finds them there) and
		// follows the player's edits. false when the config refused one.
		bool install( Config& config );
		void remove( );

		command_block_t mode( ) const noexcept {
			return m_mode;
		}

		const std::vector< std::string >& list( ) const noexcept {
			return m_list;
		}

		// the command line to run in place of the demo's: line itself when
		// nothing in it is blocked. what is blocked goes to the console.
		const char* filter( const char* line ) noexcept;

		// filter( ) for the engine's demo player; context is this.
		static const char* filter_command( void* context, const char* line ) noexcept;

	private:
		static void on_change( void* context, setting_id_t setting );
		void        read( );

		Config*                    m_config{ };
		setting_id_t               m_mode_id{ invalid_setting };
		setting_id_t               m_list_id{ invalid_setting };
		command_block_t            m_mode{ command_block_t::off };
		std::vector< std::string > m_list;
		char                       m_line[ 1024 ]{ };  // the engine reads a demo's command into 1 KiB
	};
}
