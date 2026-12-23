#include "settings_part.h"

#include "boards/boards.h"
#include "challenge_mode/cm_screen.h"
#include "chat_takeover.h"
#include "config.h"
#include "console.h"
#include "console/console.h"
#include "console_takeover.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/remote_view.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_screen.h"
#include "game_part.h"
#include "game_profile.h"
#include "game_state.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard.h"
#include "loading_part.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "pause_takeover.h"
#include "practice/practice_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "run/preflight_screen.h"
#include "run_part.h"
#include "screen_input.h"
#include "settings/session_panel.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "shell.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace p2sr {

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

		// a feature row's setting changed.
		void apply_row( void* context, feature_t which, int value, bool chosen ) {
			auto& client = *static_cast< Client* >( context );
			// these rows are what this run loaded; their setting waits for the next start.
			if( settings::start_only( which ) && client.started( ) )
				return;
			// the row's effective value: a condition or a hold bind
			// may stand in for the player's, and Run mode applies after it.
			client.features( )[ static_cast< std::size_t >( which ) ] = value;
			// a performance row set by hand ends what switching them all off remembered.
			if( chosen && performance_row( static_cast< std::size_t >( which ) ) )
				client.game( ).m_fixes.forget_saved_performance( );
			// during start-up, startup( ) applies them all at the end.
			if( client.started( ) )
				client.apply_enabled_state( );
		}

		// the row's menu can remove a bind it made, instead of
		// sending the player to the Controls page for it.
		bool bound_keys( void* context, setting_id_t setting, settings::bind_kind_t kind, char* keys,
		                 std::size_t size ) {
			auto&                 client = *static_cast< Client* >( context );
			const setting_info_t* info   = client.config( ).info( setting );
			if( !info )
				return false;

			std::string names;
			row_binds( client.game( ).m_engine, kind, info->m_name, &names );
			if( names.empty( ) )
				return false;

			copy_text( keys, size, names );
			return true;
		}

		void place_map_loaded( void* context, const map_loaded_event_t& event ) {
			auto& client = *static_cast< Client* >( context );
			client.config( ).save( );
			follow_play( client.settings( ).m_feature_settings, client.config( ), client.game_state( ), event.m_map,
			             false, client.mode( ), client.demos( ).m_demo_stamps,
			             std::string{ "map " } + event.m_map + " loaded" );
			client.settings( ).follow_funnel( );
			// the crosshair and portal indicator keep what they have
			// until the map unloads, in every mode, and for a
			// whole Run mode attempt.
			client.settings( ).follow_crosshair_lock( true, true );
			// SAR's sar_load_delay: this runs inside the
			// engine's end of the load, so the next frame's game time
			// takes the wait in as SAR's does (docs/re/engine_events.md).
			// a coop session's own value: it waits only in coop,
			// and goes back to 0 when the session ends (SessionRows::coop).
			const int wait = client.features( )[ static_cast< std::size_t >( feature_t::load_delay ) ];
			if( play_of( client.game_state( ), event.m_map, false, client.mode( ) ).m_coop &&
			    client.feature_active( feature_t::load_delay ) ) {
				console_detail( "[p2sr] load delay: waiting %d ms at the end of the load\n", wait );
				std::this_thread::sleep_for( std::chrono::milliseconds{ wait } );
			}
		}

		void place_level_started( void* context, const level_start_event_t& event ) {
			auto& client = *static_cast< Client* >( context );
			follow_play( client.settings( ).m_feature_settings, client.config( ), client.game_state( ), event.m_map,
			             true, client.mode( ), client.demos( ).m_demo_stamps,
			             std::string{ "level " } + event.m_map + " started" );
			client.settings( ).follow_funnel( );
		}

		void place_level_ended( void* context, const level_end_event_t& ) {
			// a hold whose key comes up after the level is let go of here.
			auto& client = *static_cast< Client* >( context );
			client.settings( ).m_feature_settings.release_holds( );
			// a Run mode attempt keeps its crosshair through the
			// transition: the section stays locked and its
			// rows keep the place they had.
			if( client.settings( ).crosshair_attempt( ) )
				client.settings( ).m_feature_settings.hold_section_places( );
			follow_play( client.settings( ).m_feature_settings, client.config( ), client.game_state( ), "", false,
			             client.mode( ), client.demos( ).m_demo_stamps, "level ended" );
			client.settings( ).follow_crosshair_lock( false, true );
		}

		void give_cvars_back( void* context, const client_shutdown_event_t& ) {
			// the player's own cvar values go back while the game still writes its config.
			static_cast< Client* >( context )->settings( ).m_cvar_rows.restore( );
			static_cast< Client* >( context )->tools( ).m_viewsnaps.shutdown( );
		}

		void place_mode_changed( void* context, const mode_changed_event_t& ) {
			auto&       client = *static_cast< Client* >( context );
			const char* map    = client.game_state( ).m_loading ? "" : client.game_state( ).m_map;
			follow_play( client.settings( ).m_feature_settings, client.config( ), client.game_state( ), map,
			             map[ 0 ] != '\0', client.mode( ), client.demos( ).m_demo_stamps,
			             std::string{ "mode changed to " } + run_mode_name( client.mode( ) ) );
			client.settings( ).practice_headings( );
			client.settings( ).follow_crosshair_lock( );
		}
	}

	// the switchable feature rows as settings rows.
	void SettingsPart::install_rows( ) {
		// the feature rows' saved values, before anything reads them; the
		// settings screen shows each row with why it can't be used.
		settings::FeatureSettings::sources_t feature_sources{ };
		feature_sources.m_context   = m_client;
		feature_sources.m_apply     = &apply_row;
		feature_sources.m_available = member_callback< &Client::feature_available >;
		feature_sources.m_reason    = []( void* context, feature_t which ) {
            return settings::feature_reason( which, static_cast< const Client* >( context )->errors( ) );
		};

		// savestates in a start without instant savestates.
		feature_sources.m_need = []( void* context, feature_t which ) -> const char* {
			const Client& client = *static_cast< const Client* >( context );
			if( which != feature_t::savestates || !client.loading( ).savestates_need( ) )
				return nullptr;
			return client.loading( ).can_restart( )
			           ? "Needs instant savestates: restart with them from the button on this heading"
			           : "Needs instant savestates, which only Practice mode's restart brings";
		};
		feature_sources.m_mode = member_callback< &Client::mode >;

		// the funnel row in Run mode: a challenge mode run may switch it, and
		// so may the menu, where it waits for the map; a fullgame run can't.
		feature_sources.m_run_allowed = []( void* context, feature_t which ) {
			const game_state_t& state = static_cast< const Client* >( context )->game_state( );
			return which == feature_t::funnel_into_portals &&
			       ( !state.m_map[ 0 ] || game_options::funnel_run_allowed( state.m_challenge_mode ) );
		};
		feature_sources.m_locked = []( void* context, const char* setting ) -> const char* {
			const bool challenge = static_cast< const Client* >( context )->game_state( ).m_challenge_mode;
			return !challenge && std::strcmp( setting, recorded_partner::row_setting ) == 0
			           ? recorded_partner::needs_challenge_mode
			           : nullptr;
		};
		feature_sources.m_set_performance = []( void* context, bool on ) {
			auto& client = *static_cast< Client* >( context );
			if( client.game( ).m_fixes.installed( ) )
				client.game( ).m_fixes.set_performance( on );
		};

		// the Session settings panel's rows keep their values in this, never saved.
		m_feature_settings.use_session( &m_session_rows );

		// the Coop rows last one coop session: they go back to their defaults
		// when the client joins or leaves one, never at a level change.
		m_client->require( m_client->events( ).add_listener< frame_event_t >(
		                       []( void* context, const frame_event_t& event ) {
			                       static_cast< Client* >( context )->settings( ).m_session_rows.coop(
			                           event.m_state->m_coop_role != coop_role_t::none );
		                       },
		                       m_client ),
		                   "the Coop session rows outlast their session: no room for their frame listener" );
		m_settings.set_session( &m_session_rows );

		m_client->require( m_feature_settings.install( m_client->config( ), feature_sources ),
		                   "feature settings: the config refused a feature row's setting" );
	}

	// each row's state and its menu.
	void SettingsPart::install_row_menu( ) {
		// the funnel row works wherever the rows do (the cvar is the game's).
		m_client->available( )[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ] = true;
		m_settings.set_row_state( &settings::FeatureSettings::row_state, &m_feature_settings );
		m_settings.set_heading_state( &settings::FeatureSettings::heading_state, &m_feature_settings );

		// each row's menu: its values by place, edited in the
		// place editor, and a bind that opens the Controls page for its key.
		settings::RowMenu::source_t row_menu{ };
		row_menu.m_context = m_client;
		row_menu.m_offers =
		    member_callback< &Client::settings, &SettingsPart::m_feature_settings, &settings::FeatureSettings::offers >;
		row_menu.m_place = []( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			auto& client = *static_cast< Client* >( context );
			return settings::place_item( client.settings( ).m_feature_settings.places( setting ),
			                             *client.config( ).info( setting ), index, label, size );
		};
		row_menu.m_edit_place = []( void* context, setting_id_t setting, std::int32_t index ) {
			static_cast< Client* >( context )->settings( ).m_settings.places( ).open( setting, index );
		};

		settings::PlaceEditor::source_t places{ };
		places.m_context = m_client;
		places.m_places =
		    member_callback< &Client::settings, &SettingsPart::m_feature_settings, &settings::FeatureSettings::places >;
		places.m_set_places = member_callback< &Client::settings, &SettingsPart::m_feature_settings,
		                                       &settings::FeatureSettings::set_places >;
		m_settings.places( ).set_source( places );
		row_menu.m_bind = []( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto&                 client = *static_cast< Client* >( context );
			const setting_info_t* info   = client.config( ).info( setting );
			if( settings::number_bind( kind ) )
				client.settings( ).m_settings.edit_values( setting, kind );
			else if( info )
				client.settings( ).m_game_options.capture_setting_bind(
				    settings::setting_bind( kind, info->m_name ).c_str( ) );
		};

		row_menu.m_bound  = &bound_keys;
		row_menu.m_unbind = []( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto&                 client = *static_cast< Client* >( context );
			const setting_info_t* info   = client.config( ).info( setting );
			bool                  done{ };
			for( const std::string& command :
			     info ? row_binds( client.game( ).m_engine, kind, info->m_name ) : std::vector< std::string >{ } )
				done = client.settings( ).m_game_options.clear_setting_bind( command.c_str( ) ) || done;

			return done;
		};
		m_settings.set_row_menu( &settings::FeatureSettings::row_menu, &m_feature_settings, row_menu );
	}

	void SettingsPart::install_custom_actions( ) {
		// custom actions: each step goes in as the row's own control
		// does, a game action is a console command, and the action's
		// condition reads where the rows' conditions say the player is.
		custom_actions::targets_t targets{ };
		targets.m_context = m_client;
		targets.m_read    = []( void* context, const custom_actions::step_t& step, std::string& value ) {
            auto& client = *static_cast< Client* >( context );
            return custom_actions::read_step( client.config( ), client.settings( ).m_game_options.model( ), step,
			                                     value );
		};
		targets.m_write = []( void* context, const custom_actions::step_t& step, const char* value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::write_step( client.config( ), client.settings( ).m_settings.model( ),
			                                   client.settings( ).m_game_options.model( ), step, value );
		};
		targets.m_command = member_callback< &Client::run_command >;

		// a key remap takes keys in the input hook only while one is on.
		targets.m_remapping = []( void* context, bool active ) {
			constexpr KeyReleases::filter_fn_t take = []( void* remap_context, std::int32_t code, bool pressed ) {
				return static_cast< Client* >( remap_context )
				    ->settings( )
				    .m_custom_actions.remaps( )
				    .event( code, pressed );
			};
			auto& client = *static_cast< Client* >( context );
			client.game( ).m_engine.key_releases( ).set_filter( active ? take : nullptr, &client );
		};
		targets.m_possible = []( void* context ) {
			return static_cast< const Client* >( context )->settings( ).m_feature_settings.context( );
		};
		m_custom_actions.set_targets( targets );

		m_client->require( m_custom_actions.install( m_client->config( ), m_client->user_data( ) ),
		                   "custom actions: the config refused their setting" );
		m_settings.set_value_capture( member_callback< &Client::settings, &SettingsPart::m_game_options,
		                                               &game_options::GameOptionsScreen::capture_setting_bind >,
		                              m_client );
	}

	void SettingsPart::follow_places( ) {
		// the rows' values by place follow where the player is, at the events that
		// change it, never per frame; their listeners come first, so every
		// feature already acts on the row's value when its own listener runs.
		follow_play( m_feature_settings, m_client->config( ), m_client->game_state( ), "", false, m_client->mode( ),
		             m_client->demos( ).m_demo_stamps, "client start" );

		m_client->require(
		    m_client->events( ).add_listener< map_loaded_event_t >( &place_map_loaded, m_client ) &&
		        m_client->events( ).add_listener< level_start_event_t >( &place_level_started, m_client ) &&
		        m_client->events( ).add_listener< level_end_event_t >( &place_level_ended, m_client ) &&
		        m_client->events( ).add_listener< client_shutdown_event_t >( &give_cvars_back, m_client ) &&
		        m_client->events( ).add_listener< mode_changed_event_t >( &place_mode_changed, m_client ) &&
		        // the attempt that held the crosshair ended.
		        m_client->events( ).add_listener< timer_reset_event_t >(
		            []( void* context, const timer_reset_event_t& ) {
			            static_cast< Client* >( context )->settings( ).follow_crosshair_lock( );
		            },
		            m_client ) &&
		        m_client->events( ).add_listener< timer_finish_event_t >(
		            []( void* context, const timer_finish_event_t& ) {
			            static_cast< Client* >( context )->settings( ).follow_crosshair_lock( );
		            },
		            m_client ),
		    "settings rows: no room for the listeners their places follow" );
	}

	// each feature member follows its row: one line per feature,
	// m_x.set_enabled( feature_active( feature_t::x ) ).
	// Practice mode and a challenge mode run may switch the funnel off; a
	// fullgame run keeps the game's. At map loads too, since
	// whether the map is a challenge mode one decides it.
	void SettingsPart::follow_funnel( ) {
		const int row = m_client->features( )[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ];
		m_cvar_rows.set_funnel_off(
		    game_options::funnel_off( row, m_client->mode( ), m_client->game_state( ).m_challenge_mode ) );
	}

	bool SettingsPart::crosshair_attempt( ) const noexcept {
		return m_crosshair_lock && m_client->mode( ) == run_mode_t::run && m_client->run( ).timer_running( );
	}

	void SettingsPart::follow_crosshair_lock( bool in_map, bool map_change ) {
		if( !m_crosshair_lock ) {
			stamp_places( m_feature_settings, m_client->config( ), m_feature_settings.release_section_places( ),
			              m_client->demos( ).m_demo_stamps, "crosshair lock off" );
			m_feature_settings.lock_section( nullptr, nullptr );
			return;
		}

		// a map keeps what it loaded with until it unloads, so an
		// attempt that ends in a map lets go at the next map change; one that
		// ends at the menu lets go at once.
		settings::FeatureSettings& rows    = m_feature_settings;
		const bool                 attempt = crosshair_attempt( );
		if( rows.section_places_held( ) && !attempt && ( map_change || !in_map ) )
			stamp_places( rows, m_client->config( ), rows.release_section_places( ), m_client->demos( ).m_demo_stamps,
			              "attempt ended" );
		if( rows.section_places_held( ) )
			rows.lock_section( crosshair::section, attempt ? crosshair::attempt_lock_note : crosshair::map_lock_note );
		else if( in_map )
			rows.lock_section( crosshair::section, crosshair::map_lock_note );
		else
			rows.lock_section( nullptr, nullptr );
	}

	void SettingsPart::follow_crosshair_lock( ) {
		follow_crosshair_lock( m_client->game_state( ).m_map[ 0 ] || m_client->game_state( ).m_loading, false );
	}
}
