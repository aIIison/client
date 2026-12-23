#include "client.h"

#include "boards/boards.h"
#include "callback.h"
#include "challenge_mode/cm_screen.h"
#include "console/console.h"
#include "console_takeover.h"
#include "coop_part.h"
#include "demos_part.h"
#include "display_format.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_screen.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "leaderboard.h"
#include "loading_part.h"
#include "mods_part.h"
#include "pause_takeover.h"
#include "run/preflight_screen.h"
#include "run_part.h"
#include "screen_input.h"
#include "settings_part.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"
#include "version.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr {

	namespace {
		// a whole non-negative decimal number; anything else is rejected
		// rather than coerced (docs/style.md).
		bool parse_value( const char* text, int& value ) noexcept {
			std::int32_t parsed{ };
			if( !parse_whole( text, parsed ) || parsed < 0 )
				return false;

			value = parsed;
			return true;
		}

		// the feature with this name, or feature_count.
		std::size_t find_feature( const char* name ) noexcept {
			if( !name )
				return feature_count;

			std::size_t index = 0;
			while( index < feature_count && std::strcmp( feature_table[ index ].m_name, name ) != 0 )
				++index;
			return index;
		}

		// one feature row, as p2sr_status and p2sr_feature list it.
		void format_feature_row( const Client& client, std::size_t index, const char* detail, char* line,
		                         std::size_t size ) {
			const auto  which = static_cast< feature_t >( index );
			const char* state = !client.feature_available( which ) ? "unavailable"
			                    : client.feature_active( which )   ? "active"
			                    : client.feature( which )          ? "off in run mode"
			                                                       : "off";
			std::snprintf( line, size, "[p2sr]   %-18s %4d  %-16s %s%s%s", feature_table[ index ].m_name,
			               client.feature( which ), state, run_status_name( feature_table[ index ].m_run_status ),
			               detail && detail[ 0 ] ? ", " : "", detail ? detail : "" );
		}

		void print_timer( const Client& client, const Store& store, print_fn_t print, void* context ) {
			char line[ 512 ];

			// what the challenge mode run is doing right now.
			char              time[ 16 ];
			const char* const timer_states[]{ "idle", "running", "finished" };
			timer::format_time( client.run( ).m_timer.ticks( ), time, sizeof( time ),
			                    client.run( ).m_timer.interval_per_tick( ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   timer: %s%s%s, %s, %u splits",
			               timer_states[ static_cast< std::size_t >( client.run( ).m_timer.state( ) ) ],
			               client.run( ).m_timer.map( )[ 0 ] ? " on " : "", client.run( ).m_timer.map( ), time,
			               static_cast< unsigned >( client.run( ).m_timer.split_count( ) ) );
			print( context, line );
			timer::format_history( store, client.run( ).m_timer.map( ), line, sizeof( line ),
			                       client.run( ).m_timer.interval_per_tick( ) );
			print( context, line );

			// this session's counts, as the attempt HUD and the CM browser show them.
			const attempts::attempt_counts_t& run      = client.run( ).m_attempts.session( false );
			const attempts::attempt_counts_t& practice = client.run( ).m_attempts.session( true );
			std::snprintf(
			    line, sizeof( line ),
			    "[p2sr]   session attempts: run %u (%u finished, %u reset), practice %u (%u finished, %u reset)",
			    static_cast< unsigned >( run.m_attempts ), static_cast< unsigned >( run.m_finished ),
			    static_cast< unsigned >( run.m_attempts - run.m_finished ),
			    static_cast< unsigned >( practice.m_attempts ), static_cast< unsigned >( practice.m_finished ),
			    static_cast< unsigned >( practice.m_attempts - practice.m_finished ) );
			print( context, line );
			const char* why{ };
			const bool  counts = cm::may_upload( client.run( ).upload_check( ), why );
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   leaderboard guard: %s; this attempt: %s; %u kept from the boards, %u let through",
			               client.run( ).m_leaderboard_guard.hooked( )
			                   ? "hooked"
			                   : "not hooked, the game's own upload can't be blocked",
			               counts ? "may go to the boards" : why,
			               static_cast< unsigned >( client.run( ).m_leaderboard_guard.kept( ) ),
			               static_cast< unsigned >( client.run( ).m_leaderboard_guard.passed( ) ) );
			print( context, line );
		}

		void print_plugins_and_triggers( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the server plugins the engine was kept from loading.
			char plugins[ 400 ];
			plugin_block_status( client.game( ).m_plugin_block.blocked( ), client.game( ).m_plugin_block.hooked( ),
			                     client.game( ).m_plugin_block.problem( ), plugins, sizeof( plugins ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   server plugins: %s", plugins );
			print( context, line );
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers: %s",
			               client.tools( ).m_triggers.status( )[ 0 ] ? client.tools( ).m_triggers.status( )
			                                                         : "no map loaded" );
			print( context, line );
			char watched[ 256 ];
			client.demos( ).m_watched_run.status( watched, sizeof( watched ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   watched demo's splits: %s",
			               watched[ 0 ] ? watched : "no demo watched" );
			print( context, line );
		}

		void print_coop( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];
			client.coop( ).m_coop_link.print_status( print, context );
			client.coop( ).m_host_swap.print_status( print, context );
			client.coop( ).m_coop_lobby.print_status( print, context );
			char remote_view[ 120 ];
			client.coop( ).m_remote_view.status( client.game_state( ).m_player.m_buttons,
			                                     client.game_state( ).m_partner.m_buttons, remote_view,
			                                     sizeof( remote_view ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   coop partner view: %s", remote_view );
			print( context, line );
			char body[ 40 ];
			client.coop( ).m_recorded_partner.body_status( body, sizeof( body ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   partner body: %s", body );
			print( context, line );
		}

		void print_fullgame_and_screens( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];
			client.run( ).m_fullgame.print_status( print, context );
			char ghost[ 200 ];
			client.run( ).m_ghost.status( ghost, sizeof( ghost ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   ghost: %s%s", ghost,
			               client.game( ).m_engine.ghost_model_default( )
			                   ? "; with the game's own model, the player's isn't known"
			                   : "" );
			print( context, line );
			char cursor[ 160 ];
			client.game( ).m_menu_cursor.status( cursor, sizeof( cursor ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   menu cursor: %s", cursor );
			print( context, line );

			// the client's chat; a hook it couldn't find is among the problems below.
			std::snprintf( line, sizeof( line ), "[p2sr]   chat: %s",
			               client.coop( ).m_chat_takeover.hooked( ) ? "the client's feed and chat box"
			               : !ChatTakeover::supported( )
			                   ? "the game's own, the client's chat isn't known on this OS yet"
			                   : "the game's own until the client's chat HUD is hooked" );
			print( context, line );

			// the load hooks go in at the first frame.
			if( client.loading( ).m_load_hooks.problem( ) )
				std::snprintf( line, sizeof( line ), "[p2sr]   load hooks: unavailable, %s",
				               client.loading( ).m_load_hooks.problem( ) );
			else
				std::snprintf( line, sizeof( line ), "[p2sr]   load hooks: %s",
				               client.loading( ).m_load_hooks.hooked( ) ? "hooked"
				               : LoadHooks::supported( )                ? "waiting for the engine"
				                                                        : "unavailable on this OS" );
			print( context, line );
		}

		void print_base_sets( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the base sets: a folder that can't be written leaves the user/ sets working;
			// a failed online update leaves them as they were.
			const auto print_base = [ & ]( const char* name, const upstream::Installer& installer, const char* sets,
			                               const char* own ) {
				const upstream::install_t& base = installer.result( );
				if( !installer.done( ) )
					std::snprintf( line, sizeof( line ), "[p2sr]   %s base: %s", name,
					               client.started( ) ? "installing" : "not installed" );
				else if( !base.m_problem.empty( ) )
					std::snprintf( line, sizeof( line ), "[p2sr]   %s base: %s; %s still load", name,
					               base.m_problem.c_str( ), own );
				else
					std::snprintf( line, sizeof( line ), "[p2sr]   %s base: %u %s at %.7s%s, %u updated this start",
					               name, static_cast< unsigned >( base.m_sets ), sets, base.m_commit.c_str( ),
					               base.m_kept_newer ? " (downloaded)" : "",
					               static_cast< unsigned >( base.m_updated ) );
				print( context, line );
				const upstream::result_t& update = installer.update_result( );
				if( !installer.update_asked( ) )
					std::snprintf( line, sizeof( line ), "[p2sr]   %s update: off", name );
				else if( !installer.done( ) )
					std::snprintf( line, sizeof( line ), "[p2sr]   %s update: checking", name );
				else if( !update.m_problem.empty( ) )
					std::snprintf( line, sizeof( line ), "[p2sr]   %s update: failed, the installed %s stay: %s", name,
					               sets, update.m_problem.c_str( ) );
				else if( update.m_updated )
					std::snprintf( line, sizeof( line ), "[p2sr]   %s update: updated to %.7s", name,
					               update.m_commit.c_str( ) );
				else
					std::snprintf( line, sizeof( line ), "[p2sr]   %s update: %s", name,
					               update.m_checked ? "up to date" : "checked within the last day" );
				print( context, line );
			};
			print_base( "triggers", client.tools( ).m_base_triggers, "sets", "your own sets in triggers/user" );
			print_base( "viewsnaps", client.tools( ).m_base_viewsnaps, "route files",
			            "your own routes in viewsnaps/user" );
		}

		void print_update_and_mods( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// whether a newer release is out; a release that can't be read is only noted.
			const update_check::check_result_t& release = client.settings( ).m_update_check.result( );
			std::snprintf(
			    line, sizeof( line ), "[p2sr]   update check: %s%s%s%s",
			    client.settings( ).m_update_check.enabled( ) && !client.settings( ).m_update_check.done( )
			        ? "checking"
			        : update_check::UpdateCheck::about_line( release, client.settings( ).m_update_check.enabled( ) )
			              .c_str( ),
			    release.m_problem.empty( ) ? "" : " (", release.m_problem.c_str( ),
			    release.m_problem.empty( ) ? "" : ")" );
			print( context, line );

			if( const char* problem = client.tools( ).m_practice_tools.cheats_problem( ) ) {
				std::snprintf( line, sizeof( line ), "[p2sr]   practice cheats: not turned on: %s", problem );
				print( context, line );
			}

			client.mods( ).m_mods.print_status( print, context );
		}

		void print_display( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the display adjustments' passes: the gamma pass counts every
			// final-frame pass (Brightness in a window, or Intensity). the commit
			// patch is on only while Render scale is below 100%.
			if( client.game( ).m_display.available( ) )
				std::snprintf(
				    line, sizeof( line ),
				    "[p2sr]   display: %s, gamma passes %llu, viewport passes %llu, viewport commit patch %s, "
				    "r_intensity %g",
				    client.game( ).m_display.windowed( ) ? "windowed" : "exclusive fullscreen",
				    static_cast< unsigned long long >( client.game( ).m_display.gamma_passes( ) ),
				    static_cast< unsigned long long >( client.game( ).m_display.viewport_passes( ) ),
				    client.game( ).m_display.viewport_commit_installed( ) ? "on" : "off",
				    client.game( ).m_display.intensity( ) );
			else
				std::snprintf( line, sizeof( line ), "[p2sr]   display: %s",
				               client.game( ).m_display.installed( ) ? "waiting for the renderer" : "off" );
			print( context, line );
		}

		void print_present( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the present path the game asked DXVK for; flip or composed
			// is the driver's call, which only PresentMon sees.
			std::int32_t width{ };
			std::int32_t height{ };
			bool         windowed{ };
			bool         borderless{ };
			char         path[ 160 ]{ };
			char         presented[ 160 ]{ };
			const auto   asked = client.game( ).m_render.present_path( );
			describe_present_path(
			    asked, client.game( ).m_engine.video_mode( width, height, windowed, borderless ) && borderless, path,
			    sizeof( path ) );
			// what the Vulkan presents use, through the client's layer.
			const VulkanLayer& layer        = vulkan_layer( );
			const bool         window_vsync = asked.m_windowed && client.game( ).m_mat_vsync &&
			                          client.game( ).m_mat_vsync->value_integer( ) != 0;
			if( layer.display_problem( ) && !layer.loaded( ) )
				std::snprintf( presented, sizeof( presented ), "%s", layer.problem( ) );
			else
				describe_presented_mode( layer.presented_mode( ), window_vsync, layer.window_vsync_possible( ),
				                         presented, sizeof( presented ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   present: %s; %s", path, presented );
			print( context, line );
		}

		void print_low_latency( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// what Low latency holds frames back with: a vendor's path
			// through the client's Vulkan layer, or the client's pacing and why.
			char detail[ 256 ]{ };
			if( client.feature_available( feature_t::low_latency ) )
				client.game( ).m_fixes.describe( feature_t::low_latency, detail, sizeof( detail ) );
			std::snprintf( line, sizeof( line ), "[p2sr]   low latency: %s", detail[ 0 ] ? detail : "off" );
			print( context, line );
		}

		void print_count_divider( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the viewsnaps' count divider on the game's mouse read (docs/viewsnaps-plan.md).
			const RawMouse&     mouse   = client.game( ).m_fixes.raw_mouse( );
			const CountDivider& divider = mouse.count_divider( );
			// "set at read": the game's reads of the mouse before the divider was set.
			const auto set_at = static_cast< unsigned long long >( mouse.divider_read( ) );
			const auto reads  = static_cast< unsigned long long >( mouse.reads( ) );
			if( !mouse.divider_installed( ) )
				std::snprintf(
				    line, sizeof( line ),
				    "[p2sr]   count divider: unavailable, the game's mouse read isn't hooked on this build" );
			else if( divider.divider_x( ) == 1 && divider.divider_y( ) == 1 )
				std::snprintf( line, sizeof( line ), "[p2sr]   count divider: 1 (off), set at read %llu of %llu",
				               set_at, reads );
			else
				std::snprintf(
				    line, sizeof( line ),
				    "[p2sr]   count divider: %u %u, carry %lld %lld, set at read %llu of %llu, map loaded at read %llu",
				    static_cast< unsigned >( divider.divider_x( ) ), static_cast< unsigned >( divider.divider_y( ) ),
				    static_cast< long long >( divider.carry_x( ) ), static_cast< long long >( divider.carry_y( ) ),
				    set_at, reads, static_cast< unsigned long long >( mouse.map_read( ) ) );
			print( context, line );
		}

		void print_sounds_and_engine( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the menus' sounds: off, or on through the engine's sound
			// system once the bridge found it, in the pause menu too.
			const UiSounds& sounds = UiBackend::instance( ).sounds( );
			const char*     state  = !sounds.enabled( ) ? "off"
			                         : !client.game( ).m_engine.ui_sound_available( )
			                             ? "on, but the engine's sound interface (IEngineSoundClient003) wasn't found"
			                         : !client.game( ).m_engine.ui_sound_plays_paused( )
			                             ? "on, but held while the game is paused"
			                             : "on";
			std::snprintf( line, sizeof( line ), "[p2sr]   menu sounds: %s, volume %.0f%%", state,
			               sounds.volume( ) * 100.0f );
			print( context, line );

			client.game( ).m_engine.print_status( print, context );
		}

		void print_issues( const Client& client, print_fn_t print, void* context ) {
			char line[ 512 ];

			// the render hook finds out late (after the engine loads) whether it
			// can draw; its problem joins the install failures.
			const char* render_problem = client.game( ).m_render.problem( );
			if( client.errors( ).empty( ) && !render_problem )
				return;

			print( context, "[p2sr]   issues:" );
			for( const std::string& error : client.errors( ) ) {
				std::snprintf( line, sizeof( line ), "[p2sr]     - %s", error.c_str( ) );
				print( context, line );
			}
			if( render_problem ) {
				std::snprintf( line, sizeof( line ), "[p2sr]     - %s", render_problem );
				print( context, line );
			}
		}
	}

	// p2sr_feature, as p2boost_fix does for its fixes, for every row.
	void Client::feature_command( int arguments, const char* name, const char* value, print_fn_t print,
	                              void* context ) {
		if( !print )
			return;

		char       line[ 512 ];
		const auto print_row = [ & ]( std::size_t index, bool described ) {
			const auto which = static_cast< feature_t >( index );
			char       detail[ 256 ]{ };
			if( performance_row( index ) && feature_available( which ) )
				game( ).m_fixes.describe( which, detail, sizeof( detail ) );
			format_feature_row( *this, index, detail, line, sizeof( line ) );
			print( context, line );
			if( !described )
				return;

			std::snprintf( line, sizeof( line ), "[p2sr]   %s (%d..%d, default %d)", feature_table[ index ].m_help,
			               settings::row_minimum( which ), feature_table[ index ].m_maximum,
			               feature_table[ index ].m_default );
			print( context, line );
		};

		if( arguments <= 1 ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				print_row( index, false );
			print( context, "[p2sr]   p2sr_feature <name> says what one does" );
			return;
		}

		const std::size_t index = find_feature( name );
		if( index == feature_count || arguments > 3 ) {
			print( context, "[p2sr] usage: p2sr_feature [name] [value]; run p2sr_feature for the list" );
			return;
		}

		if( arguments == 3 ) {
			int number{ };
			if( !parse_value( value, number ) || number > feature_table[ index ].m_maximum ) {
				std::snprintf(
				    line, sizeof( line ), "[p2sr] usage: p2sr_feature %s <%d..%d>", feature_table[ index ].m_name,
				    settings::row_minimum( static_cast< feature_t >( index ) ), feature_table[ index ].m_maximum );
				print( context, line );
				return;
			}
			const char* lock = settings( ).m_feature_settings.section_lock( static_cast< feature_t >( index ) );
			if( lock ) {
				std::snprintf( line, sizeof( line ), "[p2sr] %s: %s", feature_table[ index ].m_name, lock );
				print( context, line );
				return;
			}
			if( !set_feature( static_cast< feature_t >( index ), number ) ) {
				std::snprintf( line, sizeof( line ), "[p2sr] %s is unavailable on this build",
				               feature_table[ index ].m_name );
				print( context, line );
				return;
			}

			// a performance row set by hand ends what p2sr_performance 0 remembered.
			if( performance_row( index ) )
				game( ).m_fixes.forget_saved_performance( );
		}

		print_row( index, arguments == 2 );
	}

	void Client::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "[p2sr] p2sr %s: %s, %s mode, run status %s%s", version( ),
		               m_started ? "started" : "not started", run_mode_name( m_mode ), run_status_name( run_status( ) ),
		               m_safe_mode ? ", safe mode" : "" );
		print( context, line );
		std::snprintf( line, sizeof( line ), "[p2sr]   user data  %s",
		               m_user_data.empty( ) ? "(none)" : m_user_data.c_str( ) );
		print( context, line );
		run( ).m_run_mode.print_status( print, context );
		loading( ).print_instant_status( print, context );

		for( std::size_t index = 0; index < feature_count; ++index ) {
			format_feature_row( *this, index, nullptr, line, sizeof( line ) );
			print( context, line );
		}

		print_timer( *this, m_store, print, context );
		print_plugins_and_triggers( *this, print, context );
		print_coop( *this, print, context );
		print_fullgame_and_screens( *this, print, context );
		print_base_sets( *this, print, context );
		print_update_and_mods( *this, print, context );
		print_display( *this, print, context );
		print_present( *this, print, context );
		print_low_latency( *this, print, context );
		print_count_divider( *this, print, context );
		print_sounds_and_engine( *this, print, context );
		print_issues( *this, print, context );
	}

}
