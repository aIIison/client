#include "client.h"

#include "callback.h"
#include "coop_part.h"
#include "demos_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud_part.h"
#include "hud/hud.h"
#include "leaderboard.h"
#include "loading_part.h"
#include "menus_part.h"
#include "mods_part.h"
#include "run_part.h"
#include "settings_part.h"
#include "text.h"
#include "tools_part.h"
#include "ui_backend.h"
#include "version.h"
#include "vulkan_layer.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// what p2sr_status and p2sr_feature print.
namespace p2sr {

	namespace {
		// where the lines go.
		struct output_t {
			print_fn_t m_print;
			void*      m_context;

			// one line, printf-style.
			void line( const char* format, ... ) const {
				char         text[ 512 ];
				std::va_list arguments;

				va_start( arguments, format );
				std::vsnprintf( text, sizeof( text ), format, arguments );
				va_end( arguments );

				m_print( m_context, text );
			}
		};

		// -- one feature row --

		// a whole non-negative decimal number; anything else is rejected rather than coerced.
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

		const char* feature_state( const Client& client, feature_t which ) {
			if( !client.feature_available( which ) )
				return "unavailable";

			if( client.feature_active( which ) )
				return "active";

			return client.feature( which ) ? "off in run mode" : "off";
		}

		// one row, as p2sr_status and p2sr_feature list it. detail comes last; "" for none.
		void print_feature_row( const Client& client, std::size_t index, const char* detail, const output_t& output ) {
			const feature_info_t& row   = feature_table[ index ];
			const auto            which = static_cast< feature_t >( index );

			output.line( "[p2sr]   %-18s %4d  %-16s %s%s%s", row.m_name, client.feature( which ),
			             feature_state( client, which ), run_status_name( row.m_run_status ), detail[ 0 ] ? ", " : "",
			             detail );
		}

		// the row, with what a performance fix says about itself.
		void print_described_row( const Client& client, std::size_t index, const output_t& output ) {
			const auto which = static_cast< feature_t >( index );
			char       detail[ 256 ]{ };

			if( performance_row( index ) && client.feature_available( which ) )
				client.game( ).m_fixes.describe( which, detail, sizeof( detail ) );

			print_feature_row( client, index, detail, output );
		}

		// sets the row to the value typed; false, with the reason printed, when it can't be.
		bool set_row( Client& client, std::size_t index, const char* value, const output_t& output ) {
			const feature_info_t& row   = feature_table[ index ];
			const auto            which = static_cast< feature_t >( index );

			// is it a number the row takes?
			int number{ };

			if( !parse_value( value, number ) || number > row.m_maximum ) {
				output.line( "[p2sr] usage: p2sr_feature %s <%d..%d>", row.m_name, settings::row_minimum( which ),
				             row.m_maximum );

				return false;
			}

			// a timer never goes off.
			if( !number && settings::always_on( which ) ) {
				output.line( "[p2sr] %s is always on: hide the timer in the HUD editor", row.m_name );
				return false;
			}

			// a locked section says why its rows can't change.
			if( const char* lock = client.settings( ).m_feature_settings.section_lock( which ) ) {
				output.line( "[p2sr] %s: %s", row.m_name, lock );
				return false;
			}

			if( !client.set_feature( which, number ) ) {
				output.line( "[p2sr] %s is unavailable on this build", row.m_name );
				return false;
			}

			// a performance row set by hand ends what p2sr_performance 0 remembered.
			if( performance_row( index ) )
				client.game( ).m_fixes.forget_saved_performance( );

			return true;
		}

		// -- the run --

