#include "client.h"

#include "callback.h"
#include "clock.h"
#include "console.h"
#include "core_start.h"
#include "store_schema.h"
#include "text.h"
#include "ui_backend.h"
#include "user_data.h"
#include "os.h"
#include "vulkan_layer.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace p2sr {

	Client g_client;

	namespace {
		// where the player is, for the Settings rows' values by place:
		// the map that loaded or started (none at the menu), the
		// game state, and the mode. who plays which colour is known once
		// the level started; until then either may.
		settings::play_t play_of( const game_state_t& state, const char* map, bool started, run_mode_t mode ) noexcept {
			settings::play_t play{ };
			play.m_in_level = map && map[ 0 ];
			play.m_coop     = play.m_in_level && ( cm::coop_map( map ) || state.m_coop_role != coop_role_t::none );
			play.m_blue     = !started || state.m_coop_role == coop_role_t::host;
			play.m_orange   = !started || state.m_coop_role == coop_role_t::guest || state.m_splitscreen;
			play.m_challenge_mode = state.m_challenge_mode;
			play.m_practice       = mode == run_mode_t::practice;
			return play;
		}

		// the rows' values by place follow the player's place and map;
		// the rows that affect gameplay only where the rules let a
		// place act.
		// A demo records each value by place that starts or stops holding,
		// with what made it: trigger.
		void stamp_places( const settings::FeatureSettings& rows, const Config& config,
		                   const std::vector< settings::FeatureSettings::place_change_t >& changes,
		                   demos::DemoStamps& stamps, const std::string& trigger ) {
			for( const auto& change : changes )
				stamps.place_changed( Client::place_stamp( config, rows, change.m_setting, change.m_place, trigger ) );
		}

		void follow_play( settings::FeatureSettings& rows, const Config& config, const game_state_t& state,
		                  const char* map, bool started, run_mode_t mode, demos::DemoStamps& stamps,
		                  const std::string& trigger ) {
			const settings::play_t play = play_of( state, map, started, mode );
			stamp_places( rows, config,
			              rows.set_context( settings::possible_conditions( play ), map,
			                                settings::gameplay_conditions_free( play ) ),
			              stamps, trigger );
		}

		// the commands of one kind a setting has on keys now: one at most,
		// or for a number's binds one a pair. names gets their keys.
		std::vector< std::string > row_binds( const EngineBridge& engine, settings::bind_kind_t kind,
		                                      const char* setting, std::string* names = nullptr ) {
			std::vector< std::string > commands;
			for( std::int32_t code = 1; code < static_cast< std::int32_t >( game_options::bind_code_count ); ++code ) {
				for( const std::string& part : settings::bind_parts( engine.key_binding( code ) ) ) {
					settings::bind_kind_t  found{ };
					settings::value_pair_t pair{ };
					std::string            name;
					if( !settings::parse_setting_bind( part.c_str( ), found, name ) || found != kind )
						continue;
					if( settings::number_bind( kind )
					        ? !settings::parse_value_pair( name, pair ) || pair.m_name != setting
					        : name != setting )
						continue;

					const std::string command = settings::setting_bind( kind, name.c_str( ) );
					if( std::find( commands.begin( ), commands.end( ), command ) == commands.end( ) )
						commands.push_back( command );
					if( names ) {
						const char* key = settings::key_display_name( code );
						*names += names->empty( ) ? "" : ", ";
						*names += key ? key : "?";
					}
				}
			}

			return commands;
		}
	}

	Client::~Client( ) {
		shutdown( );
	}

	bool Client::startup( const startup_t& startup ) {
		if( m_started )
			return true;

		// every file the client writes lives in the user data folder; without
		// one there is nowhere safe to keep anything.
		if( !startup.m_user_data || !startup.m_user_data[ 0 ] )
			return false;

		m_user_data = startup.m_user_data;
		m_safe_mode = startup.m_safe_mode;
		m_test_mode = startup.m_test_mode;
		m_errors.clear( );
		m_available.fill( false );
		m_start_map[ 0 ] = '\0';
		// every start is in run mode: practice is chosen again each session.
		m_mode = run_mode_t::run;

		// the folder may not exist on first start. if it can't be made, the
		// config and store below fail and say so in p2sr_status.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data ), error );

		// the logs folder, made here first for every log the client writes.
		// DXVK writes its log next to the game executable unless told
		// otherwise; it reads this when the renderer loads, after start-up.
		const std::string logs = m_user_data + "/logs";
		std::filesystem::create_directories( std::filesystem::u8path( logs ), error );
		os::set_environment_default( "DXVK_LOG_PATH", logs );

		install_features( );
		apply_enabled_state( );
		m_started = true;
		return true;
	}

	void Client::follow_console_details( void* client, setting_id_t setting ) {
		const Client& self = *static_cast< const Client* >( client );
		if( setting == self.m_console_details )
			set_console_details( self.m_config.toggle( setting ) );
	}

	void Client::follow_placed_option( void* client, setting_id_t setting ) {
		auto& self = *static_cast< Client* >( client );
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = self.m_remembered[ index ];
			if( option.setting( ) != setting || setting == invalid_setting )
				continue;

			// the player's own change: the page's row set the option already.
			const bool placed = self.m_config.overridden( setting );
			if( !placed && !self.m_placed_options[ index ] )
				return;

			// nothing kept yet (a first start): the option's value now is the
			// player's, to come back to.
			const game_options::remembered_cvar_t& range = *game_options::kept_options[ index ].m_option;
			float                                  live{ };
			if( placed && !self.m_placed_options[ index ] && self.m_config.saved( setting ) == 0.0 &&
			    self.variable_value( range.m_cvar, live ) && live >= range.m_minimum && live <= range.m_maximum )
				self.m_config.set_decimal( setting, live );

			// the place's value while it holds, the player's once it doesn't,
			// once a load is over.
			self.m_placed_options[ index ] = placed;
			self.m_placed_pending[ index ] = true;
			self.m_placed_frames           = 0;
			self.m_placed_waited           = 0;
			self.m_events.add_listener< frame_event_t >( &placed_options_frame, &self );
			return;
		}
	}

	void Client::save_settings_frame( void* client, const frame_event_t& event ) {
		auto& self = *static_cast< Client* >( client );
		self.m_save_wait += event.m_frame_time;
		if( self.m_save_wait < save_interval )
			return;

		self.m_save_wait = 0.0f;
		self.m_config.save( );
	}

	void Client::placed_options_frame( void* client, const frame_event_t& event ) {
		// after the load, and after load_uncap gave the cap back: until then
		// fps_max reads 0, and its command would run after one queued here.
		// A player's own 0 waits only so long.
		auto&      self   = *static_cast< Client* >( client );
		float      cap    = 0.0f;
		const bool lifted = self.variable_value( "fps_max", cap ) && cap == 0.0f &&
		                    ++self.m_placed_waited < placed_wait_frames;
		if( event.m_state->m_loading || lifted ) {
			self.m_placed_frames = 0;
			return;
		}
		if( ++self.m_placed_frames < placed_settle_frames )
			return;

		self.m_placed_waited = 0;

		self.m_events.remove_listener< frame_event_t >( &placed_options_frame, &self );
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			char line[ 48 ]{ };
			if( std::exchange( self.m_placed_pending[ index ], false ) &&
			    self.m_remembered[ index ].restore_command( line, sizeof( line ) ) )
				self.run_command( line );
		}
	}

	// every feature validates its own signatures and stays off on failure; a
	// failure is listed under p2sr_status issues. a feature member installs
	// with require( feature_t::x, m_x.install( ... ), "reason" ), in its
	// area's install_x( ) (client_*.cpp); the order of the areas below is the
	// order features need each other in, and the order their listeners run.
	void Client::install_features( ) {
		// settings and history come first: features read their settings and
		// write attempts while they install.
		require( m_config.load( m_user_data.c_str( ) ), "config file unreadable; using defaults" );
		// a line the files couldn't read was skipped; the others loaded.
		for( std::size_t index = 0; index < m_config.skipped_count( ); ++index ) {
			early_log( "[p2sr] settings: skipped %s", m_config.skipped( index ) );
			m_errors.emplace_back( std::string{ "settings: skipped " } + m_config.skipped( index ) );
		}
		m_save_wait = 0.0f;
		require( m_events.add_listener< frame_event_t >( &save_settings_frame, this ),
		         "settings are saved only at map loads and shutdown: no room for their frame listener" );
		// the client's own detail lines in the console, before any
		// feature prints one.
		m_console_details = m_config.add( console::details_setting_info( ) );
		set_console_details( m_config.toggle( m_console_details ) );
		require( m_console_details != invalid_setting && m_config.add_listener( &follow_console_details, this ),
		         "Show client details couldn't be added: the client's detail lines stay out of the console" );
		// cl_fov, cl_viewmodelfov and fps_max aren't archived by the game; the
		// client keeps them.
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			const game_options::remembered_cvar_t& option = *game_options::kept_options[ index ].m_option;
			require( m_remembered[ index ].install( m_config, option ),
			         ( std::string{ option.m_cvar } + " won't be kept across restarts: its setting couldn't be added" )
			             .c_str( ) );
		}
		require( m_config.add_listener( &follow_placed_option, this ),
		         "the FPS cap and the other kept options won't change by place: no room for their listener" );
		// slow walk, fullbright and their values: rows of the game's
		// Controls and Video pages, before the feature rows so Movement
		// lists them first. nothing is sent to the game before its first frame.
		game_options::cvar_sources_t cvar_sources{ };
		cvar_sources.m_context = this;
		cvar_sources.m_read    = member_callback< &Client::variable_value >;
		cvar_sources.m_command = member_callback< &Client::run_command >;
		require( m_cvar_rows.install( m_config, cvar_sources ),
		         "slow walk and fullbright: the config refused a row's setting" );
		// the feature rows' saved values, before anything reads them; the
		// settings screen shows each row with why it can't be used.
		settings::FeatureSettings::sources_t feature_sources{ };
		feature_sources.m_context = this;
		feature_sources.m_apply   = []( void* context, feature_t which, int value, bool chosen ) {
            auto& client = *static_cast< Client* >( context );
            // these rows are what this run loaded; their setting waits for the next start.
            if( settings::start_only( which ) && client.m_started )
                return;
            // the row's effective value: a condition or a hold bind
            // may stand in for the player's, and Run mode applies after it.
            client.m_features[ static_cast< std::size_t >( which ) ] = value;
            // a performance row set by hand ends what switching them all off remembered.
            if( chosen && performance_row( static_cast< std::size_t >( which ) ) )
                client.m_fixes.forget_saved_performance( );
            // during start-up, startup( ) applies them all at the end.
            if( client.m_started )
                client.apply_enabled_state( );
		};
		feature_sources.m_available = member_callback< &Client::feature_available >;
		feature_sources.m_reason    = []( void* context, feature_t which ) {
            return settings::feature_reason( which, static_cast< const Client* >( context )->m_errors );
		};
		// savestates in a start without instant savestates.
		feature_sources.m_need = []( void* context, feature_t which ) -> const char* {
			const Client& client = *static_cast< const Client* >( context );
			if( which != feature_t::savestates || !client.savestates_need( ) )
				return nullptr;
			return client.can_restart( ) ? "Needs instant savestates: restart with them from the button on this heading"
			                             : "Needs instant savestates, which only Practice mode's restart brings";
		};
		feature_sources.m_mode = member_callback< &Client::mode >;
		// the funnel row in Run mode: a challenge mode run may switch it, and
		// so may the menu, where it waits for the map; a fullgame run can't.
		feature_sources.m_run_allowed = []( void* context, feature_t which ) {
			const game_state_t& state = static_cast< const Client* >( context )->m_game_state;
			return which == feature_t::funnel_into_portals &&
			       ( !state.m_map[ 0 ] || game_options::funnel_run_allowed( state.m_challenge_mode ) );
		};
		feature_sources.m_locked = []( void* context, const char* setting ) -> const char* {
			const bool challenge = static_cast< const Client* >( context )->m_game_state.m_challenge_mode;
			return !challenge && std::strcmp( setting, recorded_partner::row_setting ) == 0
			           ? recorded_partner::needs_challenge_mode
			           : nullptr;
		};
		feature_sources.m_set_performance = []( void* context, bool on ) {
			auto& client = *static_cast< Client* >( context );
			if( client.m_fixes.installed( ) )
				client.m_fixes.set_performance( on );
		};
		// the Session settings panel's rows keep their values in this, never saved.
		m_feature_settings.use_session( &m_session_rows );
		// the Coop rows last one coop session: they go back to their defaults
		// when the client joins or leaves one, never at a level change.
		require( m_events.add_listener< frame_event_t >(
		             []( void* context, const frame_event_t& event ) {
			             static_cast< Client* >( context )->m_session_rows.coop( event.m_state->m_coop_role !=
			                                                                     coop_role_t::none );
		             },
		             this ),
		         "the Coop session rows outlast their session: no room for their frame listener" );
		m_settings.set_session( &m_session_rows );
		require( m_feature_settings.install( m_config, feature_sources ),
		         "feature settings: the config refused a feature row's setting" );
		install_latency_rows( );
		// the funnel row works wherever the rows do (the cvar is the game's).
		m_available[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ] = true;
		m_settings.set_row_state( &settings::FeatureSettings::row_state, &m_feature_settings );
		m_settings.set_heading_state( &settings::FeatureSettings::heading_state, &m_feature_settings );
		// each row's menu: its values by place, edited in the
		// place editor, and a bind that opens the Controls page for its key.
		settings::RowMenu::source_t row_menu{ };
		row_menu.m_context = this;
		row_menu.m_offers  = member_callback< &Client::m_feature_settings, &settings::FeatureSettings::offers >;
		row_menu.m_place = []( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			const auto& client = *static_cast< const Client* >( context );
			return settings::place_item( client.m_feature_settings.places( setting ), *client.m_config.info( setting ),
			                             index, label, size );
		};
		row_menu.m_edit_place = []( void* context, setting_id_t setting, std::int32_t index ) {
			static_cast< Client* >( context )->m_settings.places( ).open( setting, index );
		};
		settings::PlaceEditor::source_t places{ };
		places.m_context    = this;
		places.m_places     = member_callback< &Client::m_feature_settings, &settings::FeatureSettings::places >;
		places.m_set_places = member_callback< &Client::m_feature_settings, &settings::FeatureSettings::set_places >;
		m_settings.places( ).set_source( places );
		row_menu.m_bind = []( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto&                 client = *static_cast< Client* >( context );
			const setting_info_t* info   = client.m_config.info( setting );
			if( settings::number_bind( kind ) )
				client.m_settings.edit_values( setting, kind );
			else if( info )
				client.m_game_options.capture_setting_bind( settings::setting_bind( kind, info->m_name ).c_str( ) );
		};
		// the row's menu can remove a bind it made, instead of
		// sending the player to the Controls page for it.
		row_menu.m_bound = []( void* context, setting_id_t setting, settings::bind_kind_t kind, char* keys,
		                       std::size_t size ) {
			auto&                 client = *static_cast< Client* >( context );
			const setting_info_t* info   = client.m_config.info( setting );
			if( !info )
				return false;

			std::string names;
			row_binds( client.m_engine, kind, info->m_name, &names );
			if( names.empty( ) )
				return false;

			copy_text( keys, size, names );
			return true;
		};
		row_menu.m_unbind = []( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto&                 client = *static_cast< Client* >( context );
			const setting_info_t* info   = client.m_config.info( setting );
			bool                  done{ };
			for( const std::string& command :
			     info ? row_binds( client.m_engine, kind, info->m_name ) : std::vector< std::string >{ } )
				done = client.m_game_options.clear_setting_bind( command.c_str( ) ) || done;

			return done;
		};
		m_settings.set_row_menu( &settings::FeatureSettings::row_menu, &m_feature_settings, row_menu );
		// custom actions: each step goes in as the row's own control
		// does, a game action is a console command, and the action's
		// condition reads where the rows' conditions say the player is.
		custom_actions::targets_t targets{ };
		targets.m_context = this;
		targets.m_read    = []( void* context, const custom_actions::step_t& step, std::string& value ) {
            auto& client = *static_cast< Client* >( context );
            return custom_actions::read_step( client.m_config, client.m_game_options.model( ), step, value );
		};
		targets.m_write = []( void* context, const custom_actions::step_t& step, const char* value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::write_step( client.m_config, client.m_settings.model( ),
			                                   client.m_game_options.model( ), step, value );
		};
		targets.m_command = member_callback< &Client::run_command >;
		// a key remap takes keys in the input hook only while one is on.
		targets.m_remapping = []( void* context, bool active ) {
			constexpr KeyReleases::filter_fn_t take = []( void* remap_context, std::int32_t code, bool pressed ) {
				return static_cast< Client* >( remap_context )->m_custom_actions.remaps( ).event( code, pressed );
			};
			auto& client = *static_cast< Client* >( context );
			client.m_engine.key_releases( ).set_filter( active ? take : nullptr, &client );
		};
		targets.m_possible = []( void* context ) {
			return static_cast< const Client* >( context )->m_feature_settings.context( );
		};
		m_custom_actions.set_targets( targets );
		require( m_custom_actions.install( m_config, m_user_data ),
		         "custom actions: the config refused their setting" );
		m_settings.set_value_capture(
		    member_callback< &Client::m_game_options, &game_options::GameOptionsScreen::capture_setting_bind >, this );
		// the rows' values by place follow where the player is, at the events that
		// change it, never per frame; their listeners come first, so every
		// feature already acts on the row's value when its own listener runs.
		follow_play( m_feature_settings, m_config, m_game_state, "", false, m_mode, m_demo_stamps, "client start" );
		require( m_events.add_listener< map_loaded_event_t >(
		             []( void* context, const map_loaded_event_t& event ) {
			             auto& client = *static_cast< Client* >( context );
			             client.m_config.save( );
			             follow_play( client.m_feature_settings, client.m_config, client.m_game_state, event.m_map,
			                          false, client.m_mode, client.m_demo_stamps,
			                          std::string{ "map " } + event.m_map + " loaded" );
			             client.follow_funnel( );
			             // the crosshair and portal indicator keep what they have
			             // until the map unloads, in every mode, and for a
			             // whole Run mode attempt.
			             client.follow_crosshair_lock( true, true );
			             // SAR's sar_load_delay: this runs inside the
			             // engine's end of the load, so the next frame's game time
			             // takes the wait in as SAR's does (docs/re/engine_events.md).
			             // a coop session's own value: it waits only in coop,
			             // and goes back to 0 when the session ends (SessionRows::coop).
			             const int wait = client.m_features[ static_cast< std::size_t >( feature_t::load_delay ) ];
			             if( play_of( client.m_game_state, event.m_map, false, client.m_mode ).m_coop &&
			                 client.feature_active( feature_t::load_delay ) ) {
				             console_detail( "[p2sr] load delay: waiting %d ms at the end of the load\n", wait );
				             std::this_thread::sleep_for( std::chrono::milliseconds{ wait } );
			             }
		             },
		             this ) &&
		             m_events.add_listener< level_start_event_t >(
		                 []( void* context, const level_start_event_t& event ) {
			                 auto& client = *static_cast< Client* >( context );
			                 follow_play( client.m_feature_settings, client.m_config, client.m_game_state, event.m_map,
			                              true, client.m_mode, client.m_demo_stamps,
			                              std::string{ "level " } + event.m_map + " started" );
			                 client.follow_funnel( );
		                 },
		                 this ) &&
		             m_events.add_listener< level_end_event_t >(
		                 []( void* context, const level_end_event_t& ) {
			                 // a hold whose key comes up after the level is let go of here.
			                 auto& client = *static_cast< Client* >( context );
			                 client.m_feature_settings.release_holds( );
			                 // a Run mode attempt keeps its crosshair through the
			                 // transition: the section stays locked and its
			                 // rows keep the place they had.
			                 if( client.crosshair_attempt( ) )
				                 client.m_feature_settings.hold_section_places( );
			                 follow_play( client.m_feature_settings, client.m_config, client.m_game_state, "", false,
			                              client.m_mode, client.m_demo_stamps, "level ended" );
			                 client.follow_crosshair_lock( false, true );
		                 },
		                 this ) &&
		             m_events.add_listener< client_shutdown_event_t >(
		                 []( void* context, const client_shutdown_event_t& ) {
			                 // the player's own cvar values go back while the game still writes its config.
			                 static_cast< Client* >( context )->m_cvar_rows.restore( );
			                 static_cast< Client* >( context )->m_viewsnaps.shutdown( );
		                 },
		                 this ) &&
		             m_events.add_listener< mode_changed_event_t >(
		                 []( void* context, const mode_changed_event_t& ) {
			                 auto&       client = *static_cast< Client* >( context );
			                 const char* map    = client.m_game_state.m_loading ? "" : client.m_game_state.m_map;
			                 follow_play( client.m_feature_settings, client.m_config, client.m_game_state, map,
			                              map[ 0 ] != '\0', client.m_mode, client.m_demo_stamps,
			                              std::string{ "mode changed to " } + run_mode_name( client.m_mode ) );
			                 client.practice_headings( );
			                 client.follow_crosshair_lock( );
		                 },
		                 this ) &&
		             // the attempt that held the crosshair ended.
		             m_events.add_listener< timer_reset_event_t >(
		                 []( void* context, const timer_reset_event_t& ) {
			                 static_cast< Client* >( context )->follow_crosshair_lock( );
		                 },
		                 this ) &&
		             m_events.add_listener< timer_finish_event_t >(
		                 []( void* context, const timer_finish_event_t& ) {
			                 static_cast< Client* >( context )->follow_crosshair_lock( );
		                 },
		                 this ),
		         "settings rows: no room for the listeners their places follow" );
		// the bundled DXVK reads its saved row, and loads before the engine.
		install_bundled_dxvk( );
		// the Vulkan layer for NVIDIA Reflex and AMD Anti-Lag 2, likewise.
		if( this == &g_client )
			install_vulkan_layer( );
		// other server plugins are kept out from the engine's start,
		// so the hook goes in now; a test's client runs without the game.
		// without it the bridge's detection still marks a run with one.
		if( this == &g_client )
			require( m_plugin_block.install( ),
			         ( std::string{ "server plugins aren't blocked: " } +
			           ( m_plugin_block.problem( ) ? m_plugin_block.problem( ) : "the block couldn't start" ) +
			           "; one that loads makes the run unverified" )
			             .c_str( ) );
		require( m_store.open( m_user_data.c_str( ) ), "run history unavailable" );
		// one session per client start: the menu's "This session" and the
		// chambers' session attempts and best count from here.
		if( m_store.opened( ) )
			m_store.begin_session( unix_time( ) );

		// a damaged history file was moved aside and a fresh one started.
		std::string moved_to;
		if( last_store_recovery( moved_to ) )
			m_errors.emplace_back( "run history was damaged and moved to " + moved_to + "; a new one was started" );

		// the UI and the engine bridge, then what follows the game itself.
		install_engine( );
		// the challenge mode run, its triggers, ghost and coop link, and the
		// fullgame timer.
		install_run( );
		// the HUD reads the timers; Settings lists every setting added so far.
		install_hud( );
		install_menu_sounds( );
		// the boards, before the screens that ask them.
		install_boards( );
		install_menus( );
		// mods start last of the features, so they see every client setting
		// and HUD element already in place.
		install_mods( );
		// pages that join Settings' navigation, and the screens over a level.
		install_settings_pages( );
		install_pause( );
		install_coop_lobby( );
		install_console( );
		install_chat( );
		// run mode reads the mods and sends its badge to the screens above.
		install_run_mode( );
		install_preflight( );
		install_imports( );
		install_trigger_tools( );
		install_crosshair( );
		install_about_page( );
		install_preload( );
		m_feature_settings.rows_added( );
	}

	// a mod that fails is listed in p2sr_status and on the Mods page and
	// turns no client feature off; -p2sr_safe loads none. mod commands and
	// cvars wait for the engine's console.
	void Client::install_mods( ) {
		mods::mod_services_t mod_services{ };
		mod_services.m_events    = &m_events;
		mod_services.m_config    = &m_config;
		mod_services.m_store     = m_store.opened( ) ? &m_store : nullptr;
		mod_services.m_ui        = &m_ui;
		mod_services.m_state     = &m_game_state;
		mod_services.m_user_data = m_user_data.c_str( );
		mod_services.m_mode      = m_mode;
		mod_services.m_safe_mode = m_safe_mode;
		mod_services.m_hud       = feature_available( feature_t::hud ) ? &m_hud.registry( ) : nullptr;
		mod_services.m_log       = &console_print_line;
		// timer_ticks reads the timers that started.
		mod_services.m_cm_timer       = feature_available( feature_t::cm_timer ) ? &m_timer : nullptr;
		mod_services.m_fullgame_timer = feature_available( feature_t::autosplitter ) ? &m_fullgame : nullptr;
		// first-party mods (the LiveSplit bridge) ship in the client's own mods/ folder.
		static const std::string client_folder = core_folder( );
		mod_services.m_client_folder           = client_folder.c_str( );
		// mods write their demo data through the stamps (1.2).
		mod_services.m_demo_data = m_demo_stamps.installed( ) ? &m_demo_stamps : nullptr;
		require( m_mods.start( mod_services ), "mods unavailable: the loader couldn't start" );
		for( const mods::mod_status_t& mod : m_mods.status( ) ) {
			if( mods::mod_state( mod ) == mods::mod_state_t::failed ) {
				m_ui.toast( "A mod couldn't load; Settings > Mods says why", toast_t::warning );
				break;
			}
		}
	}

	std::string Client::core_folder( ) {
		const std::uintptr_t base   = os::module_containing( reinterpret_cast< const void* >( &core_folder ) );
		const std::string    folder = folder_of( base ? os::module_path( base ) : std::string{ } );

		return folder.empty( ) ? std::string{ "." } : folder;
	}

	void Client::require_ui( feature_t which, const char* document, bool ( *install )( Client& client ) ) {
		std::error_code error;
		const char*     name = feature_info( which ).m_name;
		if( !m_render.installed( ) )
			m_errors.emplace_back( std::string{ name } + " unavailable: the UI can't draw" );
		else if( !std::filesystem::is_regular_file( std::filesystem::u8path( m_ui_folder ) / document, error ) )
			m_errors.emplace_back( std::string{ name } + " unavailable: ui/" + document + " is missing" );
		else
			require( which, install( *this ),
			         ( std::string{ name } + " couldn't start: the UI refused its document or data" ).c_str( ) );
	}

	void Client::require( bool installed, const char* error ) {
		if( !installed )
			m_errors.emplace_back( error );
	}

	void Client::require( feature_t which, bool installed, const char* error ) {
		m_available[ static_cast< std::size_t >( which ) ] = installed;
		require( installed, error );
	}

	void Client::feature_failed( feature_t which, const char* why ) {
		m_available[ static_cast< std::size_t >( which ) ] = false;
		m_errors.emplace_back( std::string{ feature_info( which ).m_name } + " unavailable: " + why );
		apply_enabled_state( );
	}

	void Client::shutdown( ) {
		if( !m_started )
			return;

		// at process exit this runs after the game unloaded its modules. every
		// CommandWrap, hook and patch below then leaves that memory alone
		// (ModuleWatch), so the order here only follows what the
		// features need of each other.

		// the options the player ends the session with, before the engine goes.
		remember_options( );
		for( game_options::RememberedCvar& option : m_remembered )
			option.remove( );
		m_cvar_rows.remove( );

		// the engine bridge goes first: no game event reaches a feature
		// that is being removed. features go next, in the reverse of their
		// install order, so none of them runs against the shared services
		// below after they are gone.
		m_engine.remove( );
		m_events.remove_listeners( this );
		m_viewsnaps_page.remove( );
		m_viewsnaps_panel.remove( );
		m_custom_actions_page.remove( );
		m_custom_actions.remove( );
		m_feature_settings.remove( );
		m_config.remove_listener( &follow_console_details, this );
		m_config.remove_listener( &follow_placed_option, this );
		// the guard asks the timer and run mode, so it goes before them.
		m_leaderboard_guard.remove( );
		// the badge goes to the HUD and the menu, so it goes before them.
		m_run_mode.remove( );
		// every badge stops opening the pre-run check before it goes.
		g_badge_click = { };
		m_preflight.remove( );
		// the LiveSplit import's screen and row go before the settings and
		// the UI; a write it queued lands when the store closes.
		m_livesplit_import.remove( );
		// the trigger tools hold world shapes and a page in Settings, so they
		// go before the settings and the UI.
		m_triggers_page.remove( );
		m_trigger_tools.remove( );
		m_crosshair.remove( );
		// About sits in Settings' navigation like the pages above. the update
		// check's frame listener goes with it; its task on the leaderboard's
		// worker ends when the worker stops below.
		m_update_check.remove( );
		m_about_page.remove( );

		// mods next: they hold HUD elements in the HUD's registry, settings
		// listeners and store writes, so they unload before any feature or
		// service they use. their page goes with them.
		m_mods_screen.remove( );
		m_mods.stop( );
		// the modpacks' page asks them; their worker stops. the bridge, gone
		// above, took their VPKs out while the file system was loaded.
		m_modpacks_page.remove( );
		m_modpacks.remove( );
		// the game options pages sit in Settings' navigation like the Mods page.
		m_game_options.remove( );

		// the performance fixes hand mat_queue_mode back and take their
		// patches out; no other feature depends on them.
		m_fixes.remove( );
		// the plugin block's call goes back; the engine loads no more plugins by now.
		m_plugin_block.remove( );
		// a recording still running stops when the game disconnects; Demos
		// moves what it has and its worker finishes.
		m_demos.remove( );
		// after the demos: a recording's signature went on their worker,
		// and the mods are gone by now.
		m_demo_stamps.remove( );
		// the load hooks call the loading screen and hide_stock_menu, so
		// they come out first.
		m_load_hooks.remove( );
		m_loading.remove( );
		m_switching.remove( );
		m_hide_stock_menu.remove( );
		m_hide_cm_popup.remove( );
		m_map_from_challenge.remove( );
		// it only listens to frames; the UI it asks stays until the end.
		m_menu_cursor.remove( );
		// the takeover opens the pause menu, so its detour goes first; the
		// pause menu opens the settings screen and restarts through restart.
		m_pause_takeover.remove( );
		m_session_panel.remove( );
		m_pause.remove( );
		// the takeover opens the console, so its hooks go first; the console's
		// key reaches it through the UI backend, which stops calling it here.
		// the chat's takeover hands lines and binds to the chat, so it goes first.
		m_chat_takeover.remove( );
		m_chat.remove( );
		m_console_takeover.remove( );
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_shortcut_listener( nullptr, nullptr );
		m_console.remove( );
		// the host swap acts through the match lobby and the link, so it
		// stops hearing frames and lines first.
		m_events.remove_listener< frame_event_t >( &host_swap_frame, this );
		m_events.remove_listener< frame_event_t >( &held_keys_frame, this );
		m_events.remove_listener< frame_event_t >( &preload_frame, this );
		m_coop_link.set_swap_listener( nullptr, nullptr );
		m_coop_link.set_spawn_listener( nullptr, nullptr );
		m_coop_link.set_mode_listener( nullptr, nullptr );
		m_coop_link.set_restart_listener( nullptr, nullptr );
		m_coop_link.set_restart_answer_listener( nullptr, nullptr );
		m_coop_link.set_teleport_listener( nullptr, nullptr );
		m_coop_link.set_teleport_answer_listener( nullptr, nullptr );
		m_host_swap.set_actions( { } );
		// the match lobby tells the lobby screen of changes, so it goes first;
		// it leaves any session to the game, which ends it at its own shutdown.
		m_match_lobby.remove( );
		m_coop_lobby.remove( );
		// the menu and the HUD read the timer and the triggers split it, so
		// the timer goes last of them, before the store it records into.
		// the browser reads the session stats and the store, and the menu opens it.
		m_cm_finish.remove( );
		m_cm.remove( );
		// the browser's watch flow opens it again, and the controls run
		// engine commands, so both go with the browser.
		m_cm_watch.remove( );
		m_playback.remove( );
		m_fullgame_menu.remove( );
		m_practice.remove( );
		// the Demos screen deletes through Demos (removed above); a Delete
		// after that just fails, since it needs Demos' worker.
		m_demos_screen.remove( );
		m_menu.remove( );
		// the boards after the screens that ask them; the leaderboard's
		// worker stops before the store its cache writes into.
		m_boards.remove( );
		m_leaderboard.remove( );
		// the HUD layout editor edits the HUD's registry.
		m_hud_editor.remove( );
		// the fullgame element sits in the HUD's registry and reads the
		// fullgame timer, so it goes before both.
		m_fullgame_hud.remove( );
		m_viewsnaps.remove( );
		m_viewsnap_hud.remove( );
		m_hud.remove( );
		m_triggers.remove( );
		m_base_triggers.stop( );
		m_base_viewsnaps.stop( );
		// the session stats read the timer's attempts.
		m_attempts.remove( );
		// restart reads the timer.
		m_restart.remove( );
		m_practice_tools.remove( );
		// they hand the players' controls back before the bridge goes.
		m_test_drive.remove( );
		m_recorded_partner.remove( );
		// the partner view's setting listener goes before the config does.
		m_remote_view.remove( );
		// the ghost reads the timer, so it goes before it; its queued writes land first.
		m_ghost.remove( );
		// the coop link follows the timer; the bridge, removed first, no longer calls it.
		m_coop_link.remove( );
		// it starts the watched run, and puts sv_alternateticks back.
		m_demo_start.remove( );
		DemoPlayer::set_command_filter( nullptr, nullptr );
		m_demo_commands.remove( );
		// it hands the timer a watched demo's splits.
		m_watched_run.remove( );
		m_timer.remove( );
		// the fullgame timer records into the store too.
		m_fullgame.remove( );

		// screens and HUD elements reference feature data models.
		m_ui.close_all( );
		// what the session changed, the removed features' last values
		// included; the Config's end waits for the write.
		m_config.save( );

		// the display adjustments' passes run from the render hook, so they
		// leave it first (already out when the game's client shutdown ran).
		m_render.set_display( nullptr );
		m_render.set_frame_trace( nullptr );
		vulkan_layer( ).set_metrics( nullptr );
		vulkan_layer( ).set_window_vsync( false );
		m_render.set_present_timing( nullptr );
		m_mouse_messages.stop( );
		m_display.remove( );
		// the render hook stops drawing and shuts RmlUi down before the
		// store goes, and after every feature that owns a screen.
		m_render.remove( );
		// at process exit the backend may be gone before the client.
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_screen_lines( nullptr );

		// the store finishes its queued writes last, after every feature that
		// records attempts or demos is removed.
		m_store.close( );
		m_available.fill( false );
		m_started = false;
	}

	void Client::set_mode( run_mode_t mode ) {
		if( mode == m_mode )
			return;

		// in coop the P2SR host's mode is both players'.
		if( m_coop_link.host_leads_mode( ) ) {
			m_ui.toast( "In coop, the host picks Run or Practice mode", toast_t::info );
			return;
		}

		apply_mode( mode );
	}

	void Client::follow_host_mode( void* client, run_mode_t mode ) {
		static_cast< Client* >( client )->apply_mode( mode );
	}

	void Client::apply_mode( run_mode_t mode ) {
		if( mode == m_mode )
			return;

		const run_mode_t previous = m_mode;
		m_mode                    = mode;
		apply_enabled_state( );
		m_events.dispatch( mode_changed_event_t{ mode, previous } );
	}

	int Client::feature( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count ? m_features[ index ] : 0;
	}

	bool Client::set_feature( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count || value < 0 || value > feature_table[ index ].m_maximum )
			return false;

		if( value && !m_available[ index ] )
			return false;
		if( m_feature_settings.section_lock( which ) )
			return false;

		// loaded at the start only: the setting changes, the row stays what
		// this run has.
		if( settings::start_only( which ) )
			return m_feature_settings.set( which, value );

		m_features[ index ] = value;
		apply_enabled_state( );
		// a menu's switch or p2sr_feature: the settings row follows and is saved.
		m_feature_settings.set( which, value );
		return true;
	}

	bool Client::feature_available( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count && m_available[ index ];
	}

	bool Client::feature_active( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count &&
		       p2sr::feature_active( which, m_features[ index ], m_available[ index ], m_mode );
	}

	run_status_t Client::run_status( ) const noexcept {
		return run_mode::setup_run_status( m_mode, m_features, m_available );
	}

	// each feature member follows its row: one line per feature,
	// m_x.set_enabled( feature_active( feature_t::x ) ).
	// Practice mode and a challenge mode run may switch the funnel off; a
	// fullgame run keeps the game's. At map loads too, since
	// whether the map is a challenge mode one decides it.
	void Client::follow_funnel( ) {
		const int row = m_features[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ];
		m_cvar_rows.set_funnel_off( game_options::funnel_off( row, m_mode, m_game_state.m_challenge_mode ) );
	}

	void Client::apply_enabled_state( ) noexcept {
		m_demos.set_enabled( feature_active( feature_t::auto_demos ) );
		m_hide_stock_menu.set_enabled( feature_active( feature_t::hide_stock_menu ) );
		m_loading.set_enabled( feature_active( feature_t::loading_screen ) );
		m_hide_cm_popup.set_enabled( feature_active( feature_t::hide_cm_popup ) );
		m_timer.set_enabled( feature_active( feature_t::cm_timer ) );
		m_restart.set_auto( feature_active( feature_t::auto_restart ) );
		m_ghost.set_enabled( feature_active( feature_t::pb_ghost ) );
		m_hud.set_enabled( feature_active( feature_t::hud ) );
		m_menu.set_enabled( feature_active( feature_t::main_menu ) );
		m_cm.set_enabled( feature_active( feature_t::main_menu ) );
		m_fullgame_menu.set_enabled( feature_active( feature_t::main_menu ) );
		m_practice.set_enabled( feature_active( feature_t::main_menu ) );
		m_demos_screen.set_enabled( feature_active( feature_t::main_menu ) );
		m_playback.set_enabled( feature_active( feature_t::main_menu ) );
		m_boards.set_enabled( feature_active( feature_t::leaderboards ) );
		m_fullgame.set_enabled( feature_active( feature_t::autosplitter ) );
		m_fullgame.set_load_removal( feature_active( feature_t::load_removal ) );
		m_trigger_tools.set_editor_enabled( feature_active( feature_t::trigger_editor ) );
		m_trigger_tools.set_view_enabled( feature_active( feature_t::trigger_view ) );
		m_crosshair.set_enabled( feature_active( feature_t::custom_crosshair ),
		                         feature_active( feature_t::custom_quickhud ) );
		m_recorded_partner.set_enabled( feature_active( feature_t::recorded_partner ) );
		m_viewsnaps.set_enabled( feature_active( feature_t::viewsnaps ) );
		update_stock_crosshair( );
		m_pause_takeover.set_enabled( feature_active( feature_t::pause_menu ) );
		m_pause.set_enabled( feature_active( feature_t::pause_menu ) );
		m_match_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		m_coop_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		m_coop_link.set_enabled( feature_active( feature_t::coop_link ) );
		// the host swap talks over the link and acts through the lobby.
		m_host_swap.set_enabled( feature_active( feature_t::coop_lobby ) && feature_active( feature_t::coop_link ) );
		m_console_takeover.set_enabled( feature_active( feature_t::console ) );
		m_console.set_enabled( feature_active( feature_t::console ) );
		// Run mode mounts only the modpacks it allows.
		m_modpacks.set_approved_only( m_mode == run_mode_t::run );
		m_modpacks.set_enabled( feature_active( feature_t::modpacks ) );
		m_modpacks_page.refresh( );
		// the matcher has no switch: off, it holds no set (the next map load
		// reads one again), and the settings screen just closes.
		if( !feature_active( feature_t::triggers ) )
			m_triggers.clear( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( settings::SettingsScreen::screen_id ) )
			m_settings.close( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( mods::ModsScreen::screen_id ) )
			m_mods_screen.close( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( modpacks::ModpacksPage::screen_id ) )
			m_modpacks_page.close( );
		if( !feature_active( feature_t::settings_screen ) && m_game_options.showing( ) )
			m_game_options.close( );

		// the menu's status bar follows the features, and the run badge
		// (HUD and menu) follows the mode and the features.
		const char* menu_status[]{ "Auto demos", "Split triggers" };
		const bool  menu_on[]{ feature_active( feature_t::auto_demos ), feature_active( feature_t::triggers ) };
		m_menu.set_status( menu_status, menu_on, 2 );
		follow_funnel( );
		m_run_mode.update( m_mode, m_features, m_available );
		// the rows fixes/ serves (the performance rows and hold_fov): each fix
		// gets its row's value while the row is active (on, installed, allowed
		// in this mode), else 0.
		feature_values_t fixes{ };
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) && feature_active( static_cast< feature_t >( index ) ) )
				fixes[ index ] = m_features[ index ];
		}
		m_fixes.apply( fixes );
	}

	// the fixes installed on the game thread: their rows become available,
	// their failures join the install failures, and every fix gets its row.
	void Client::fixes_installed( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) )
				m_available[ index ] = m_fixes.available( static_cast< feature_t >( index ) );
		}
		for( std::size_t index = 0; index < m_fixes.problem_count( ); ++index )
			m_errors.emplace_back( m_fixes.problem( index ) );
		// viewsnaps need the count divider on the game's mouse read (#1286, Linux #1289).
		const bool divider = m_fixes.raw_mouse( ).divider_installed( );
		if( m_viewsnaps_ready && !divider )
			m_errors.emplace_back(
			    "viewsnaps unavailable: they need the game's mouse read, which isn't hooked on this build" );
		m_available[ static_cast< std::size_t >( feature_t::viewsnaps ) ] = m_viewsnaps_ready && divider;

		apply_enabled_state( );
		// the options of the last session come back, now that
		// hold_fov and hold_viewmodel_fov are known to be active. this is the
		// first frame, once: the game's own startup config has run.
		restore_options( false );
		m_cvar_rows.set_ready( );
		// a cfg the game ran at its start bound imported keys again.
		keep_imported_binds( );
	}

	// p2sr_performance (Fixes): every performance row at once, so the fixes
	// are reapplied once.
	void Client::set_performance( const feature_values_t& values ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( performance_row( index ) ) {
				m_features[ index ] = values[ index ];
				m_feature_settings.set( static_cast< feature_t >( index ), values[ index ] );
			}
		}

		apply_enabled_state( );
	}

	bool Client::crosshair_attempt( ) const noexcept {
		return m_crosshair_lock && m_mode == run_mode_t::run && timer_running( );
	}

	void Client::follow_crosshair_lock( bool in_map, bool map_change ) {
		if( !m_crosshair_lock ) {
			stamp_places( m_feature_settings, m_config, m_feature_settings.release_section_places( ), m_demo_stamps,
			              "crosshair lock off" );
			m_feature_settings.lock_section( nullptr, nullptr );
			return;
		}

		// a map keeps what it loaded with until it unloads, so an
		// attempt that ends in a map lets go at the next map change; one that
		// ends at the menu lets go at once.
		settings::FeatureSettings& rows    = m_feature_settings;
		const bool                 attempt = crosshair_attempt( );
		if( rows.section_places_held( ) && !attempt && ( map_change || !in_map ) )
			stamp_places( rows, m_config, rows.release_section_places( ), m_demo_stamps, "attempt ended" );
		if( rows.section_places_held( ) )
			rows.lock_section( crosshair::section, attempt ? crosshair::attempt_lock_note : crosshair::map_lock_note );
		else if( in_map )
			rows.lock_section( crosshair::section, crosshair::map_lock_note );
		else
			rows.lock_section( nullptr, nullptr );
	}

	void Client::follow_crosshair_lock( ) {
		follow_crosshair_lock( m_game_state.m_map[ 0 ] || m_game_state.m_loading, false );
	}

	demos::stamp::place_t Client::place_stamp( const Config& config, const settings::FeatureSettings& rows,
	                                           setting_id_t setting, const settings::exception_t* place,
	                                           const std::string& trigger ) {
		char value[ 32 ]{ };
		std::snprintf( value, sizeof( value ), "%.6g", rows.acting( setting ) );
		const setting_info_t* info = config.info( setting );
		return { info ? info->m_name : "", value, place ? settings::place_text( place->m_place ) : std::string{ },
		         trigger };
	}
}
