#include "client.h"

#include "callback.h"
#include "clock.h"
#include "console.h"
#include "frame_metrics.h"
#include "os.h"
#include "settings/settings_keys.h"
#include "settings/settings_layout.h"
#include "text.h"
#include "ui_backend.h"
#include "version.h"
#include "vulkan_layer.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr {
	// #1102: the tools that act only when used get Session settings rows
	// that do what their bind does: the same Practice action, so one path,
	// and Run mode refuses them there as it does the bind.
	void Client::practice_headings( ) {
		const char*       sections[ settings::FeatureSettings::max_practice_sections ]{ };
		const std::size_t count = m_feature_settings.practice_sections( sections, std::size( sections ) );
		const bool        run   = m_mode == run_mode_t::run;
		for( std::size_t index = 0; index < count; ++index ) {
			m_settings.set_heading_button( sections[ index ], "Switch to Practice", run ? []( void* context ) {
				static_cast< Client* >( context )->m_pause.switch_mode( run_mode_t::practice, false );
				return true;
			}
			                                                                            : nullptr,
			                               this );
		}

		// the restart that changes instant savestates, on the
		// savestates' heading in Practice mode: for runs in a game with
		// them, else with them for one game.
		bool switch_listed = false;
		for( std::size_t index = 0; index < count; ++index )
			switch_listed = switch_listed || std::strcmp( sections[ index ], settings::savestate_section ) == 0;
		if( run && switch_listed )
			return;
		const bool restart = !run && can_restart( );
		m_settings.set_heading_button( settings::savestate_section, m_instant_session ? "Restart for runs" : "Restart with instant savestates", restart ? []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			return client.restart_game( !client.m_instant_session );
		}
		                                                                                                                                                : nullptr,
		                               this );
	}

	bool Client::add_tool_rows( ) {
		using settings::row_tool_t;
		row_tool_t noclip{ practice::noclip_row_setting };
		noclip.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->m_practice_tools.noclipping( );
		};
		noclip.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->m_practice_tools.action( "noclip" );
		};
		row_tool_t timescale{ practice::timescale_row_setting };
		timescale.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->m_practice_tools.timescaled( );
		};
		timescale.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->m_practice_tools.action( "timescale" );
		};
		// a loop action stops a loop that runs; each row shows its own kind.
		row_tool_t loop{ practice::loop_row_setting };
		loop.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->m_practice_tools.looping_splits( );
		};
		loop.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->m_practice_tools.action( "loop_splits" );
		};
		row_tool_t bookmark_loop{ practice::bookmark_loop_row_setting };
		bookmark_loop.m_state = []( void* context ) {
			return static_cast< const Client* >( context )->m_practice_tools.looping_bookmarks( );
		};
		bookmark_loop.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->m_practice_tools.action( "loop_bookmarks" );
		};
		// on starts this coop chamber again with a partner, as the Practice
		// screen does; off stops the one that plays.
		row_tool_t partner{ recorded_partner::row_setting };
		partner.m_state = []( void* context ) {
			const auto& partner = static_cast< const Client* >( context )->m_recorded_partner;
			return partner.session( ) || partner.armed( );
		};
		partner.m_act = []( void* context, std::int32_t ) {
			auto& client = *static_cast< Client* >( context );
			if( client.m_recorded_partner.session( ) || client.m_recorded_partner.armed( ) ) {
				client.m_recorded_partner.stop( );
				return;
			}
			if( !cm::coop_map( client.m_game_state.m_map ) || !client.start_partner( client.m_game_state.m_map ) )
				client.m_ui.toast( "A recorded partner plays in a coop chamber with a board run", toast_t::info );
		};
		// Save and Load beside the slot rows; Set beside the EHM serial. a
		// start without instant savestates has no savestates: their
		// heading offers the restart that brings them (practice_headings,
		// #1019, #1218).
		row_tool_t savestates{ practice::savestate_slot_setting,      nullptr, nullptr, nullptr, { "save", "export" },
		                       { "Save savestate", "Load savestate" } };
		savestates.m_act = []( void* context, std::int32_t action ) {
			static_cast< Client* >( context )->m_practice_tools.action( action == 0 ? "save_savestate"
			                                                                        : "load_savestate" );
		};
		row_tool_t bookmarks{ practice::bookmark_slot_setting,     nullptr, nullptr, nullptr, { "save", "export" },
		                      { "Save bookmark", "Load bookmark" } };
		bookmarks.m_act = []( void* context, std::int32_t action ) {
			static_cast< Client* >( context )->m_practice_tools.action( action == 0 ? "save_bookmark"
			                                                                        : "load_bookmark" );
		};
		row_tool_t serial{ practice::ehm_serial_setting, nullptr, nullptr, nullptr, { "check" },
		                   { "Set slot serial" } };
		serial.m_act = []( void* context, std::int32_t ) {
			static_cast< Client* >( context )->m_practice_tools.action( "slot_serial" );
		};

		bool ok = true;
		for( row_tool_t* tool :
		     { &noclip, &timescale, &loop, &bookmark_loop, &partner, &savestates, &bookmarks, &serial } ) {
			tool->m_context = this;
			ok              = ok && m_settings.set_row_tool( *tool );
		}
		// Restart segment is a button on the Segment loops heading, as its bind is a key.
		return ok && m_settings.set_heading_button(
		                 settings::segment_section, "Restart segment",
		                 []( void* context ) {
			                 static_cast< Client* >( context )->m_practice_tools.action( "restart_segment" );
			                 return true;
		                 },
		                 this );
	}

	namespace {
		// the HUD's timer element; without it the HUD has nothing to show.
		constexpr const char* hud_document{ "screens/hud/timer.rml" };
	}

	void Client::install_hud( ) {
		// the HUD draws the timer, speed, inputs and run status over gameplay.
		require_ui( feature_t::hud, hud_document, []( Client& client ) {
			hud::hud_sources_t sources{ };
			sources.m_ui        = &client.m_ui;
			sources.m_config    = &client.m_config;
			sources.m_events    = &client.m_events;
			sources.m_store     = &client.m_store;
			sources.m_timer     = client.feature_available( feature_t::cm_timer ) ? &client.m_timer : nullptr;
			sources.m_attempts  = &client.m_attempts;
			sources.m_link      = client.feature_available( feature_t::coop_link ) ? &client.m_coop_link : nullptr;
			sources.m_triggers  = &client.m_triggers;
			sources.m_user_data = client.m_user_data.c_str( );
			// the coop connection element reads the engine's net channel.
			sources.m_connection         = member_callback< &Client::m_engine, &EngineBridge::coop_connection >;
			sources.m_connection_context = &client;
			// a demo's values come from its file, when the client started it.
			sources.m_demo_player_context = &client;
			sources.m_demo_player         = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                return client.m_playback.own_demo( )
				                   ? client.m_demo_values.at( client.m_demo_start_engine.playback_tick( ) )
				                   : player_state_t{ };
			};
			// the position's eye: the view offset of the player it shows.
			sources.m_view_offset         = member_callback< &Client::m_engine, &EngineBridge::player_view_offset >;
			sources.m_view_offset_context = &client;
			// the performance overlay's latencies: the frame trace's
			// input delay and the Vulkan layer's render time, timed only
			// while the overlay shows them.
			sources.m_latency_context = &client;
			sources.m_latency = []( void* context, bool delay, bool render, latency_reading_t* out, std::size_t max ) {
				FrameMetrics* metrics = static_cast< Client* >( context )->m_frame_metrics.get( );
				if( metrics )
					metrics->set_live( delay );
				vulkan_layer( ).set_live_timings( render );
				const std::size_t count = metrics && delay ? metrics->take_latencies( out, max ) : 0;
				return count + ( render ? vulkan_layer( ).take_render_times( out + count, max - count ) : 0 );
			};
			return client.m_hud.install( sources );
		} );

		// the fullgame timer's own HUD element joins the HUD's registry.
		if( feature_available( feature_t::hud ) && feature_available( feature_t::autosplitter ) )
			require( m_fullgame_hud.install( m_ui, m_events, m_hud.registry( ), m_fullgame ),
			         "the fullgame HUD element couldn't start: the UI refused its document or data" );

		// the viewsnap hint joins the HUD's registry.
		if( feature_available( feature_t::hud ) )
			require( m_viewsnap_hud.install( m_ui, m_hud.registry( ) ),
			         "the viewsnap hint couldn't start: the UI refused its document or data" );

		// the settings screen lists every setting the features above added;
		// each edit saves config.ini.
		require_ui( feature_t::settings_screen, settings::SettingsScreen::document,
		            []( Client& client ) { return client.m_settings.install( ); } );

		// the HUD layout editor moves the HUD's elements, mods' included;
		// Settings' HUD section, the pause menu and p2sr_hud_edit open it.
		if( feature_available( feature_t::hud ) ) {
			require( m_hud_editor.install( { &m_ui, &m_events, &m_hud, m_user_data.c_str( ) } ),
			         "the HUD layout editor couldn't start: the UI refused its document or data" );
			m_settings.set_heading_button( "HUD", "Edit layout", member_callback< &Client::open_hud_editor >, this );
		}

		// Leaderboards imports the player's own data from the boards again.
		if( feature_available( feature_t::leaderboards ) )
			m_settings.set_heading_button( "Leaderboards", "Import my times",
			                               member_callback< &Client::m_boards, &boards::Boards::import_again >, this );
	}

	// the menus' sounds: the UI asks for them as it is used, and the
	// game thread plays them through the engine's sound system. Settings >
	// Audio switches them and sets their volume.
	void Client::install_menu_sounds( ) {
		UiSounds& sounds = UiBackend::instance( ).sounds( );
		require( m_menu_sounds.install( m_config, sounds ), "menu sounds: their settings couldn't be added" );
		sounds.set_player(
		    []( void* context, ui_sound_t sound, const char* file, float volume ) {
			    auto&      client = *static_cast< Client* >( context );
			    const bool played = client.m_engine.play_ui_sound( file, volume );
			    // a game test reads the sounds from the console log.
			    if( client.m_test_mode )
				    console_detail( "[p2sr] ui sound %s: %s at %.2f%s\n", ui_sound_name( sound ), file, volume,
				                    !played ? ", not played: no engine sound interface"
				                    : !client.m_engine.ui_sound_plays_paused( )
				                        ? ", held while paused: no UI sound mark"
				                        : "" );
		    },
		    this );
	}

	void Client::install_settings_pages( ) {
		if( !feature_available( feature_t::settings_screen ) )
			return;

		// the game's options join the settings screen's navigation, before
		// the Mods page. values are the game's cvars and binds, read when a
		// page opens and changed through console commands, as the stock menu
		// does; the game writes its config itself.
		game_options::sources_t options{ };
		options.m_variable = member_callback< &Client::variable_value >;
		options.m_command  = member_callback< &Client::run_command >;
		// the material system's video mode; without it (p2sr_status says
		// why) the screen size, with the display mode unknown.
		options.m_video_mode = []( void* context, game_options::video_mode_t& mode ) {
			const EngineBridge& engine = static_cast< Client* >( context )->m_engine;
			bool                windowed{ };
			bool                borderless{ };
			if( engine.video_mode( mode.m_width, mode.m_height, windowed, borderless ) ) {
				mode.m_display = game_options::display_mode_t::fullscreen;
				if( windowed )
					mode.m_display = borderless ? game_options::display_mode_t::borderless
					                            : game_options::display_mode_t::windowed;
				return true;
			}

			view_matrix_t matrix{ };
			float         width{ };
			float         height{ };
			if( !engine.view( matrix, width, height ) )
				return false;

			mode = { static_cast< std::int32_t >( width ), static_cast< std::int32_t >( height ),
			         game_options::display_mode_t::unknown };
			return true;
		};
		options.m_binding = member_callback< &Client::m_engine, &EngineBridge::key_binding >;
		options.m_changed = member_callback< &Client::option_changed >;
		// a Settings row's binds show its label and description.
		options.m_setting_text = []( void* context, const char* setting, const char*& label,
		                             const char*& description ) {
			const Config&         config = static_cast< Client* >( context )->m_config;
			const setting_info_t* info   = config.info( config.find( setting ) );
			if( !info )
				return false;
			label       = info->m_label;
			description = info->m_description;
			return true;
		};
		// and the section that holds the row, for Your keys.
		options.m_setting_section = []( void* context, const char* setting ) -> const char* {
			const Config&         config = static_cast< Client* >( context )->m_config;
			const setting_info_t* info   = config.info( config.find( setting ) );
			return info ? settings::shown_section( *info ) : nullptr;
		};
		// the player's custom actions get a key row each.
		options.m_custom_action = []( void* context, std::size_t index, char* command, std::size_t command_size,
		                              char* name, std::size_t name_size ) {
			const auto& actions = static_cast< Client* >( context )->m_custom_actions.actions( );
			if( index >= actions.size( ) )
				return false;
			copy_text( command, command_size, custom_actions::action_bind( actions[ index ].m_id ) );
			copy_text( name, name_size, actions[ index ].m_name );
			return true;
		};
		// their "Key does..." steps join Your keys, which can move one.
		options.m_key_remap = []( void* context, std::size_t index, game_options::key_remap_t& remap ) {
			return game_options::remap_at( static_cast< Client* >( context )->m_custom_actions.actions( ), index,
			                               remap );
		};
		options.m_remap_key = []( void* context, std::uint32_t action, std::size_t step, std::int32_t code ) {
			custom_actions::CustomActions& actions = static_cast< Client* >( context )->m_custom_actions;
			return code == settings::key_none ? actions.remove_step( action, step )
			                                  : actions.set_remap_key( action, step, code );
		};
		options.m_context = this;
		require( m_game_options.install( options, m_ui, m_settings ),
		         "the game options pages couldn't start: the UI refused their document or data" );
		// Your keys' Go to opens the Settings row or custom action behind a key.
		game_options::owners_t owners{ };
		owners.m_setting = []( void* context, const char* name ) {
			return static_cast< Client* >( context )->m_config.find( name );
		};
		owners.m_action =
		    member_callback< &Client::m_custom_actions_page, &custom_actions::CustomActionsPage::show_action >;
		owners.m_context = this;
		m_game_options.set_owners( owners );

		// the Custom actions page; its actions are bound on Controls.
		custom_actions::page_sources_t actions{ };
		actions.m_ui       = &m_ui;
		actions.m_settings = &m_settings;
		actions.m_actions  = &m_custom_actions;
		actions.m_context  = this;
		actions.m_rows     = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            client.m_game_options.model( ).refresh( );
            return custom_actions::step_rows( client.m_config, client.m_game_options.model( ) );
		};
		actions.m_keys = []( void* context, const char* command ) {
			return static_cast< Client* >( context )->m_game_options.model( ).key_labels_of( command );
		};
		actions.m_capture =
		    member_callback< &Client::m_game_options, &game_options::GameOptionsScreen::capture_setting_bind >;
		actions.m_unbind =
		    member_callback< &Client::m_game_options, &game_options::GameOptionsScreen::clear_setting_bind >;
		require( m_custom_actions_page.install( actions ),
		         "the Custom actions page couldn't start: the UI refused its document or data" );
		// the viewsnap route editor panel (docs/viewsnaps-plan.md): the routes and Record
		// snap from this view; Edit viewsnaps on Session settings' Practice tools heading opens it.
		require( m_viewsnaps_panel.install( { &m_ui, &m_viewsnaps,
		                                      member_callback< &Client::m_engine, &EngineBridge::key_binding >, this,
		                                      m_user_data.c_str( ) } ),
		         "the viewsnap route editor couldn't start: the UI refused its document or data" );
		// the Viewsnaps page, like the Triggers page: the viewsnap rows, then every map's routes.
		if( feature_available( feature_t::settings_screen ) ) {
			const std::string         user_routes = m_user_data + "/viewsnaps/user";
			viewsnaps::page_sources_t page{ };
			page.m_ui          = &m_ui;
			page.m_events      = &m_events;
			page.m_settings    = &m_settings;
			page.m_config      = &m_config;
			page.m_viewsnaps   = &m_viewsnaps;
			page.m_base_folder = viewsnap_base( ).c_str( );
			page.m_user_folder = user_routes.c_str( );
			page.m_state       = &m_game_state;
			page.m_edit        = member_callback< &Client::open_viewsnap_editor >;
			page.m_context     = this;
			require( m_viewsnaps_page.install( page ),
			         "the Viewsnaps page couldn't start: the UI refused its document or data" );
		}
		require( m_events.add_listener< frame_event_t >( &held_keys_frame, this ),
		         "a key with several actions keeps some of them held: no room for its frame listener" );

		// the Mods page joins the settings screen's navigation.
		const std::string    mods_folder = m_user_data + "/mods";
		mods::mods_sources_t mods_sources{ };
		mods_sources.m_ui        = &m_ui;
		mods_sources.m_config    = &m_config;
		mods_sources.m_events    = &m_events;
		mods_sources.m_settings  = &m_settings;
		mods_sources.m_folder    = mods_folder.c_str( );
		mods_sources.m_safe_mode = m_safe_mode;
		mods_sources.m_context   = &m_mods;
		mods_sources.m_status    = member_callback< &mods::ModLoader::status >;
		// a mod's switch applies at the next start: the page offers to quit.
		mods_sources.m_quit         = member_callback< &Client::quit_game >;
		mods_sources.m_quit_context = this;
		require( m_mods_screen.install( mods_sources ),
		         "the Mods page couldn't start: the UI refused its document or data" );

		// the Modpacks page, after Mods; it says why modpacks are off.
		if( feature_available( feature_t::modpacks ) ) {
			modpacks::page_sources_t modpacks{ };
			modpacks.m_ui         = &m_ui;
			modpacks.m_settings   = &m_settings;
			modpacks.m_modpacks   = &m_modpacks;
			modpacks.m_context    = this;
			modpacks.m_off_reason = []( void* context ) -> const char* {
				const auto& client = *static_cast< const Client* >( context );
				if( client.feature_active( feature_t::modpacks ) )
					return nullptr;
				if( !client.feature_available( feature_t::modpacks ) )
					return "Modpacks aren't available: the client's status lists why.";
				return "Modpacks are switched off for this client.";
			};
			require( m_modpacks_page.install( modpacks ),
			         "the Modpacks page couldn't start: the UI refused its document or data" );
		}
	}

	// Settings and its pages load ahead once the main menu shows: the
	// first visit to a page would otherwise wait for its document, up to
	// 450 ms in the game. The UI loads them while the menu sits still.
	void Client::install_preload( ) {
		if( feature_available( feature_t::settings_screen ) )
			require( m_events.add_listener< frame_event_t >( &preload_frame, this ),
			         "Settings' pages load when first opened: no room for their frame listener" );
	}

	void Client::preload_frame( void* context, const frame_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		if( client.feature_available( feature_t::main_menu ) && !client.m_menu.showing( ) )
			return;

		client.m_events.remove_listener< frame_event_t >( &preload_frame, context );
		// the game's values are there by now: the game options pages make
		// their rows as they load, not when one first opens.
		client.m_game_options.fill( );
		UiBackend::instance( ).preload( settings::SettingsScreen::screen_id );
		for( std::size_t index = 0; index < client.m_settings.page_count( ); ++index )
			UiBackend::instance( ).preload( client.m_settings.pages( )[ index ].m_screen );
	}

	void Client::install_about_page( ) {
		if( feature_available( feature_t::settings_screen ) )
			require( m_about_page.install( m_ui, m_settings, version( ), core_folder( ).c_str( ) ),
			         "the About page couldn't start: the UI refused its document or data" );

		// at every start on the leaderboard's worker; the toast and the About line
		// come back on a frame. a development build never checks, only reads
		// what it could install.
		update_check::UpdateCheck::sources_t update{ };
		update.m_leaderboard = &m_leaderboard;
		update.m_events      = &m_events;
		update.m_config      = &m_config;
		update.m_ui          = &m_ui;
		update.m_about       = &m_about_page;
		// a development build offers the newest release on the Updates heading.
		update.m_settings  = feature_available( feature_t::settings_screen ) ? &m_settings : nullptr;
		update.m_user_data = m_user_data.c_str( );
		update.m_version   = version( );
		// the client folder p2sr and the core run from, where an update is
		// staged, and the package of the OS the core was built for.
		const std::string client_folder = core_folder( );
		update.m_client_folder          = client_folder.c_str( );
		update.m_package                = &update_check::package_for(
            os::module_path( os::module_containing( reinterpret_cast< const void* >( &core_folder ) ) ) );
		update.m_test_mode = m_test_mode;
		update.m_now       = unix_time( );
		update.m_log       = &console_detail_line;
		require( m_update_check.install( update ),
		         "the update check couldn't start: the board worker isn't running or its setting couldn't be added" );
	}

	// the pause menu: Esc in a level opens it instead of the game's own,
	// after the game paused the stock way (frontend/pause_takeover.h).
	// Resume is the engine's gameui_hide, the stock unpause; Restart
	// resumes, then takes the restart key's path; Select chamber resumes,
	// then loads the picked chamber in this session; Exit to menu leaves the
	// map, so the main menu shows. on an OS without the takeover's
	// signature the row just stays unavailable and the stock menu stays.
	void Client::install_pause( ) {
		if( !PauseTakeover::supported( ) )
			return;

		require_ui( feature_t::pause_menu, pause::PauseScreen::document, []( Client& client ) {
			pause::pause_actions_t actions{ };
			actions.m_context = &client;
			actions.m_resume  = member_callback< &Client::resume_game >;
			actions.m_restart = []( void* context ) {
				return static_cast< Client* >( context )->request_restart( true );
			};
			actions.m_restart_plan = []( void* context ) {
				return static_cast< Client* >( context )->m_restart.plan( );
			};
			actions.m_settings = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				return client.feature_active( feature_t::settings_screen ) && client.m_settings.open( );
			};
			actions.m_exit       = member_callback< &Client::leave_map >;
			actions.m_quit       = member_callback< &Client::quit_game >;
			actions.m_set_mode   = member_callback< &Client::set_mode >;
			actions.m_paused     = member_callback< &Client::m_pause_takeover, &PauseTakeover::game_ui_visible >;
			actions.m_hud_layout = member_callback< &Client::open_hud_editor >;
			// Select chamber stays in the session and the mode: in
			// coop start_map's changelevel takes the partner along, so no
			// new session starts and no one is invited again.
			// a chamber in challenge mode is a new attempt, which the pre-run
			// check may hold over the menu first.
			actions.m_load_chamber = []( void* context, const char* map ) {
				auto&                 client = *static_cast< Client* >( context );
				static constexpr auto load   = []( void* context, const char* target, const char* ) {
                    auto& client = *static_cast< Client* >( context );
                    return client.resume_game( ) && client.start_map( target, client.m_game_state.m_challenge_mode );
				};
				if( !client.m_game_state.m_challenge_mode )
					return load( context, map, nullptr );

				return client.m_preflight.start( { load, context, map, nullptr } );
			};
			// the coop host swap's entry: in online coop with a partner
			// who may run the client it shows, greyed with why while it can't act.
			actions.m_swap_view = member_callback< &Client::m_host_swap, &coop::HostSwap::view >;
			actions.m_swap      = member_callback< &Client::m_host_swap, &coop::HostSwap::act >;
			// leaving a run whose timer goes asks first: in Run mode,
			// a challenge mode attempt or a fullgame run.
			actions.m_run_going = []( void* context ) {
				const auto& client = *static_cast< const Client* >( context );
				return client.m_mode == run_mode_t::run && client.timer_running( );
			};
			// the Session settings panel holds the in-play tools and the trigger editor.
			actions.m_session_settings = member_callback< &Client::m_session_panel, &settings::SessionPanel::open >;
			// a click on the menu beside the panel acts there and closes the panel.
			actions.m_clicked = member_callback< &Client::m_session_panel, &settings::SessionPanel::clicked_outside >;
			// a session started from the Practice screen picks its next
			// chamber there, at the one the player is in; not an online
			// coop one, which leaving would end for the partner too.
			actions.m_practice_session = []( void* context ) {
				const auto&         client = *static_cast< const Client* >( context );
				const game_state_t& state  = client.m_game_state;
				return client.m_cm_finish.chamber_list( ) == cm::chamber_list_t::practice &&
				       client.m_mode == run_mode_t::practice &&
				       ( state.m_coop_role == coop_role_t::none || state.m_splitscreen );
			};
			actions.m_back_to_practice = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				char  map[ max_map_name ];
				copy_text( map, client.m_game_state.m_map );
				return client.leave_map( ) && client.m_practice.open_after_leaving( map );
			};
			// Select chamber's panel is the CM browser's, with its actions.
			pause::PauseScreen::sources_t sources{ };
			sources.m_ui              = &client.m_ui;
			sources.m_events          = &client.m_events;
			sources.m_state           = &client.m_game_state;
			sources.m_actions         = actions;
			sources.m_store           = &client.m_store;
			sources.m_config          = &client.m_config;
			sources.m_attempts        = &client.m_attempts;
			sources.m_chamber_actions = client.m_cm.actions( );
			sources.m_invite_card     = &client.m_coop_lobby.invite_card( );
			// the Session settings panel over the menu, which holds the
			// trigger editor too.
			if( client.feature_available( feature_t::settings_screen ) ) {
				settings::SessionPanel::sources_t panel{ &client.m_ui, &client.m_events, &client.m_settings, &client };
				panel.m_edit_triggers  = member_callback< &Client::open_trigger_editor >;
				panel.m_edit_viewsnaps = member_callback< &Client::open_viewsnap_editor >;
				panel.m_active         = []( void* context ) {
                    return static_cast< const Client* >( context )->m_pause.showing( );
				};
				panel.m_run_mode = []( void* context ) {
					return static_cast< const Client* >( context )->m_mode == run_mode_t::run;
				};
				panel.m_practice = []( void* context ) {
					static_cast< Client* >( context )->m_pause.switch_mode( run_mode_t::practice, false );
				};
				// where the sections apply: coop, a coop chamber a
				// recorded partner can play, and hosting an online coop game.
				panel.m_where = []( void* context, settings::session_where_t& where ) {
					const game_state_t& state = static_cast< const Client* >( context )->m_game_state;
					const cm_map_t*     map   = find_cm_map( state.m_map );
					where.m_coop              = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;
					where.m_coop_chamber      = map && map->m_mode == cm_mode_t::coop;
					where.m_hosting           = state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
					copy_text( where.m_map, state.m_map );
				};
				if( !client.m_session_panel.install( panel ) || !client.add_tool_rows( ) )
					return false;
				client.practice_headings( );
			}
			if( !client.m_pause.install( sources ) )
				return false;

			PauseTakeover::sources_t takeover{ };
			takeover.m_events  = &client.m_events;
			takeover.m_context = &client;
			// the game's UI is up and paused; the client's menu opens only in a
			// running map. a load activates the game's UI as it starts, before
			// the frame's state says it loads: the stock menu stays closed
			// as before, and the client's doesn't open either, since the
			// loading screen fades in over a still of the game.
			takeover.m_open = []( void* context ) {
				auto&               client = *static_cast< Client* >( context );
				const game_state_t& state  = client.m_game_state;
				if( !client.feature_active( feature_t::pause_menu ) || !state.m_map[ 0 ] || state.m_loading )
					return false;
				return client.m_load_hooks.loading( ) || client.m_pause.open( );
			};
			// the run-finished panel paused the game the stock way: it stays the only thing over it.
			// so does the pre-run check holding a restart.
			// so does the console that paused the game the stock console's way, a
			// delayed activation included.
			takeover.m_keep_closed = []( void* context ) {
				const auto& client = *static_cast< const Client* >( context );
				return client.m_cm_finish.holding( ) || client.m_preflight.holding_game( ) ||
				       client.m_console_takeover.activating( ) || client.m_console.holding_pause( );
			};
			// found out on the game thread: the row goes off, and p2sr_status says why.
			takeover.m_failed = &row_failed< feature_t::pause_menu >;
			return client.m_pause_takeover.install( takeover );
		} );
	}

	// the pre-run check: any run badge opens it, over the menus or
	// the pause menu, and it comes up by itself before a Run-mode start
	// with problems (play_chamber, request_restart and the Fullgame
	// screen's starts). it reads what the badge reads, plus what waits for the
	// next start, and fixes through the client: the mode, the game's
	// settings as the console sets them, the feature rows, the Video page's
	// options, the mods' switches and the modpacks.
	void Client::install_preflight( ) {
		std::error_code error;
		if( !m_render.installed( ) )
			return;
		if( !std::filesystem::is_regular_file(
		        std::filesystem::u8path( m_ui_folder ) / preflight::PreflightScreen::document, error ) ) {
			m_errors.emplace_back( std::string{ "the pre-run check is unavailable: ui/" } +
			                       preflight::PreflightScreen::document + " is missing" );
			return;
		}

		preflight::preflight_actions_t actions{ };
		actions.m_context = this;
		actions.m_read    = []( void* context, preflight::setup_t& setup ) {
            const auto& client = *static_cast< const Client* >( context );
            setup.m_badge      = client.m_run_mode.badge( );
            setup.m_mode       = client.m_mode;
            setup.m_values     = client.m_features;
            setup.m_available  = client.m_available;
            bool unverified{ };
            bool switched_on{ };
            for( const mods::mod_status_t& mod : client.m_mods.status( ) ) {
                if( mod.m_loaded && mod.m_native && !mod.m_first_party ) {
                    unverified  = true;
                    switched_on = switched_on || mod.m_enabled;
                }
            }
            setup.m_mods_next_off = unverified && !switched_on;
            // the modpack Run mode doesn't allow: its switch
            // takes it out; its sounds go when the map ends.
            const std::string& unapproved = client.m_run_mode.unapproved_modpack( );
            bool               on{ };
            for( const modpacks::pack_info_t& pack : client.m_modpacks.packs( ) )
                on = on || ( pack.m_name == unapproved && pack.m_enabled );
            copy_text( setup.m_modpack, unapproved );
            setup.m_modpacks_leaving = !unapproved.empty( ) && ( !client.m_modpacks.enabled( ) || !on );
            setup.m_development_on   = client.m_run_mode.development_on( );
            // the host's client clears the session's cheat mark at a level start
            // (clear_session_cheats); a host without it leaves it to its guest.
            setup.m_session_marked = client.m_game_state.m_coop_role == coop_role_t::guest &&
                                     !client.m_coop_link.host_leads_mode( ) && client.m_match_lobby.cheat_marked( );
            for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
                setup.m_rule_values[ index ] = client.m_run_mode.rule_value( index );
                setup.m_rule_starts[ index ] = client.m_run_mode.rule_start( index );
            }
		};
		// a setting outside the rules: set as the console would.
		actions.m_set_variable = []( void* context, const char* name, float value ) {
			char command[ 64 ];
			std::snprintf( command, sizeof( command ), "%s %g", name, static_cast< double >( value ) );
			return static_cast< Client* >( context )->run_command( command );
		};
		actions.m_fix = []( void* context, preflight::fix_t fix, feature_t feature ) {
			auto& client = *static_cast< Client* >( context );
			switch( fix ) {
			case preflight::fix_t::run_mode:
				client.set_mode( run_mode_t::run );
				return client.mode( ) == run_mode_t::run;
			case preflight::fix_t::cheats:
				return client.run_command( "sv_cheats 0" );
			case preflight::fix_t::timescale:
				return client.run_command( "host_timescale 1" );
			case preflight::fix_t::feature_off:
				return client.set_feature( feature, 0 );
			case preflight::fix_t::mods_off: {
				bool off{ };
				for( const mods::mod_status_t& mod : client.m_mods.status( ) ) {
					if( mod.m_loaded && mod.m_native && !mod.m_first_party && mod.m_switch != invalid_setting )
						off = client.m_config.set_toggle( mod.m_switch, false ) || off;
				}
				return off;
			}
			case preflight::fix_t::modpacks_off: {
				bool                       off{ };
				std::vector< std::string > names;
				for( const modpacks::pack_info_t& pack : client.m_modpacks.packs( ) ) {
					if( pack.m_enabled && !modpacks::run_allowed( pack ) )
						names.push_back( pack.m_name );
				}
				for( const std::string& name : names )
					off = client.m_modpacks.set_pack_enabled( name, false ) || off;
				return off;
			}
			case preflight::fix_t::restart:
				return client.restart_game( false );
			default:
				return false;
			}
		};
		// in a map it opens over the pause menu, and goes with it; a start it
		// holds in a running map (a restart) pauses the game the
		// GameUI's way, as the run-finished panel does, with no menu over it.
		actions.m_paused = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.m_pause.showing( ) || client.m_pause_takeover.game_ui_visible( );
		};
		actions.m_menu_up = member_callback< &Client::m_pause, &pause::PauseScreen::showing >;
		actions.m_pause   = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            return client.m_pause_takeover.hooked( ) && client.run_command( "gameui_activate" );
		};
		actions.m_resume = member_callback< &Client::resume_game >;
		preflight::PreflightScreen::sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_events  = &m_events;
		sources.m_state   = &m_game_state;
		sources.m_actions = actions;
		if( !m_preflight.install( sources ) ) {
			require( false, "the pre-run check couldn't start: the UI refused its document or data" );
			return;
		}

		g_badge_click = { member_callback< &Client::m_preflight, &preflight::PreflightScreen::open >, this,
		                  member_callback< &Client::restart_game > };
	}

	// the coop lobby: the CM browser's coop Play and Practice and a
	// friend's session joined from the Steam overlay open it. it drives
	// the game's own match session through frontend/match_lobby.h; on an
	// OS without its values, or when the game's interfaces aren't found,
	// the row stays unavailable and the stock coop flow stays.
	void Client::install_coop_lobby( ) {
		if( !MatchLobby::supported( ) )
			return;

		require_ui( feature_t::coop_lobby, coop_lobby::CoopLobbyScreen::document, []( Client& client ) {
			coop_lobby::coop_lobby_actions_t actions{ };
			actions.m_context = &client;
			actions.m_state   = []( void* context ) -> const lobby_state_t* {
                const MatchLobby& match = static_cast< Client* >( context )->m_match_lobby;
                return match.connected( ) ? &match.state( ) : nullptr;
			};
			actions.m_host           = member_callback< &Client::m_match_lobby, &MatchLobby::host >;
			actions.m_start          = member_callback< &Client::m_match_lobby, &MatchLobby::start >;
			actions.m_leave          = member_callback< &Client::m_match_lobby, &MatchLobby::leave >;
			actions.m_join           = member_callback< &Client::m_match_lobby, &MatchLobby::join >;
			actions.m_invite_overlay = member_callback< &Client::m_match_lobby, &MatchLobby::invite_overlay >;
			actions.m_invite         = member_callback< &Client::m_match_lobby, &MatchLobby::invite >;
			actions.m_friends        = member_callback< &Client::m_match_lobby, &MatchLobby::friends >;
			actions.m_invites        = member_callback< &Client::m_match_lobby, &MatchLobby::invites >;
			actions.m_avatar         = member_callback< &Client::m_match_lobby, &MatchLobby::avatar >;
			actions.m_set_mode       = member_callback< &Client::set_mode >;
			// the progress reset: the game's own commands, the menu,
			// and the coop link to a partner on the client.
			actions.m_command    = member_callback< &Client::run_command >;
			actions.m_leave_map  = member_callback< &Client::leave_map >;
			actions.m_set_global = member_callback< &Client::m_engine, &EngineBridge::set_server_global >;
			actions.m_partner    = member_callback< &Client::m_engine, &EngineBridge::coop_partner >;
			actions.m_progress   = &Client::coop_progress;
			if( client.feature_available( feature_t::coop_link ) ) {
				actions.m_send_reset      = member_callback< &Client::m_coop_link, &coop::Link::send_reset >;
				actions.m_reset_confirmed = member_callback< &Client::m_coop_link, &coop::Link::reset_confirmed >;
				client.m_coop_link.set_reset_listener(
				    member_callback< &Client::m_coop_lobby, &coop_lobby::CoopLobbyScreen::reset_by_host >, &client );
			}
			if( !client.m_coop_lobby.install(
			        { &client.m_ui, &client.m_events, &client.m_game_state, actions, &client.m_config } ) )
				return false;

			MatchLobby::sources_t sources{ };
			sources.m_events  = &client.m_events;
			sources.m_context = &client;
			sources.m_changed = member_callback< &Client::m_coop_lobby, &coop_lobby::CoopLobbyScreen::changed >;
			// found out on the game thread: the row goes off, and p2sr_status says why.
			sources.m_failed  = &row_failed< feature_t::coop_lobby >;
			sources.m_command = member_callback< &Client::run_command >;
			// a partner gone takes the player back to the lobby; a
			// host swap moves both players itself.
			sources.m_disconnected = []( void* context, disconnect_reason_t reason, const lobby_state_t& before ) {
				auto& client = *static_cast< Client* >( context );
				client.m_coop_lobby.disconnected( reason, before,
				                                  client.m_host_swap.phase( ) != coop::swap_phase_t::idle );
			};
			if( !client.m_match_lobby.install( sources ) )
				return false;

			client.install_host_swap( );
			return true;
		} );
	}

	// the coop host swap (coop/host_swap.h): both players on the
	// client agree in the pause menu, then each takes the stock path. the
	// guest leaves its session and creates one from the menu, inviting the
	// host; the host closes its session and accepts that invite. it talks
	// over the coop link and acts through the match lobby: without the
	// link it isn't offered.
	void Client::install_host_swap( ) {
		if( !feature_available( feature_t::coop_link ) )
			return;

		coop::swap_actions_t actions{ };
		actions.m_context  = this;
		actions.m_send     = member_callback< &Client::m_coop_link, &coop::Link::send_swap >;
		actions.m_post     = member_callback< &Client::m_coop_link, &coop::Link::post_swap >;
		actions.m_read     = member_callback< &Client::m_coop_link, &coop::Link::partner_swap >;
		actions.m_steam_id = []( void* context ) {
			const EngineBridge& engine = static_cast< Client* >( context )->m_engine;
			const std::uint64_t id     = engine.steam_account_id( );
			return id ? id : engine.local_steam_id( );
		};
		// a host's fullgame run ends as a reset; a CM attempt ends with its level.
		actions.m_end_run    = []( void* context ) { static_cast< Client* >( context )->m_fullgame.reset_run( ); };
		actions.m_leave      = member_callback< &Client::m_match_lobby, &MatchLobby::leave >;
		actions.m_disconnect = member_callback< &Client::leave_map >;
		actions.m_host       = member_callback< &Client::m_match_lobby, &MatchLobby::host >;
		actions.m_invite     = member_callback< &Client::m_match_lobby, &MatchLobby::invite >;
		actions.m_join       = member_callback< &Client::m_match_lobby, &MatchLobby::join >;
		actions.m_invites    = member_callback< &Client::m_match_lobby, &MatchLobby::invites >;
		actions.m_notice     = []( void* context, const char* text ) {
            static_cast< Client* >( context )->m_ui.toast( text );
		};
		// the new session's lobby opens, where the new host starts the map.
		actions.m_hosting = []( void* context ) { static_cast< Client* >( context )->m_coop_lobby.open( ); };
		m_host_swap.set_actions( actions );
		m_coop_link.set_swap_listener( member_callback< &Client::m_host_swap, &coop::HostSwap::receive >, this );
		require( m_events.add_listener< frame_event_t >( &host_swap_frame, this ),
		         "the coop host swap isn't offered: no room for its frame listener" );
	}

	// what the swap sees of the game each frame: a few fields, no allocation.
	void Client::host_swap_frame( void* context, const frame_event_t& event ) {
		auto&               client = *static_cast< Client* >( context );
		const game_state_t& state  = *event.m_state;
		const MatchLobby&   match  = client.m_match_lobby;
		coop::swap_frame_t  frame{ };
		frame.m_role            = state.m_coop_role;
		frame.m_partner         = client.m_engine.coop_partner( );
		frame.m_protocol        = client.m_engine.coop_partner_protocol( );
		frame.m_linked          = client.feature_active( feature_t::coop_link );
		frame.m_partner_present = state.m_coop_role == coop_role_t::host && state.m_partner.m_known;
		frame.m_at_menu         = !state.m_map[ 0 ] && !state.m_loading;
		frame.m_map             = state.m_map;
		frame.m_lobby           = match.connected( ) ? &match.state( ) : nullptr;
		frame.m_frame_time      = event.m_frame_time;
		client.m_host_swap.frame( frame );
	}

	// the client's console: the game's console output, captured
	// by the engine bridge, and the game's console underneath. the
	// console key opens it through the UI's shortcut listener over every
	// screen; the takeover sends showconsole, toggleconsole and -console
	// to it, so the game's panel never shows. without the capture it
	// doesn't open and the game's own console stays (p2sr_status says why).
	void Client::install_console( ) {
		require_ui( feature_t::console, console::Console::document, []( Client& client ) {
			console::console_sources_t sources{ };
			sources.m_ui       = &client.m_ui;
			sources.m_events   = &client.m_events;
			sources.m_config   = &client.m_config;
			sources.m_context  = &client;
			sources.m_log      = member_callback< &Client::m_engine, &EngineBridge::console_log >;
			sources.m_commands = member_callback< &Client::m_engine, &EngineBridge::visit_console_commands >;
			// the game's own argument completion, map names for map say.
			sources.m_arguments = member_callback< &Client::m_engine, &EngineBridge::visit_command_arguments >;
			sources.m_apply     = []( void* context, const char* line ) {
                static_cast< Client* >( context )->run_command( line );
			};
			sources.m_value   = member_callback< &Client::m_engine, &EngineBridge::console_variable >;
			sources.m_binding = member_callback< &Client::m_engine, &EngineBridge::key_binding >;
			// echoed the way the game's console echoes what is typed.
			sources.m_run = []( void* context, const char* line ) {
				console_print( "] %s\n", line );
				static_cast< Client* >( context )->run_command( line );
			};
			// it pauses a level as the stock console does: the stock
			// ShowConsole's own GameUI activation, with no menu over it, and
			// gameui_hide (the stock resume) when it closes.
			sources.m_pause = []( void* context ) {
				auto&               client = *static_cast< Client* >( context );
				const game_state_t& state  = client.m_game_state;
				return state.m_map[ 0 ] && !state.m_loading && !client.m_pause_takeover.game_ui_visible( ) &&
				       client.m_console_takeover.pause_game( );
			};
			// HideGameUI at once, as the stock panel's own close runs
			// gameui_hide at once; queued only without the slot.
			sources.m_resume = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				if( client.m_pause_takeover.game_ui_visible( ) && !client.m_pause.showing( ) &&
				    !client.m_console_takeover.resume_game( ) )
					client.resume_game( );
			};
			// in a running level with no screen up, the console key's own
			// bind opens the console through the takeover, as the stock key
			// opens the stock console.
			sources.m_key_to_game = []( void* context ) {
				auto&               client = *static_cast< Client* >( context );
				const game_state_t& state  = client.m_game_state;
				return state.m_map[ 0 ] && !state.m_loading && client.feature_active( feature_t::console ) &&
				       client.m_console_takeover.hooked( ) && !UiBackend::instance( ).wants_input( ) &&
				       !client.m_pause_takeover.game_ui_visible( );
			};
			sources.m_history_path = client.m_user_data + "/console_history.txt";
			if( !client.m_console.install( sources ) )
				return false;

			UiBackend::instance( ).set_shortcut_listener( &console::Console::on_shortcut, &client.m_console );
			if( !ConsoleTakeover::supported( ) ) {
				client.m_errors.emplace_back( "console: the game's console panel can't be hidden on this OS yet; the "
				                              "console key opens the client's console" );
				return true;
			}

			ConsoleTakeover::sources_t takeover{ };
			takeover.m_events  = &client.m_events;
			takeover.m_context = &client;
			takeover.m_open    = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                return client.feature_active( feature_t::console ) && client.m_console.open( );
			};
			// the client's console still opens with its key; only a scripted
			// showconsole may show the game's panel then.
			takeover.m_failed = []( void* context, const char* why ) {
				static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "console: " } + why );
			};
			// toggleconsole closes a console that paused, as it closes the
			// stock panel: HideConsole, then its own HideGameUI.
			takeover.m_holding = []( void* context ) {
				return static_cast< Client* >( context )->m_console.holding_pause( );
			};
			takeover.m_hide = []( void* context ) { static_cast< Client* >( context )->m_console.close_for_game( ); };
			return client.m_console_takeover.install( takeover );
		} );
	}

	// the client's chat: its own feed on the HUD and its own chat box,
	// in place of the game's. the takeover hands it every line the game's
	// chat HUD prints and the say and say_team binds. its feed is a HUD
	// element, so with the HUD row off the game's own chat stays. where the
	// takeover can't hook (its vtable or slots not found) the chat
	// never starts, its feature stays unavailable and the game's chat stays, as
	// with the pause menu; p2sr_status says why.
	void Client::install_chat( ) {
		if( !ChatTakeover::supported( ) )
			return;

		require_ui( feature_t::chat_takeover, chat::Chat::document, []( Client& client ) {
			chat::chat_sources_t sources{ };
			sources.m_ui      = &client.m_ui;
			sources.m_events  = &client.m_events;
			sources.m_config  = &client.m_config;
			sources.m_context = &client;
			sources.m_run     = []( void* context, const char* line ) {
                static_cast< Client* >( context )->run_command( line );
			};
			sources.m_filter_flags = []( void* context ) {
				const char*  value = static_cast< Client* >( context )->m_engine.console_variable( "cl_chatfilters" );
				std::int32_t flags{ };
				return value && parse_whole( value, flags ) ? flags : chat::default_filter_flags;
			};
			sources.m_hud = []( void* context ) {
				return static_cast< Client* >( context )->feature_active( feature_t::hud );
			};
			if( !client.m_chat.install( sources ) )
				return false;

			ChatTakeover::sources_t takeover{ };
			takeover.m_events  = &client.m_events;
			takeover.m_context = &client;
			takeover.m_line    = []( void* context, std::int32_t player, std::int32_t filter, const char* text,
                                  const void* source ) {
                auto& client = *static_cast< Client* >( context );
                return client.m_chat.receive( player, filter, text, source );
			};
			takeover.m_open = []( void* context, bool team ) {
				auto& client = *static_cast< Client* >( context );
				return client.m_chat.open( team );
			};
			takeover.m_failed = []( void* context, const char* why ) {
				static_cast< Client* >( context )->feature_failed( feature_t::chat_takeover, why );
			};
			return client.m_chat_takeover.install( takeover );
		} );
	}

	bool Client::resume_game( ) {
		return run_command( "gameui_hide" );
	}

	bool Client::leave_map( ) {
		// by choice: the main menu after it, not the coop lobby.
		m_coop_lobby.note_left( );
		return run_command( "disconnect" );
	}

	bool Client::quit_game( ) {
		// the settings go first, should the game end before the shutdown runs.
		m_config.save( );
		return run_command( "quit" );
	}

	bool Client::timer_running( ) const noexcept {
		return m_timer.state( ) == timer::timer_state_t::running ||
		       m_fullgame.state( ) == timer::timer_state_t::running;
	}

	bool Client::open_hud_editor( ) {
		if( m_hud_editor.showing( ) )
			return true;
		if( !feature_available( feature_t::hud ) )
			return false;

		// the main menu stays open for itself (its frame check would open it
		// again at once), so only its document closes; the pause menu and
		// Settings close the usual way and open again the usual way.
		m_hud_editor_return = 0;
		if( m_ui.showing( menu::MenuScreen::screen_id ) ) {
			m_hud_editor_return |= 1u;
			m_ui.close( menu::MenuScreen::screen_id );
		}
		if( m_pause.showing( ) ) {
			m_hud_editor_return |= 2u;
			m_pause.close( );
		}
		if( m_ui.showing( settings::SettingsScreen::screen_id ) ) {
			m_hud_editor_return |= 4u;
			m_settings.close( );
		}

		const auto back = []( void* context, bool ) {
			auto& client = *static_cast< Client* >( context );
			// the menu only while the game is still at it; the pause menu
			// closes itself at its next frame if the game was resumed meanwhile.
			if( ( client.m_hud_editor_return & 1u ) && client.m_game_state.m_map[ 0 ] == '\0' )
				client.m_ui.open( menu::MenuScreen::screen_id );
			if( client.m_hud_editor_return & 2u )
				client.m_pause.open( );
			if( client.m_hud_editor_return & 4u )
				client.m_settings.open( );
			client.m_hud_editor_return = 0;
		};
		if( m_hud_editor.open( back, this ) )
			return true;

		back( this, false );
		return false;
	}

}