		void print_timer( const Client& client, const Store& store, const output_t& output ) {
			const RunPart&      run   = client.run( );
			const timer::Timer& timer = run.m_timer;

			// what the challenge mode run is doing right now.
			const char* const timer_states[]{ "idle", "running", "finished" };
			char              time[ 16 ];

			timer::format_time( timer.ticks( ), time, sizeof( time ), timer.interval_per_tick( ) );

			output.line( "[p2sr]   timer: %s%s%s, %s, %u splits",
			             timer_states[ static_cast< std::size_t >( timer.state( ) ) ], timer.map( )[ 0 ] ? " on " : "",
			             timer.map( ), time, static_cast< unsigned >( timer.split_count( ) ) );

			// the map's stored attempts.
			char history[ 512 ];

			timer::format_history( store, timer.map( ), history, sizeof( history ), timer.interval_per_tick( ) );
			output.line( "%s", history );

			// this session's counts, as the attempt HUD and the CM browser show them.
			const attempts::attempt_counts_t& runs     = run.m_attempts.session( false );
			const attempts::attempt_counts_t& practice = run.m_attempts.session( true );

			output.line(
			    "[p2sr]   session attempts: run %u (%u finished, %u reset), practice %u (%u finished, %u reset)",
			    static_cast< unsigned >( runs.m_attempts ), static_cast< unsigned >( runs.m_finished ),
			    static_cast< unsigned >( runs.m_attempts - runs.m_finished ),
			    static_cast< unsigned >( practice.m_attempts ), static_cast< unsigned >( practice.m_finished ),
			    static_cast< unsigned >( practice.m_attempts - practice.m_finished ) );

			// whether this attempt may go to the boards.
			const LeaderboardGuard& guard = run.m_leaderboard_guard;
			const char*             why{ };
			const bool              counts = cm::may_upload( run.upload_check( ), why );

			output.line( "[p2sr]   leaderboard guard: %s; this attempt: %s; %u kept from the boards, %u let through",
			             guard.hooked( ) ? "hooked" : "not hooked, the game's own upload can't be blocked",
			             counts ? "may go to the boards" : why, static_cast< unsigned >( guard.kept( ) ),
			             static_cast< unsigned >( guard.passed( ) ) );
		}

		void print_plugins_and_triggers( const Client& client, const output_t& output ) {
			// the server plugins the engine was kept from loading.
			const PluginBlock& block = client.game( ).m_plugin_block;
			char               plugins[ 400 ];

			plugin_block_status( block.blocked( ), block.hooked( ), block.problem( ), plugins, sizeof( plugins ) );
			output.line( "[p2sr]   server plugins: %s", plugins );

			// the map's split triggers.
			const char* triggers = client.tools( ).m_triggers.status( );

			output.line( "[p2sr]   triggers: %s", triggers[ 0 ] ? triggers : "no map loaded" );

			// a watched demo's splits.
			char watched[ 256 ];

			client.demos( ).m_watched_run.status( watched, sizeof( watched ) );
			output.line( "[p2sr]   watched demo's splits: %s", watched[ 0 ] ? watched : "no demo watched" );
		}

		void print_coop( const Client& client, const output_t& output ) {
			const CoopPart& coop = client.coop( );

			// the link to the partner, the host swap and the lobby.
			coop.m_coop_link.print_status( output.m_print, output.m_context );
			coop.m_host_swap.print_status( output.m_print, output.m_context );
			coop.m_coop_lobby.print_status( output.m_print, output.m_context );

			// the partner's view, kept open.
			const game_state_t& state = client.game_state( );
			char                remote_view[ 120 ];

			coop.m_remote_view.status( state.m_player.m_buttons, state.m_partner.m_buttons, remote_view,
			                           sizeof( remote_view ) );
			output.line( "[p2sr]   coop partner view: %s", remote_view );

			// the recorded partner's body.
			char body[ 40 ];

			coop.m_recorded_partner.body_status( body, sizeof( body ) );
			output.line( "[p2sr]   partner body: %s", body );
			coop.m_partner_session.print_status( output.m_print, output.m_context );
		}

		// -- the screens over the game --

		const char* chat_state( const Client& client ) {
			return client.coop( ).m_chat_takeover.hooked( ) ? "the client's feed and chat box"
			                                                : "the game's own until the client's chat HUD is hooked";
		}

		// they go in at the first frame.
		const char* load_hooks_state( const LoadHooks& hooks ) {
			return hooks.hooked( ) ? "hooked" : "waiting for the engine";
		}

