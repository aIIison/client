#include "sample_game_options.h"

#include "../../tests/private_member.h"
#include "display_adjustments.h"
#include "game_display.h"
#include "settings/menu_sounds.h"
#include "settings/settings_keys.h"

#include <string>
#include <utility>

namespace p2sr::tests {
	namespace {
		// the client's work on the game's picture, and whether it is in.
		DisplayAdjustments GameDisplay::* g_adjustments{ };
		bool DisplayAdjustments::* g_installed{ };
	}

	template struct private_member_t< g_adjustments, &GameDisplay::m_adjustments >;
	template struct private_member_t< g_installed, &DisplayAdjustments::m_installed >;
}

namespace p2sr::sandbox {
	SampleGameOptions::SampleGameOptions( Client& client, tests::FakeGame& game )
	    : m_client( client ), m_game( game ), m_screen( client.get< game_options::GameOptionsScreen >( ) ) {
	}

	// the client's parts go after every sample, and the screen's end makes Settings list its rows once more.
	SampleGameOptions::~SampleGameOptions( ) {
		m_screen.remove( );
	}

	void SampleGameOptions::add_bind( const char* key, const char* command ) {
		m_game.m_keys[ settings::key_named( key ) ] = command;
	}

	bool SampleGameOptions::start( ) {
		// the made-up game first: the screen reads it as it installs.
		set_sample_variables( );
		set_sample_binds( );
		m_game.m_video_mode   = tests::fake_video_mode_t{ 1920, 1080, false, false };
		m_game.m_runs_at_once = true;

		// Intensity is the client's own, there once it works on the game's picture.
		m_client.get< GameDisplay >( ).*tests::g_adjustments.*tests::g_installed = true;

		m_screen.install( );
		return m_screen.problem( ).empty( );
	}

	void SampleGameOptions::frame( ) {
		auto& sounds = m_client.get< settings::MenuSounds >( );

		for( const std::string& line : std::exchange( m_game.m_commands, { } ) ) {
			const std::size_t space = line.find( ' ' );
			if( space != std::string::npos )
				sounds.set( line.substr( 0, space ).c_str( ), line.c_str( ) + space + 1 );
		}
	}

	// a runner's setup, from the game's defaults with a few changes.
	void SampleGameOptions::set_sample_variables( ) {
		// clang-format off
		m_game.m_variables = {
		    { "mat_monitorgamma", "2.2" }, { "fps_max", "300" },        { "mat_vsync", "0" },
		    { "mat_antialias", "4" },      { "mat_forceaniso", "8" },   { "gpu_level", "3" },
		    { "cpu_level", "2" },          { "gpu_mem_level", "2" },    { "mat_motion_blur_enabled", "0" },
		    { "cl_fov", "90" },            { "cl_viewmodelfov", "50" }, { "volume", "0.35" },
		    { "snd_musicvolume", "0" },    { "voice_scale", "1" },      { "snd_mute_losefocus", "1" },
		    { "sensitivity", "0.42" },     { "m_pitch", "0.022" },      { "m_rawinput", "1" },
		    { "mat_viewportscale", "1" },
		};
		// clang-format on
	}

	void SampleGameOptions::set_sample_binds( ) {
		// key names and what each is bound to.
		const char* binds[][ 2 ]{
		    { "w", "+forward; +remote_view" },
		    { "s", "+back" },
		    { "a", "+moveleft" },
		    { "d", "+moveright" },
		    { "SPACE", "+jump" },
		    { "MWHEELDOWN", "+jump" },
		    { "MWHEELUP", "+jump" },
		    { "SHIFT", "+duck" },
		    { "ALT", "+p2sr_hold slow_walk" },
		    { "e", "+use" },
		    { "MOUSE1", "+attack" },
		    { "MOUSE2", "+attack2" },
		    { "f", "+mouse_menu" },
		    { "y", "say" },
		    { "u", "say_team" },
		    { "PAUSE", "pause" },
		    { "F5", "jpeg" },
		    { "`", "toggleconsole" },
		    { "r", "p2sr_restart" },
		    { "F6", "p2sr_mark" },
		    { "F7", "p2sr_goto" },
		    { "v", "noclip" },
		};

		// one that was added already stays.
		for( const auto& bind : binds )
			m_game.m_keys.emplace( settings::key_named( bind[ 0 ] ), bind[ 1 ] );
	}
}
