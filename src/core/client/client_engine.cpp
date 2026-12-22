#include "client.h"

#include "bundled_dxvk.h"
#include "callback.h"
#include "engine_signatures.h"
#include "console.h"
#include "core_start.h"
#include "display_format.h"
#include "game_profile.h"
#include "os.h"
#include "platform_signatures.h"
#include "restart_cover.h"
#include "text.h"
#include "ui_backend.h"
#include "user_data.h"
#include "version.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"

#include <algorithm>
#include <iterator>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr {
	std::string Client::game_root( ) {
		// the folder holding bin: <game>/bin/engine.dll on Windows,
		// <game>/bin/linux32/engine.so on Linux.
		const std::uintptr_t engine = os::find_module( game::portal2_engine_signatures( ).engine_module );
		const std::string    path   = engine ? os::module_path( engine ) : std::string{ };
		for( std::filesystem::path folder                          = std::filesystem::u8path( path ).parent_path( );
		     !path.empty( ) && folder.has_relative_path( ); folder = folder.parent_path( ) ) {
			const std::string name = folder.filename( ).u8string( );
			if( name.size( ) == 3 && ( name[ 0 ] | 0x20 ) == 'b' && ( name[ 1 ] | 0x20 ) == 'i' &&
			    ( name[ 2 ] | 0x20 ) == 'n' )
				return folder.parent_path( ).u8string( );
		}
		return { };
	}

	namespace {
		// the engine bridge serves p2sr_status from the console.
		void print_client_status( void* client, print_fn_t print, void* context ) {
			static_cast< const Client* >( client )->print_status( print, context );
		}
	}

	// the bundled DXVK loads now or not at all: the engine, and the game's
	// own DXVK with it, loads after the client starts. from here its row says
	// whether this run renders through it, which the run badge reads; its
	// setting says what the next start loads. the row stays switchable, and
	// a failure leaves the game's own DXVK and says why in p2sr_status.
	void Client::install_bundled_dxvk( ) {
		int&        row = m_features[ static_cast< std::size_t >( feature_t::newer_dxvk ) ];
		std::string problem;
		row = row && boot::load_bundled_dxvk( core_folder( ), problem ) ? 1 : 0;
		require( feature_t::newer_dxvk, true, "" );
		require( problem.empty( ), ( "newer_dxvk: " + problem + "; the game's own DXVK runs" ).c_str( ) );
	}

	// the layer goes into the loader's environment now or not at all: the
	// renderer makes its Vulkan instance once, at the engine's start. it
	// loads in every game: a window's vsync and the display times
	// need it, and it measured free (docs/performance.md). the vendor's
	// extensions go on the game's device wherever the GPU has them, so the
	// Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows switch live.
	// P2SR_NO_VULKAN_LAYER=1 leaves it out (development:
	// the cost measure, a driver that minds it). where the loader ignores
	// its environment (a game run as administrator), the layer goes
	// straight under the bundled DXVK, loaded just before, instead: only one
	// of the two ways, so it never loads twice.
	void Client::install_vulkan_layer( ) {
		if( os::environment_variable( "P2SR_NO_VULKAN_LAYER" ) == "1" ) {
			vulkan_layer( ).set_boot_problem(
			    "the client's Vulkan layer is off for this start (P2SR_NO_VULKAN_LAYER)" );
			vulkan_layer( ).start_probe( );
			return;
		}

		// P2SR_VULKAN_LAYER_UNDER_DXVK=1 takes that way in any game (tests).
		if( os::loader_ignores_environment( ) || os::environment_variable( "P2SR_VULKAN_LAYER_UNDER_DXVK" ) == "1" ) {
			const std::uintptr_t dxvk = os::find_module( os::dxvk_module_name );
			if( !dxvk ) {
				vulkan_layer( ).set_boot_problem(
				    "in a game run as administrator the client's Vulkan layer needs Newer DXVK on" );
				vulkan_layer( ).start_probe( );
			} else if( !vulkan_layer( ).place_under( dxvk ) ) {
				vulkan_layer( ).set_boot_problem(
				    "the client's Vulkan layer couldn't be put under DXVK in a game run as administrator" );
				vulkan_layer( ).start_probe( );
			}
			return;
		}

		const std::uintptr_t core = os::module_containing( reinterpret_cast< const void* >( &VulkanLayer::negotiate ) );
		const std::string    path = core ? os::module_path( core ) : std::string{ };
		std::string          problem;
		if( path.empty( ) || !boot::install_vulkan_layer(
		                         path, ( std::filesystem::u8path( m_user_data ) / "vulkan" ).u8string( ), problem ) ) {
			vulkan_layer( ).set_boot_problem( "the client's Vulkan layer manifest couldn't be written" );
			vulkan_layer( ).start_probe( );
		}
	}

	// mat_vsync in a window: the game asks DXVK for immediate
	// presents in every window and never resets the device for mat_vsync
	// there, so the layer presents in FIFO while it is on.
	void Client::follow_window_vsync( void* client, const frame_event_t& ) {
		Client& self = *static_cast< Client* >( client );
		if( !self.m_mat_vsync )
			self.m_mat_vsync = self.m_engine.find_variable( "mat_vsync" );
		const present_path_t path = self.m_render.present_path( );
		vulkan_layer( ).set_window_vsync( self.m_mat_vsync && path.m_known && path.m_windowed &&
		                                  self.m_mat_vsync->value_integer( ) != 0 );
	}

	void Client::install_latency_rows( ) {
		require( m_latency_rows.add( m_config ) && m_config.add_listener( &follow_latency_rows, this ) &&
		             m_events.add_listener< frame_event_t >( &offer_latency_rows, this ),
		         "NVIDIA Reflex and AMD Anti-Lag 2 rows couldn't be added: Low latency keeps the client's pacing" );
		choose_latency_path( );
	}

	// the layer runs the vendor path the rows ask for, where the game's
	// device has it; Low latency's pacing steps aside meanwhile
	// (fixes/latency/frame_limiter.h).
	void Client::choose_latency_path( ) noexcept {
		vulkan_layer( ).choose( m_latency_rows.chosen( m_config ) );
		vulkan_layer( ).set_boost( m_latency_rows.boost( m_config ) );
	}

	void Client::follow_latency_rows( void* client, setting_id_t setting ) {
		Client& self = *static_cast< Client* >( client );
		if( self.m_latency_rows.owns( setting ) )
			self.choose_latency_path( );
	}

	// once the vendor path is known (the layer's device, which DXVK makes
	// at the first Present, or the probe's answer without the layer), or
	// 600 frames passed without either, only that vendor's row stays. it
	// changes once, on the game thread, where the settings screen reads it.
	void Client::offer_latency_rows( void* client, const frame_event_t& ) {
		Client& self = *static_cast< Client* >( client );
		if( self.m_latency_offered )
			return;

		latency_path_t have = latency_path_t::client;
		if( !vulkan_layer( ).offered( have ) && ++self.m_latency_frames < 600 )
			return;

		self.m_latency_offered = true;
		self.m_latency_rows.offer( have );
		self.choose_latency_path( );
	}

	void Client::install_engine( ) {
		// the UI draws through the game's D3D9 device once it exists; the
		// documents live next to the core in ui/. whether the renderer chain
		// is right is only known later, so the hook reports that itself.
		const std::string ui_log = ( std::filesystem::u8path( m_user_data ) / "logs" / "ui.log" ).u8string( );
		m_ui_folder              = core_folder( ) + "/ui";
		require( m_render.install( m_ui_folder.c_str( ), ui_log.c_str( ) ),
		         "UI unavailable: the render hook couldn't start" );
		// the screens' events (clicks, keys, typing) are raised where the UI
		// takes input, on the thread that presents, and run here on the game
		// thread: first of every frame, so the frame's other listeners
		// already see what they did.
		require( m_events.add_listener< frame_event_t >(
		             []( void*, const frame_event_t& ) { UiBackend::instance( ).run_events( ); }, this ),
		         "the screens don't answer: no room for the UI's frame listener" );
		// the UI draws from the engine's start-up (the boot screen),
		// but takes the window's input only once the engine runs frames: by
		// then the engine's and the input system's window handlers are in,
		// so the UI's goes over them as it always has.
		require( m_events.add_listener< frame_event_t >( &attach_input, this ),
		         "the screens take no input: no room for the UI's input listener" );
		// the display adjustments join the render hook once it draws.
		// the first frame comes before the fixes' (restore_options runs
		// r_intensity, which this registers).
		require( m_events.add_listener< frame_event_t >( &attach_display, this ) &&
		             m_events.add_listener< client_shutdown_event_t >( &remove_display, this ),
		         "display adjustments unavailable: no room for their listeners" );

		// the engine bridge fires the game events and fills m_game_state. it
		// waits for the engine in the background, so which of its pieces
		// failed is only known later; it reports those itself.
		// the frame trace records on every frame the bridge sees, with or
		// without the performance fixes; p2sr_trace is the bridge's command.
		m_frame_metrics.reset( new( std::nothrow ) FrameMetrics{ } );
		require( m_frame_metrics != nullptr, "p2sr_trace unavailable: no memory for the frame trace" );
		m_engine.set_frame_trace( m_frame_metrics.get( ), member_callback< &Client::trace >, this );
		m_render.set_frame_trace( m_frame_metrics.get( ) );
		vulkan_layer( ).set_metrics( m_frame_metrics.get( ) );
		m_render.set_present_timing( &m_fixes.present_timing( ) );
		require( m_events.add_listener< frame_event_t >( &follow_window_vsync, this ),
		         "mat_vsync in a window is unavailable: no room for its frame listener" );
		// world drawing: the bridge projects its shapes into these lines every
		// frame and the UI draws them.
		m_screen_lines.reset( new( std::nothrow ) ScreenLines{ } );
		require( m_screen_lines != nullptr, "world drawing unavailable: no memory for its lines" );
		m_engine.set_screen_lines( m_screen_lines.get( ) );
		UiBackend::instance( ).set_screen_lines( m_screen_lines.get( ) );
		m_engine.set_scene_draw( &UiBackend::DrawScene, &UiBackend::instance( ) );
		// a test run never writes the player's own config.
		if( m_test_mode )
			m_engine.keep_config_out_of_cloud( );
		require( m_engine.install( m_events, m_game_state, &print_client_status, this ),
		         "game events unavailable: the engine bridge couldn't start" );
		// load_delay waits in map_loaded; whether the bridge hooked it is
		// known at the first frame (connect_console).
		require( feature_t::load_delay, true, "" );
		// p2sr_feature goes next to p2sr_status once the bridge reached the
		// console, on every OS and game, with or without the performance fixes.
		require( m_events.add_listener< frame_event_t >( &connect_console, this ),
		         "p2sr_feature is missing: no room for its frame listener" );

		// modpacks mount through the bridge's file system once the engine is
		// up; whether this OS has the slots for it is known at the first
		// frame (connect_console). the page refreshes when a scan comes back,
		// and the run badge follows what is mounted: a modpack Run
		// mode doesn't allow, whatever mounted it.
		modpacks::modpacks_sources_t modpacks{ };
		modpacks.m_config    = &m_config;
		modpacks.m_events    = &m_events;
		modpacks.m_user_data = m_user_data.c_str( );
		modpacks.m_mounts    = member_callback< &Client::m_engine, &EngineBridge::asset_mounts >;
		modpacks.m_context   = this;
		modpacks.m_changed   = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            client.m_modpacks_page.refresh( );
            client.m_run_mode.set_unapproved_modpack( client.m_modpacks.unapproved_mounted( ) );
            // a recording writes what is mounted when that changed.
            client.m_demo_stamps.modpacks_changed( );
		};
		modpacks.m_changed_context = this;
		// a change applied in a map loads the level again: a chamber
		// the way the Restart key restarts it, any other map with its
		// restart command.
		modpacks.m_restart = member_callback< &Client::m_restart, &restart::Restart::request >;
		modpacks.m_run     = member_callback< &Client::run_command >;
		// never while a run's timer goes, for a change found on its own.
		modpacks.m_run_going = member_callback< &Client::timer_running >;
		require( feature_t::modpacks, m_modpacks.install( modpacks ),
		         "modpacks unavailable: the config refused their setting or no events" );

		// the performance fixes install on the game thread at the first frame
		// (Fixes::start), so every performance row stays unavailable until
		// fixes_installed( ) fills them in from what actually installed.
		const Fixes::host_t fixes_host{
		    this,
		    []( Client& client ) { client.fixes_installed( ); },
		    []( Client& client, const feature_values_t& values ) { client.set_performance( values ); },
		    m_frame_metrics.get( ),
		    &m_load_hooks,
		    // the display adjustments reached the fixes after they installed
		    // (attach_display): partner_view_fps follows.
		    []( Client& client, const char* problem ) {
			    client.m_available[ static_cast< std::size_t >( feature_t::partner_view_fps ) ] =
			        client.m_fixes.available( feature_t::partner_view_fps );
			    if( problem )
				    client.m_errors.emplace_back( problem );
			    client.apply_enabled_state( );
		    },
		    // p2sr_coop_spawn_test is development: off in Run mode.
		    []( Client& client, const char* command ) {
			    return client.m_run_mode.allow_development( command, &console_print_line, nullptr );
		    },
		};
		require( m_fixes.start( m_events, fixes_host ), "performance fixes couldn't start" );
		// automatic demos record through the bridge; the files stay in the
		// user data folder.
		m_demo_folder = ( std::filesystem::u8path( m_user_data ) / "demos" ).u8string( );
		m_demo_recorder.connect( &m_engine, m_demo_folder + "/recording" );
		// the stamps install before the demos, so their listeners run first:
		// a run's end goes into the demo before the demos feature stops it.
		demos::stamps_sources_t stamp_sources{ };
		stamp_sources.m_events  = &m_events;
		stamp_sources.m_sink    = &m_demo_recorder;
		stamp_sources.m_version = version( );
		stamp_sources.m_client_library =
		    os::module_path( os::module_containing( reinterpret_cast< const void* >( &version ) ) );
		stamp_sources.m_binaries = { stamp_sources.m_client_library, os::executable_path( ) };
		// a recording's signature goes on the worker Demos moves files on,
		// ahead of the move.
		stamp_sources.m_files         = &m_demos.files( );
		stamp_sources.m_server_plugin = &EngineBridge::server_plugin;
		stamp_sources.m_game_root     = &Client::game_root;
		stamp_sources.m_context       = this;
		stamp_sources.m_state         = []( void* context, demos::stamp_state_t& state ) {
            const auto& client = *static_cast< const Client* >( context );
            state.m_mode       = client.mode( );
            state.m_run_status = client.run_status( );
            state.m_badge      = client.m_run_mode.badge( );
            for( std::size_t index = 0; index < feature_count; ++index ) {
                const auto which          = static_cast< feature_t >( index );
                state.m_features[ index ] = { client.feature( which ), client.feature_available( which ),
                                              client.feature_active( which ) };
            }
            // the funnel row acts in a challenge mode run, as the rules allow.
            demos::stamp_feature_t& funnel =
                state.m_features[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ];
            funnel.m_run_allowed = client.mode( ) == run_mode_t::run &&
                                   game_options::funnel_run_allowed( client.m_game_state.m_challenge_mode );
            funnel.m_active = funnel.m_active || ( funnel.m_run_allowed && funnel.m_value != 0 );
		};
		// the loaded-plugin record lists every loaded native mod's library.
		stamp_sources.m_native_mods = []( void* context, std::vector< demos::stamp_mod_t >& loaded ) {
			for( const mods::native_mod_t& mod : static_cast< const Client* >( context )->m_mods.native_mods( ) )
				loaded.push_back( { mod.m_id, mod.m_library } );
		};
		// whether this session is a game test run.
		stamp_sources.m_test_mode = []( void* context ) {
			return static_cast< const Client* >( context )->m_run_mode.test_mode( );
		};
		// the modpacks mounted, each with its manifest's hash.
		// the timer's paused ticks on Wakeup, for each pause's record.
		stamp_sources.m_timed_pause_ticks = []( void* context ) {
			return static_cast< const Client* >( context )->m_fullgame.wakeup_paused_ticks( );
		};
		// the fullgame save start chosen now.
		stamp_sources.m_run_save = []( void* context, demos::stamp_run_save_t& save ) {
			const fullgame::Timer&          timer  = static_cast< const Client* >( context )->m_fullgame;
			const fullgame::start_choice_t& choice = timer.start_choice( );
			if( !timer.category( ).m_start_choice || !choice.m_save )
				return false;
			save.m_start = choice.m_id;
			save.m_ticks = fullgame::start_ticks( timer.category( ), choice );
			save.m_path  = run_saves_folder( ) + "/" + choice.m_save + ".sav";
			return true;
		};
		stamp_sources.m_modpacks = []( void* context, std::vector< demos::stamp::modpack_t >& packs ) {
			static_cast< const Client* >( context )->m_modpacks.visit_mounted(
			    []( void* out, const std::string& name, const std::string& manifest_hash ) {
				    demos::stamp::modpack_t pack{ name, {} };
				    parse_hex( manifest_hash.c_str( ), manifest_hash.size( ), pack.m_manifest.data( ),
				               pack.m_manifest.size( ) );
				    static_cast< std::vector< demos::stamp::modpack_t >* >( out )->push_back( std::move( pack ) );
			    },
			    &packs );
		};
		// the Settings rows' values by place holding now.
		stamp_sources.m_places = []( void* context, std::vector< demos::stamp::place_t >& places ) {
			const auto& client = *static_cast< const Client* >( context );
			for( setting_id_t setting = 0; setting < client.m_config.count( ); ++setting ) {
				if( const settings::exception_t* place = client.m_feature_settings.holding_here( setting ) )
					places.push_back( place_stamp( client.m_config, client.m_feature_settings, setting, place, { } ) );
			}
		};
		// the crosshair's and the portal indicator's options, kept outside
		// the console, and the pictures they draw.
		stamp_sources.m_settings.m_config = &m_config;
		stamp_sources.m_settings.m_names  = {
            crosshair::style_setting,     crosshair::size_setting,    crosshair::gap_setting,
            crosshair::thickness_setting, crosshair::outline_setting, crosshair::resolution_setting,
            crosshair::scaling_setting,   crosshair::colour_setting,  crosshair::quickhud_style_setting,
            crosshair::blue_setting,      crosshair::orange_setting };
		stamp_sources.m_settings.m_context = this;
		// the picture a style chooses (#1415: the styles name them).
		stamp_sources.m_settings.m_files = []( void* context, const char* setting,
		                                       std::vector< demos::setting_file_t >& files ) {
			const auto&       client = *static_cast< const Client* >( context );
			const bool        single = std::strcmp( setting, crosshair::style_setting ) == 0;
			const std::string choice = single ? crosshair::chosen_picture( client.m_config )
			                           : std::strcmp( setting, crosshair::quickhud_style_setting ) == 0
			                               ? crosshair::chosen_set( client.m_config )
			                               : "";
			if( choice.empty( ) )
				return;
			const std::filesystem::path folder = std::filesystem::u8path( client.m_user_data ) /
			                                     crosshair::pictures_folder;
			if( !single ) {
				// a picture set: a folder of one picture per side and state.
				for( const auto& side : crosshair::set_files ) {
					for( const char* file : side )
						files.push_back( { choice + "/" + file,
						                   ( folder / std::filesystem::u8path( choice ) / file ).u8string( ) } );
				}
				return;
			}
			// a picture: "<choice>.png", the extension in any case.
			std::error_code error;
			for( std::filesystem::directory_iterator entry{ folder, error }, end; !error && entry != end;
			     entry.increment( error ) ) {
				const std::string name = entry->path( ).filename( ).u8string( );
				if( name.size( ) == choice.size( ) + 4 && name.compare( 0, choice.size( ), choice ) == 0 &&
				    equal_without_case( name.c_str( ) + choice.size( ), ".png" ) ) {
					files.push_back( { name, entry->path( ).u8string( ) } );
					return;
				}
			}
			files.push_back( { choice + ".png", ( folder / std::filesystem::u8path( choice + ".png" ) ).u8string( ) } );
		};
		require( m_demo_stamps.install( stamp_sources ), "demo stamps unavailable: no room for their event listeners" );
		demos::demos_sources_t demo_sources{ };
		demo_sources.m_events   = &m_events;
		demo_sources.m_store    = &m_store;
		demo_sources.m_recorder = &m_demo_recorder;
		demo_sources.m_folder   = m_demo_folder;
		demo_sources.m_keep     = demos::keep_setting( m_config );
		demo_sources.m_context  = this;
		demo_sources.m_counts   = member_callback< &Client::m_timer, &timer::Timer::counts >;
		require( feature_t::auto_demos, m_demos.install( demo_sources ),
		         "automatic demos unavailable: no demos folder" );
		// the commands any demo carries pass the block on their way
		// from the demo player to the console.
		if( m_demo_commands.install( m_config ) )
			DemoPlayer::set_command_filter( &demos::CommandBlock::filter_command, &m_demo_commands );
		else
			m_errors.emplace_back( "demo command block unavailable: the config refused its settings" );
		// front-end trims; on an OS without their values the rows just stay
		// unavailable in p2sr_status.
		if( HideStockMenu::supported( ) )
			require( feature_t::hide_stock_menu, m_hide_stock_menu.install( m_events ),
			         "hide_stock_menu couldn't start" );
		// the client's loading screen covers every load. the engine
		// says when a load starts, moves on and finishes through the load
		// hooks; frames don't run meanwhile. at the start the stock front
		// end stays hidden under the client's screen, or is shown so the
		// stock loading screen draws when the client's is off. the screen's
		// frame listener comes before the menu cursor's, so the frame that
		// closes it never shows the cursor.
		require_ui( feature_t::loading_screen, loading::LoadingScreen::document, []( Client& client ) {
			loading::LoadingScreen::sources_t sources{ };
			sources.m_ui      = &client.m_ui;
			sources.m_events  = &client.m_events;
			sources.m_context = &client;
			sources.m_closed  = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                client.m_hide_stock_menu.release_load( );
                client.log_load( );
			};
			sources.m_presents_seen = []( void* ) { return UiBackend::instance( ).present_stats( ).m_presents; };
			sources.m_settled       = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                client.log_bar( client.m_loading.file( )[ 0 ] ? client.m_loading.file( ) : "load",
                                client.m_loading.progress_bar( ), client.m_loading.timing( ).m_max_update_gap_us );
			};
			sources.m_present = []( void* context ) {
				return static_cast< Client* >( context )->m_render.present_ui( loading::present_interval_us );
			};
			// a fullgame run's time, standing still under load removal.
			sources.m_run_time = []( void* context, char* text, std::size_t size ) {
				const fullgame::Timer& run = static_cast< Client* >( context )->m_fullgame;
				if( run.state( ) != timer::timer_state_t::running )
					return false;
				display::format_time( run.ticks( ), text, size, run.interval_per_tick( ) );
				return true;
			};
			return client.m_loading.install( sources );
		} );
		// the boot screen shares the loading screen's row: from the
		// UI's first frame to the menu, moved and presented by the engine's
		// start-up stages until the engine runs frames.
		// a restart's switching screen, the boot screen's look.
		require_ui( feature_t::loading_screen, loading::SwitchingScreen::document,
		            []( Client& client ) { return client.m_switching.install( client.m_ui, client.m_events ); } );
		if( this == &g_client && feature( feature_t::loading_screen ) ) {
			require_ui( feature_t::loading_screen, loading::BootScreen::document, []( Client& client ) {
				loading::BootScreen::sources_t boot{ };
				boot.m_ui      = &client.m_ui;
				boot.m_events  = &client.m_events;
				boot.m_context = &client;
				boot.m_present = []( void* context ) {
					return static_cast< Client* >( context )->m_render.present_ui( loading::present_interval_us );
				};
				boot.m_presents_seen = []( void* ) { return UiBackend::instance( ).present_stats( ).m_presents; };
				boot.m_presents      = []( void* context, bool enabled ) {
                    static_cast< Client* >( context )->m_render.set_load_presents( enabled );
				};
				// the menu, or the screen a restart went back to; a map a
				// restart goes back to takes over with its load.
				boot.m_ready = []( void* context ) {
					const Client& client = *static_cast< const Client* >( context );
					return !client.m_resumed &&
					       ( client.m_menu.showing( ) || !client.feature_active( feature_t::main_menu ) );
				};
				boot.m_closed = []( void* context, std::int64_t shown_us ) {
					auto& client = *static_cast< Client* >( context );
					UiBackend::instance( ).trace_presents( nullptr );
					client.log_frames( "boot" );
					client.log_bar( "boot", client.m_boot.progress_bar( ), -1 );
					early_log(
					    "[p2sr] boot: the boot screen showed %.3f s, %u start-up stages, %u presented, the bar at %d%%",
					    static_cast< double >( shown_us ) / 1000000.0,
					    static_cast< unsigned >( client.m_startup_stages.stages( ) ),
					    static_cast< unsigned >( client.m_boot.presents( ) ), client.m_boot.percent( ) );
				};
				// a restart's cover hands its bar over and closes
				// once this screen is on screen.
				boot.m_cover_percent = []( void* ) { return os::restart_cover_percent( ); };
				boot.m_close_cover   = []( void* ) {
                    os::close_restart_cover( );
                    early_log( "[p2sr] restart: the boot screen is on screen; the cover window closed" );
				};
				// every present the boot screen is on, for the frame-by-frame log.
				UiBackend::instance( ).trace_presents( loading::BootScreen::screen_id );
				return client.m_boot.install(
				    boot, client.m_resumed ? client.switching_caption( client.m_resume.m_instant ) : nullptr );
			} );
			if( m_boot.showing( ) && m_startup_stages.install( ) ) {
				m_startup_stages.set_listener( &startup_stage, this );
				// the game's startup picture, drawn before the UI's first
				// frame, shows the boot screen's background and mark.
				loading::startup_files_t files;
				if( !loading::prepare_startup_files( m_ui_folder + "/screens/boot/startup_title.png",
				                                     m_user_data + "/cache/startup", files ) )
					m_errors.emplace_back( "the game's startup picture stays: the client's couldn't be written to its "
					                       "cache folder, or its path isn't plain ASCII" );
				else if( !m_startup_picture.install( files.m_background.c_str( ), files.m_title.c_str( ) ) )
					m_errors.emplace_back( std::string{ "the game's startup picture stays: " } +
					                       m_startup_picture.problem( ) );
			} else if( m_boot.showing( ) )
				m_errors.emplace_back(
				    std::string{
				        "the boot screen's bar moves only from the first frame: the engine's start-up stages " } +
				    ( m_startup_stages.problem( ) ? m_startup_stages.problem( ) : "couldn't be watched" ) );
		}
		if( LoadHooks::supported( ) ) {
			const load_listener_t load_listener{
			    []( void* context, const char* level, bool local_server ) {
				    auto& client = *static_cast< Client* >( context );
				    // a load straight from the start (a restart's map) takes
				    // over from the boot screen: the loading screen opens
				    // opaque on the same frame the boot screen fades under it.
				    client.m_boot.hand_over( );
				    const bool hidden = client.m_hide_stock_menu.hiding( );
				    const bool shown  = client.m_loading.begin( level, local_server );
				    UiBackend::instance( ).trace_presents( shown ? loading::LoadingScreen::screen_id : nullptr );
				    client.m_render.set_load_presents( shown );
				    client.m_hide_stock_menu.load_started( shown );
				    console_detail(
				        "[p2sr] loading: %s started (%s server); the stock front end was %s; %s loading screen\n",
				        level ? level : "(no name)", local_server ? "local" : "remote", hidden ? "hidden" : "shown",
				        shown ? "the client's" : "the stock" );
			    },
			    member_callback< &Client::m_loading, &loading::LoadingScreen::progress >,
			    []( void* context ) {
				    auto& client = *static_cast< Client* >( context );
				    client.m_loading.finish( );
				    client.m_render.set_load_presents( false );
				    console_detail( "[p2sr] loading: finished\n" );
			    },
			    this,
			};
			require( m_load_hooks.install( m_events ) && m_load_hooks.add_listener( load_listener ),
			         "the load hooks couldn't start: the loading screen is off" );
		}
		// the game's own challenge mode stats popups never show; found
		// out on the game thread: without the commands the row goes off, and
		// p2sr_status says why.
		HideCmPopup::sources_t popup_sources{ };
		popup_sources.m_events  = &m_events;
		popup_sources.m_context = this;
		popup_sources.m_cvar    = member_callback< &Client::m_engine, &EngineBridge::cvar >;
		popup_sources.m_failed  = &row_failed< feature_t::hide_cm_popup >;
		// without the cheated-run popup's handler the row still keeps
		// the other popups closed; p2sr_status says which one stays.
		popup_sources.m_problem = []( void* context, const char* why ) {
			static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "hide_cm_popup: " } + why );
		};
		require( feature_t::hide_cm_popup, m_hide_cm_popup.install( popup_sources ), "hide_cm_popup couldn't start" );
		// a `map` from a challenge mode session runs as `disconnect; map`.
		MapFromChallenge::sources_t map_sources{ };
		map_sources.m_events  = &m_events;
		map_sources.m_state   = &m_game_state;
		map_sources.m_context = this;
		map_sources.m_cvar    = member_callback< &Client::m_engine, &EngineBridge::cvar >;
		map_sources.m_run     = member_callback< &Client::run_command >;
		map_sources.m_failed  = []( void* context, const char* why ) {
            static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "map from challenge mode: " } +
			                                                           why );
		};
		require( m_map_from_challenge.install( map_sources ), "map from challenge mode couldn't start" );
		// the OS cursor shows while a client screen is open; without
		// it the game's own input context hides it at the menu. a load keeps
		// the game's cursor (the loading screen takes no clicks), and so does a
		// demo with its UI or its playback bar hidden, unless it asks "Leave
		// the demo?".
		require( m_menu_cursor.install(
		             m_events,
		             []( void* context ) {
			             const auto& client = *static_cast< const Client* >( context );
			             return UiBackend::instance( ).wants_input( ) && !client.m_loading.covering( ) &&
			                    ( !client.m_playback.bar_out_of_sight( ) || client.m_playback.asking( ) );
		             },
		             this ),
		         "menu cursor couldn't start" );
	}

	// the run saves are the approved ones bundled in the client
	// folder, whatever the mode. A build without them still gets the
	// redirect; the Fullgame screen says they are missing.
	void Client::install_save_redirect( ) {
		// a failed redirect: the bridge lists what it couldn't find among its
		// own problems.
		const char* problem = nullptr;
		if( !m_engine.save_redirect_supported( ) )
			problem = "the file system's slots for them aren't known on this OS";
		else if( !m_engine.redirect_saves( run_saves_folder( ).c_str( ) ) )
			problem = "the game's saves couldn't be kept out of its folder (see the engine bridge above)";
		require( !problem,
		         ( std::string{ "run saves (Vault, Container Ride) unavailable: " } + ( problem ? problem : "" ) )
		             .c_str( ) );
	}

	// the first frame, once.
	void Client::attach_input( void* context, const frame_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		client.m_events.remove_listener< frame_event_t >( &attach_input, context );
		client.m_render.attach_input( );
	}

	void Client::attach_display( void* context, const frame_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		if( !client.m_display.installed( ) && !client.m_display.install( client.m_engine.cvar( ) ) ) {
			client.m_events.remove_listener< frame_event_t >( &attach_display, context );
			client.m_errors.emplace_back( "display adjustments unavailable: the console or mat_monitorgamma and "
			                              "mat_viewportscale weren't found; Brightness, Render scale and Intensity do "
			                              "nothing under Vulkan" );
			client.m_fixes.attach_display( nullptr );
			return;
		}

		// the render hook finds the device on its own thread; until then, try
		// again next frame.
		const render_state_t state = client.m_render.state( );
		if( state == render_state_t::waiting_for_modules || state == render_state_t::waiting_for_device )
			return;

		client.m_events.remove_listener< frame_event_t >( &attach_display, context );
		portal2_modules_t modules;
		modules.refresh( );
		if( state != render_state_t::drawing || !client.m_display.attach( client.m_render.device( ), modules ) ) {
			client.m_errors.emplace_back( "display adjustments unavailable: the D3D9 device's SetViewport couldn't be "
			                              "hooked; Brightness in a window, Render scale and Intensity do nothing" );
			client.m_fixes.attach_display( nullptr );
			return;
		}

		client.m_render.set_display( &client.m_display );
		// the performance fixes get its hooks, as p2boost's Plugin hands them
		// over.
		client.m_fixes.attach_display( &client.m_display );
		if( !client.m_display.viewport_commit_found( ) )
			client.m_errors.emplace_back(
			    game::portal2_platform_signatures( ).viewport_commit_skip
			        ? "display adjustments: shaderapivk's zero-size viewport skip didn't match; with Render scale "
			          "below 100% a hidden split-screen view may show"
			        : "display adjustments: shaderapivk's zero-size viewport skip isn't ported to this OS yet; with "
			          "Render scale below 100% a hidden split-screen view may show" );
	}

	void Client::remove_display( void* context, const client_shutdown_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		client.m_fixes.release_display( );
		client.m_render.set_display( nullptr );
		client.m_display.remove( );
	}

	bool Client::variable_value( const char* name, float& value ) const {
		// r_intensity is the display adjustments' command, not a cvar.
		if( name && std::strcmp( name, "r_intensity" ) == 0 ) {
			value = m_display.intensity( );
			return m_display.installed( );
		}
		// the menu sounds' rows are the client's settings.
		if( m_menu_sounds.value( name, value ) )
			return true;

		const con_var_t* variable = m_engine.find_variable( name );
		if( !variable )
			return false;

		value = variable->value_float( );
		return true;
	}

	bool Client::variable_text( const char* name, std::string& text ) const {
		const con_var_t* variable = m_engine.find_variable( name );
		if( !variable )
			return false;

		text = variable->value_text( );
		return true;
	}

	// p2boost's p2boost_trace: the buffer keeps earlier traces, and stopping
	// writes all of it to the user data folder, never next to the game.
	void Client::trace( bool enabled ) {
		if( !m_frame_metrics ) {
			console_print( "[p2sr] frame metrics are unavailable\n" );
			return;
		}

		// the game thread's mouse messages are counted only while tracing.
		if( enabled )
			m_frame_metrics->set_counting_mouse( m_mouse_messages.start( m_frame_metrics.get( ) ) );
		else
			m_mouse_messages.stop( );
		m_frame_metrics->set_tracing( enabled );
		if( enabled ) {
			console_print( "[p2sr] tracing frames; p2sr_trace 0 writes logs/frame_metrics.csv\n" );
			return;
		}

		std::error_code             error;
		const std::filesystem::path folder = std::filesystem::u8path( m_user_data ) / "logs";
		std::filesystem::create_directories( folder, error );
		const std::string path = ( folder / "frame_metrics.csv" ).u8string( );
		console_print( "[p2sr] metrics %s: %s\n", m_frame_metrics->dump( path ) ? "written" : "write failed",
		               path.c_str( ) );

		// the trace that ended, in one line scripts/latency_bench.ps1 reads.
		const frame_summary_t summary = m_frame_metrics->summary( );
		// input to display: the driver's own word that a frame was
		// shown, through the client's Vulkan layer; why there is none.
		const char* no_display = summary.m_display_frames ? nullptr : vulkan_layer( ).display_problem( );
		console_print( "[p2sr] trace summary: frames %u, average %.1f fps, 1%% low %.1f fps, 0.1%% low %.1f fps, frame "
		               "time sd %.3f ms; "
		               "input to present (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms; mouse messages per frame "
		               "(%u frames) average %.2f max %u; "
		               "input to display (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms%s%s\n",
		               static_cast< unsigned >( summary.m_frames ), summary.m_average_fps, summary.m_low_1_fps,
		               summary.m_low_01_fps, summary.m_frame_sd_ms, static_cast< unsigned >( summary.m_latency_frames ),
		               summary.m_latency_p50_ms, summary.m_latency_p90_ms, summary.m_latency_p99_ms,
		               summary.m_latency_max_ms, static_cast< unsigned >( summary.m_mouse_frames ),
		               summary.m_mouse_average, summary.m_mouse_max,
		               static_cast< unsigned >( summary.m_display_frames ), summary.m_display_p50_ms,
		               summary.m_display_p90_ms, summary.m_display_p99_ms, summary.m_display_max_ms,
		               no_display ? "; none: " : "", no_display ? no_display : "" );
	}

	// once per load, at its end.
	// the traced presents one by one, into the client's log while
	// the detail lines are on or a game test runs: each one's time from the
	// trace's start in ms and how opaque the covering screen was on it (1000
	// is fully), ten to a line, "s" marking one where it faded in over a
	// still of the frame before the load and "*" one off the arming thread.
	// a gap frame is one below 1000 without a still: the engine's own
	// drawing showed through.
	void Client::log_frames( const char* what ) {
		if( !console_details( ) && !m_test_mode )
			return;

		const UiBackend&      backend = UiBackend::instance( );
		const present_stats_t stats   = backend.present_stats( );
		const std::size_t     count   = std::min< std::size_t >( stats.m_presents, PresentTrace::max_frames );
		early_log( "[p2sr] frames %s: %u presents, %u gap frames (below 1000 without a still), %u fading in over a "
		           "still, %u off the game thread",
		           what, static_cast< unsigned >( stats.m_presents ), static_cast< unsigned >( stats.m_uncovered ),
		           static_cast< unsigned >( stats.m_stilled ), static_cast< unsigned >( stats.m_other_thread ) );
		for( std::size_t first = 0; first < count; first += 10 ) {
			char        line[ 400 ];
			std::size_t used = 0;
			for( std::size_t index = first; index < count && index < first + 10 && used < sizeof( line ); ++index ) {
				const present_frame_t frame   = backend.present_frame( index );
				const int             written = std::snprintf(
                    line + used, sizeof( line ) - used, "%s+%.1f %u%s%s", index == first ? "" : ", ",
                    static_cast< double >( frame.m_us ) / 1000.0, static_cast< unsigned >( frame.m_opacity ),
                    frame.m_still ? "s" : "", frame.m_thread ? "*" : "" );
				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}
			early_log( "[p2sr] frames %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	// a loading or boot screen's bar step by step, each step
	// presented before the next, like log_frames: its largest step and
	// longest stand-still (and the load's longest gap between the engine's
	// progress calls, gap_us, or -1), then each step's time in ms, the bar
	// and the engine's stage, ten to a line.
	void Client::log_bar( const char* what, const loading::ProgressBar& bar, std::int64_t gap_us ) {
		if( !console_details( ) && !m_test_mode )
			return;

		const loading::bar_sample_t* samples = bar.samples( );
		const std::size_t            count   = bar.sample_count( );
		const loading::bar_motion_t  motion  = bar.motion( );
		early_log( "[p2sr] bar %s: %u steps, largest step %.2f, longest still %.1f ms, longest engine gap %.1f ms",
		           what, static_cast< unsigned >( count ), static_cast< double >( motion.m_max_step ),
		           static_cast< double >( motion.m_max_still_us ) / 1000.0, static_cast< double >( gap_us ) / 1000.0 );
		for( std::size_t first = 0; first < count; first += 10 ) {
			char        line[ 400 ];
			std::size_t used = 0;
			for( std::size_t index = first; index < count && index < first + 10 && used < sizeof( line ); ++index ) {
				const loading::bar_sample_t& sample = samples[ index ];
				const int                    written =
				    std::snprintf( line + used, sizeof( line ) - used, "%s+%.1f %.2f s%d", index == first ? "" : ", ",
				                   static_cast< double >( sample.m_us ) / 1000.0, static_cast< double >( sample.m_bar ),
				                   static_cast< int >( sample.m_stage ) );
				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}
			early_log( "[p2sr] bar %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	// an engine start-up stage on the main thread: the startup
	// picture's redirect and the boot screen's bar.
	void Client::startup_stage( void* context, const char* stage ) {
		auto& client = *static_cast< Client* >( context );
		client.m_startup_picture.stage( stage );
		client.m_boot.stage( stage );
		if( std::strcmp( stage, "DrawStartupGraphic - Finish" ) == 0 )
			early_log( "[p2sr] boot: startup picture: %u files the client's%s%s",
			           static_cast< unsigned >( client.m_startup_picture.redirected( ) ),
			           client.m_startup_picture.problem( ) ? "; " : "",
			           client.m_startup_picture.problem( ) ? client.m_startup_picture.problem( ) : "" );
	}

	void Client::log_load( ) {
		UiBackend&                    backend = UiBackend::instance( );
		const present_stats_t         stats   = backend.present_stats( );
		const loading::load_timing_t& timing  = m_loading.timing( );
		backend.trace_presents( nullptr );
		log_frames( m_loading.file( )[ 0 ] ? m_loading.file( ) : "load" );
		m_render.set_load_presents( false );
		const double average_ms = stats.m_presents > 1 ? static_cast< double >( stats.m_total_interval_us ) / 1000.0 /
		                                                     static_cast< double >( stats.m_presents - 1 )
		                                               : 0.0;
		console_detail( "[p2sr] loading: presents %u, %u without the loading screen opaque, %u off the game thread; "
		                "first %.1f ms, first covered %.1f ms, interval avg %.1f ms max %.1f "
		                "ms; own presents %u taking %.1f ms; engine updates %u, longest gap %.1f ms; finished %.1f ms, "
		                "closed %.1f ms; still %u fading in, read in %.1f ms\n",
		                stats.m_presents, stats.m_uncovered, stats.m_other_thread,
		                static_cast< double >( stats.m_first_us ) / 1000.0,
		                static_cast< double >( stats.m_first_covered_us ) / 1000.0, average_ms,
		                static_cast< double >( stats.m_max_interval_us ) / 1000.0, m_render.load_presents( ),
		                static_cast< double >( m_render.load_present_us( ) ) / 1000.0, timing.m_updates,
		                static_cast< double >( timing.m_max_update_gap_us ) / 1000.0,
		                static_cast< double >( timing.m_finished_us ) / 1000.0,
		                static_cast< double >( timing.m_closed_us ) / 1000.0, stats.m_stilled,
		                static_cast< double >( backend.still_us( ) ) / 1000.0 );
	}

}