		void print_fullgame_and_screens( const Client& client, const output_t& output ) {
			// the fullgame timer.
			client.run( ).m_fullgame.print_status( output.m_print, output.m_context );

			// the ghost.
			char ghost[ 200 ];
			client.run( ).m_ghost.status( ghost, sizeof( ghost ) );
			output.line( "[p2sr]   ghost: %s%s", ghost, client.game( ).m_engine.ghost_model_note( ) );

			// the route line.
			char       route[ 240 ]{ "0 shapes: off" };
			const bool route_on = client.feature( feature_t::route_line ) != 0;

			if( client.feature_active( feature_t::route_line ) )
				client.run( ).m_route_line.status( route, sizeof( route ) );
			else if( route_on )
				copy_text( route, "0 shapes: off in Run mode" );

			output.line( "[p2sr]   route line: %s", route );

			// the karaoke subtitles.
			char subtitles[ 160 ]{ "off" };
			if( client.feature_active( feature_t::karaoke_subtitles ) )
				client.hud( ).m_subtitles.status( subtitles, sizeof( subtitles ) );

			output.line( "[p2sr]   karaoke subtitles: %s", subtitles );

			// the takeover.
			const takeover::Takeover& takeover = client.run( ).m_takeover;

			output.line( "[p2sr]   takeover: %s, %s", takeover.on( ) ? "on" : "off",
			             takeover.problem( ) ? takeover.problem( ) : "its run is read" );

			// the button sticks.
			char sticks[ 80 ];

			client.tools( ).m_button_stick.status( sticks, sizeof( sticks ) );
			output.line( "[p2sr]   button sticks: %s", sticks );

			// the menu cursor.
			char cursor[ 160 ];

			client.game( ).m_menu_cursor.status( cursor, sizeof( cursor ) );
			output.line( "[p2sr]   menu cursor: %s", cursor );

			// the client's chat; a hook it couldn't find is among the problems below.
			output.line( "[p2sr]   chat: %s", chat_state( client ) );

			// the load hooks.
			const LoadHooks& hooks = client.loading( ).m_load_hooks;

			if( hooks.problem( ) )
				output.line( "[p2sr]   load hooks: unavailable, %s", hooks.problem( ) );
			else
				output.line( "[p2sr]   load hooks: %s", load_hooks_state( hooks ) );
		}

		// -- the sets the client ships and updates --

		// a feature's base set: name is the feature, sets what its files are called, and own names the player's
		// own sets.
		struct base_set_t {
			const char* m_name;
			const char* m_sets;
			const char* m_own;
		};

		// a folder that can't be written leaves the player's own sets working.
		void print_installed_base( const Client& client, const upstream::Installer& installer, const base_set_t& set,
		                           const output_t& output ) {
			const upstream::install_t& base = installer.result( );

			// still on its way, or it went wrong.
			if( !installer.done( ) ) {
				output.line( "[p2sr]   %s base: %s", set.m_name, client.started( ) ? "installing" : "not installed" );
				return;
			}

			if( !base.m_problem.empty( ) ) {
				output.line( "[p2sr]   %s base: %s; %s still load", set.m_name, base.m_problem.c_str( ), set.m_own );
				return;
			}

			// what is installed.
			output.line( "[p2sr]   %s base: %u %s at %.7s%s, %u updated this start", set.m_name,
			             static_cast< unsigned >( base.m_sets ), set.m_sets, base.m_commit.c_str( ),
			             base.m_kept_newer ? " (downloaded)" : "", static_cast< unsigned >( base.m_updated ) );
		}

		// a failed online update leaves the sets as they were.
		void print_base_update( const upstream::Installer& installer, const base_set_t& set, const output_t& output ) {
			const upstream::result_t& update = installer.update_result( );

			if( !installer.update_asked( ) )
				output.line( "[p2sr]   %s update: off", set.m_name );
			else if( !installer.done( ) )
				output.line( "[p2sr]   %s update: checking", set.m_name );
			else if( !update.m_problem.empty( ) )
				output.line( "[p2sr]   %s update: failed, the installed %s stay: %s", set.m_name, set.m_sets,
				             update.m_problem.c_str( ) );
			else if( update.m_updated )
				output.line( "[p2sr]   %s update: updated to %.7s", set.m_name, update.m_commit.c_str( ) );
			else
				output.line( "[p2sr]   %s update: %s", set.m_name,
				             update.m_checked ? "up to date" : "checked within the last day" );
		}

		void print_base_sets( const Client& client, const output_t& output ) {
			const base_set_t triggers{ "triggers", "sets", "your own sets in triggers/user" };
			const base_set_t viewsnaps{ "viewsnaps", "route files", "your own routes in viewsnaps/user" };

			print_installed_base( client, client.tools( ).m_base_triggers, triggers, output );
			print_base_update( client.tools( ).m_base_triggers, triggers, output );

			print_installed_base( client, client.tools( ).m_base_viewsnaps, viewsnaps, output );
			print_base_update( client.tools( ).m_base_viewsnaps, viewsnaps, output );
		}

		void print_update_and_mods( const Client& client, const output_t& output ) {
			// whether a newer release is out; a release that can't be read is only noted.
			const update_check::UpdateCheck&    check   = client.settings( ).m_update_check;
			const update_check::check_result_t& release = check.result( );
			const bool                          noted   = !release.m_problem.empty( );

			const std::string state = check.enabled( ) && !check.done( )
			                              ? "checking"
			                              : update_check::UpdateCheck::about_line( release, check.enabled( ) );

			output.line( "[p2sr]   update check: %s%s%s%s", state.c_str( ), noted ? " (" : "",
			             release.m_problem.c_str( ), noted ? ")" : "" );

			// the account on the boards, without anything of its key.
			const board_submit::BoardSubmit& submit = client.menus( ).m_board_submit;
			output.line( "[p2sr]   board submit: %s, %s, %u waiting", submit.enabled( ) ? "on" : "off", submit.row( ).state_text( ),
			             static_cast< unsigned >( submit.waiting_runs( ) ) );

			// practice's cheats, when they couldn't be turned on.
			if( const char* problem = client.tools( ).m_practice_tools.cheats_problem( ) )
				output.line( "[p2sr]   practice cheats: not turned on: %s", problem );

			client.mods( ).m_mods.print_status( output.m_print, output.m_context );
		}

		// -- the picture, the mouse and the sound --

		void print_display( const Client& client, const output_t& output ) {
			const DisplayAdjustments& display = client.game( ).m_display;

			if( !display.available( ) ) {
				output.line( "[p2sr]   display: %s", display.installed( ) ? "waiting for the renderer" : "off" );
				return;
			}

			// the gamma pass counts every final-frame pass (Brightness in a window, or Intensity). the commit
			// patch is on only while Render scale is below 100%.
			output.line( "[p2sr]   display: %s, gamma passes %llu, viewport passes %llu, viewport commit patch %s, "
			             "p2sr_intensity %g",
			             display.windowed( ) ? "windowed" : "exclusive fullscreen",
			             static_cast< unsigned long long >( display.gamma_passes( ) ),
			             static_cast< unsigned long long >( display.viewport_passes( ) ),
			             display.viewport_commit_installed( ) ? "on" : "off", display.intensity( ) );
		}

		void print_present( const Client& client, const output_t& output ) {
			const GamePart& game = client.game( );

			// is the game's window borderless?
			std::int32_t width{ };
			std::int32_t height{ };
			bool         windowed{ };
			bool         borderless{ };

			const present_path_t asked    = game.m_render.present_path( );
			const bool           has_mode = game.m_engine.video_mode( width, height, windowed, borderless );

			// the present path the game asked DXVK for; flip or composed is the driver's call, which only
			// PresentMon sees.
			char path[ 160 ]{ };

			describe_present_path( asked, has_mode && borderless, path, sizeof( path ) );

			// what the Vulkan presents use, through the client's layer.
			const VulkanLayer& layer        = vulkan_layer( );
			const bool         vsync        = game.m_mat_vsync && game.m_mat_vsync->GetInt( ) != 0;
			const bool         window_vsync = asked.m_windowed && vsync;
			char               presented[ 160 ]{ };

			if( layer.display_problem( ) && !layer.loaded( ) )
				std::snprintf( presented, sizeof( presented ), "%s", layer.problem( ) );
			else
				describe_presented_mode( layer.presented_mode( ), window_vsync, layer.window_vsync_possible( ),
				                         presented, sizeof( presented ) );

			output.line( "[p2sr]   present: %s; %s", path, presented );
		}

		// what Low latency holds frames back with: a vendor's path through the client's Vulkan layer, or the
		// client's pacing and why.
		void print_low_latency( const Client& client, const output_t& output ) {
			char detail[ 256 ]{ };

			if( client.feature_available( feature_t::low_latency ) )
				client.game( ).m_fixes.describe( feature_t::low_latency, detail, sizeof( detail ) );

			output.line( "[p2sr]   low latency: %s", detail[ 0 ] ? detail : "off" );
		}

		// the viewsnaps' count divider on the game's mouse read (docs/viewsnaps-plan.md).
		void print_count_divider( const Client& client, const output_t& output ) {
			const RawMouse&     mouse   = client.game( ).m_fixes.raw_mouse( );
			const CountDivider& divider = mouse.count_divider( );

			if( !mouse.divider_installed( ) ) {
				output.line( "[p2sr]   count divider: unavailable, the game's mouse read isn't hooked on this build" );
				return;
			}

			// "set at read": the game's reads of the mouse before the divider was set.
			const auto set_at = static_cast< unsigned long long >( mouse.divider_read( ) );
			const auto reads  = static_cast< unsigned long long >( mouse.reads( ) );

			// at 1 and 1 it divides nothing.
			if( divider.divider_x( ) == 1 && divider.divider_y( ) == 1 ) {
				output.line( "[p2sr]   count divider: 1 (off), set at read %llu of %llu", set_at, reads );
				return;
			}

			// the snap that is armed.
			output.line(
			    "[p2sr]   count divider: %u %u, carry %lld %lld, set at read %llu of %llu, map loaded at read %llu",
			    static_cast< unsigned >( divider.divider_x( ) ), static_cast< unsigned >( divider.divider_y( ) ),
			    static_cast< long long >( divider.carry_x( ) ), static_cast< long long >( divider.carry_y( ) ), set_at,
			    reads, static_cast< unsigned long long >( mouse.map_read( ) ) );
		}

		// the menus' sounds go through the engine's sound system once the bridge found it, in the pause menu too.
		const char* menu_sounds_state( const UiSounds& sounds, const EngineBridge& engine ) {
			if( !sounds.enabled( ) )
				return "off";

			if( !engine.ui_sound_available( ) )
				return "on, but the engine's sound interface (IEngineSoundClient003) wasn't found";

			return engine.ui_sound_plays_paused( ) ? "on" : "on, but held while the game is paused";
		}

		void print_sounds_and_engine( const Client& client, const output_t& output ) {
			const EngineBridge& engine = client.game( ).m_engine;
			const UiSounds&     sounds = UiBackend::instance( ).sounds( );

			output.line( "[p2sr]   menu sounds: %s, volume %.0f%%", menu_sounds_state( sounds, engine ),
			             sounds.volume( ) * 100.0f );

			engine.print_status( output.m_print, output.m_context );
		}

		// -- what went wrong --

		void print_issues( const Client& client, const output_t& output ) {
			// the render hook finds out late (after the engine loads) whether it can draw; its problem joins the
			// install failures.
			const char* render_problem = client.game( ).m_render.problem( );

			if( client.errors( ).empty( ) && !render_problem )
				return;

			output.line( "[p2sr]   issues:" );

			for( const std::string& error : client.errors( ) )
				output.line( "[p2sr]     - %s", error.c_str( ) );

			if( render_problem )
				output.line( "[p2sr]     - %s", render_problem );
		}
	}

	// p2sr_feature, as p2boost_fix does for its fixes, for every row.
	void Client::feature_command( int arguments, const char* name, const char* value, print_fn_t print,
	                              void* context ) {
		if( !print )
			return;

		const output_t output{ print, context };

		// no name: every row.
		if( arguments <= 1 ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				print_described_row( *this, index, output );

			output.line( "[p2sr]   p2sr_feature <name> says what one does" );
			return;
		}

		// which row is it?
		const std::size_t index = find_feature( name );

		if( index == feature_count || arguments > 3 ) {
			output.line( "[p2sr] usage: p2sr_feature [name] [value]; run p2sr_feature for the list" );
			return;
		}

		// a value: set the row first.
		if( arguments == 3 && !set_row( *this, index, value, output ) )
			return;

		print_described_row( *this, index, output );

		// only a name: what the row does.
		if( arguments == 2 ) {
			const feature_info_t& row = feature_table[ index ];

			output.line( "[p2sr]   %s (%d..%d, default %d)", row.m_help,
			             settings::row_minimum( static_cast< feature_t >( index ) ), row.m_maximum, row.m_default );
		}
	}

	void Client::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		const output_t output{ print, context };

		// the client itself.
		output.line( "[p2sr] p2sr %s: %s, %s mode, active features: %s%s", version( ), m_started ? "started" : "not started",
		             run_mode_name( m_mode ), run_status_name( run_status( ) ), m_safe_mode ? ", safe mode" : "" );

		output.line( "[p2sr]   user data  %s", m_user_data.empty( ) ? "(none)" : m_user_data.c_str( ) );

		run( ).m_run_mode.print_status( print, context );
		loading( ).print_instant_status( print, context );

		// every feature row.
		for( std::size_t index = 0; index < feature_count; ++index )
			print_feature_row( *this, index, "", output );

		// what each area is doing.
		print_timer( *this, m_store, output );
		print_plugins_and_triggers( *this, output );
		print_coop( *this, output );
		print_fullgame_and_screens( *this, output );
		print_base_sets( *this, output );
		print_update_and_mods( *this, output );
		print_display( *this, output );
		print_present( *this, output );
		print_low_latency( *this, output );
		print_count_divider( *this, output );
		print_sounds_and_engine( *this, output );

		print_issues( *this, output );
	}

}
