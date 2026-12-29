#include "settings_part.h"

#include "config.h"
#include "console.h"
#include "custom_actions/step_rows.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/crosshair.h"
#include "loading_part.h"
#include "menus_part.h"
#include "performance_switch.h"
#include "recorded_partner/recorded_partner.h"
#include "run_part.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "text.h"
#include "tools_part.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

// the feature rows as settings rows: their menus, the custom actions, and their values by place.
namespace p2sr {

	namespace {
		// what the menus ask the rows' settings.
		template < auto function >
		constexpr auto rows_callback = settings_callback< &SettingsPart::m_feature_settings, function >;

		// the binds of one kind a setting has now: their commands, and the names of their keys.
		struct row_binds_t {
			std::vector< std::string > m_commands;
			std::string                m_keys;
		};

		// whether part of a key's bind is setting's, of this kind. command gets it as it was made.
		bool binds_row( const std::string& part, settings::bind_kind_t kind, const char* setting,
		                std::string& command ) {
			settings::bind_kind_t found{ };
			std::string           name;

			// is it a setting's bind, of this kind?
			if( !settings::parse_setting_bind( part.c_str( ), found, name ) || found != kind )
				return false;

			// is it this setting's? a number's bind holds its two values too.
			settings::value_pair_t pair{ };
			std::string            bound = name;

			if( settings::number_bind( kind ) ) {
				if( !settings::parse_value_pair( name, pair ) )
					return false;

				bound = pair.m_name;
			}

			if( bound != setting )
				return false;

			command = settings::setting_bind( kind, name.c_str( ) );
			return true;
		}

		void add_row_bind( row_binds_t& binds, const std::string& command, std::int32_t code ) {
			// one command at most, or for a number's binds one a pair.
			const auto known = std::find( binds.m_commands.begin( ), binds.m_commands.end( ), command );

			if( known == binds.m_commands.end( ) )
				binds.m_commands.push_back( command );

			// "F5, F6" for the keys.
			const char* key = settings::key_display_name( code );

			if( !binds.m_keys.empty( ) )
				binds.m_keys += ", ";

			binds.m_keys += key ? key : "?";
		}

		row_binds_t row_binds( const EngineBridge& engine, settings::bind_kind_t kind, const char* setting ) {
			constexpr auto code_count = static_cast< std::int32_t >( game_options::bind_code_count );

			row_binds_t binds;
			std::string command;

			// a key's bind can hold several commands.
			for( std::int32_t code = 1; code < code_count; ++code ) {
				for( const std::string& part : settings::bind_parts( engine.key_binding( code ) ) ) {
					if( binds_row( part, kind, setting, command ) )
						add_row_bind( binds, command, code );
				}
			}

			return binds;
		}
	}

	// -- the feature rows --

	void SettingsPart::install_rows( ) {
		// the Session settings panel's rows keep their values in m_session_rows, never saved.
		m_feature_settings.use_session( &m_session_rows );

		// the Coop rows go back to their defaults when a coop session starts or ends.
		const bool follows_coop = m_client->events( ).add_listener< frame_event_t >(
		    settings_callback< &SettingsPart::follow_coop_session >, m_client );

		m_client->require( follows_coop,
		                   "the Coop session rows outlast their session: no room for their frame listener" );
		m_settings.set_session( &m_session_rows );

		// load the rows' saved values, before anything reads them.
		const bool installed = m_feature_settings.install( m_client->config( ), row_sources( ) );

		m_client->require( installed, "feature settings: the config refused a feature row's setting" );
	}

	settings::FeatureSettings::sources_t SettingsPart::row_sources( ) const {
		settings::FeatureSettings::sources_t sources{ };
		sources.m_context = m_client;

		// a changed row.
		sources.m_apply           = settings_callback< &SettingsPart::apply_row >;
		sources.m_set_performance = settings_callback< &SettingsPart::set_performance >;

		// whether a row can be used, and what it says when it can't.
		sources.m_available   = member_callback< &Client::feature_available >;
		sources.m_reason      = settings_callback< &SettingsPart::unavailable_reason >;
		sources.m_need        = settings_callback< &SettingsPart::row_need >;
		sources.m_mode        = member_callback< &Client::mode >;
		sources.m_run_allowed = settings_callback< &SettingsPart::run_allowed >;
		sources.m_locked      = settings_callback< &SettingsPart::row_lock >;

		return sources;
	}

	// value is what counts here: a place or a hold bind may stand in for the player's own.
	void SettingsPart::apply_row( feature_t which, int value, bool chosen ) {
		const auto row = static_cast< std::size_t >( which );

		m_client->features( )[ row ] = value;

		// a performance row set by hand ends what switching them all off remembered.
		if( chosen && performance_row( which ) )
			m_client->get< PerformanceSwitch >( ).forget( );

		// during start-up, startup( ) applies them all at the end.
		if( m_client->started( ) )
			m_client->apply_enabled_state( );
	}

	const char* SettingsPart::unavailable_reason( feature_t which ) const {
		return settings::feature_reason( which, m_client->errors( ) );
	}

	// savestates in a start without instant savestates; a feature of its own says what it waits for.
	const char* SettingsPart::row_need( feature_t which ) const {
		if( const FeatureBase* const feature = m_client->components( ).feature( which ) )
			return feature->waits_for( );

		if( which != feature_t::savestates || !m_client->loading( ).savestates_need( ) )
			return nullptr;

		if( m_client->loading( ).can_restart( ) )
			return "Needs Restart with instant savestates, at the top right";

		return "Needs instant savestates, which only Practice mode's restart brings";
	}

	// submitting runs waits for the boards, and the recorded partner plays in challenge mode only.
	const char* SettingsPart::row_lock( const char* setting ) const {
		if( const char* why = m_client->menus( ).m_board_submit.row_lock( setting ) )
			return why;

		if( m_client->game_state( ).m_challenge_mode )
			return nullptr;

		if( std::strcmp( setting, recorded_partner::row_setting ) != 0 )
			return nullptr;

		return recorded_partner::needs_challenge_mode;
	}

	// the funnel row in Run mode: a challenge mode run may switch it, and so may the menu, where it
	// waits for the map. a fullgame run can't.
	bool SettingsPart::run_allowed( feature_t which ) const {
		const game_state_t& state = m_client->game_state( );

		if( which != feature_t::funnel_into_portals )
			return false;

		return !state.m_map[ 0 ] || game_options::funnel_run_allowed( state.m_challenge_mode );
	}

	void SettingsPart::set_performance( bool on ) {
		PerformanceSwitch& performance = m_client->get< PerformanceSwitch >( );

		if( performance.works( ) )
			performance.set( on );
	}

	void SettingsPart::follow_coop_session( const frame_event_t& event ) {
		// on a split-screen restart the role briefly goes away, but both players are still connected.
		const game_state_t& state = *event.m_state;
		m_session_rows.coop( state.m_coop_role != coop_role_t::none || state.m_splitscreen );
	}

	// -- each row's menu --

	void SettingsPart::install_row_menu( ) {
		// the funnel row works wherever the rows do: the cvar is the game's.
		m_client->available( )[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ] = true;

		m_settings.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &m_feature_settings );
		m_settings.set_heading_state( member_callback< &settings::FeatureSettings::heading_state >, &m_feature_settings );
		m_settings.set_elsewhere( member_callback< &Client::menus, &MenusPart::open_elsewhere >, m_client );

		// the place editor, where a row's values by place are edited.
		settings::PlaceEditor::source_t places{ };

		places.m_context    = m_client;
		places.m_places     = rows_callback< &settings::FeatureSettings::places >;
		places.m_set_places = rows_callback< &settings::FeatureSettings::set_places >;

		m_settings.places( ).set_source( places );

		// the menu lists those values and the row's binds.
		settings::RowMenu::source_t menu{ };

		menu.m_context    = m_client;
		menu.m_offers     = settings_callback< &SettingsPart::row_offers >;
		menu.m_place      = settings_callback< &SettingsPart::list_place >;
		menu.m_edit_place = settings_callback< &SettingsPart::edit_place >;
		menu.m_favourite  = settings_callback< &SettingsPart::m_settings, &settings::SettingsScreen::turn_favourite >;
		menu.m_bind       = settings_callback< &SettingsPart::bind_row >;
		menu.m_bound      = settings_callback< &SettingsPart::bound_keys >;
		menu.m_unbind     = settings_callback< &SettingsPart::unbind_row >;

		m_settings.set_row_menu( member_callback< &settings::FeatureSettings::row_menu >, &m_feature_settings, menu );
	}

	std::uint32_t SettingsPart::row_offers( setting_id_t row ) {
		return m_settings.model( ).offers( row );
	}

	bool SettingsPart::list_place( setting_id_t row, std::size_t index, char* label, std::size_t size ) {
		// a game option's are those of the setting the client keeps it in.
		const setting_id_t                         setting = m_settings.model( ).place_setting( row );
		const std::vector< settings::exception_t > places  = m_feature_settings.places( setting );
		const setting_info_t&                      info    = *m_client->config( ).info( setting );

		return settings::place_item( places, info, index, label, size );
	}

	void SettingsPart::edit_place( setting_id_t row, std::int32_t index ) {
		m_settings.places( ).open( m_settings.model( ).place_setting( row ), index );
	}

	// the Keys & mouse page opens for the bind's key.
	void SettingsPart::bind_row( setting_id_t setting, settings::bind_kind_t kind ) {
		// a number's bind asks for its two values first.
		if( settings::number_bind( kind ) ) {
			m_settings.edit_values( setting, kind );
			return;
		}

		const std::string name = m_settings.model( ).row_name( setting );
		if( name.empty( ) )
			return;

		const std::string command = settings::setting_bind( kind, name.c_str( ) );
		m_game_options.capture_setting_bind( command.c_str( ) );
	}

	bool SettingsPart::bound_keys( setting_id_t setting, settings::bind_kind_t kind, char* keys, std::size_t size ) {
		const std::string name = m_settings.model( ).row_name( setting );
		if( name.empty( ) )
			return false;

		// does any key have it?
		const row_binds_t binds = row_binds( m_client->game( ).m_engine, kind, name.c_str( ) );

		if( binds.m_keys.empty( ) )
			return false;

		copy_text( keys, size, binds.m_keys );
		return true;
	}

	// takes a bind the row's menu made off its keys.
	bool SettingsPart::unbind_row( setting_id_t setting, settings::bind_kind_t kind ) {
		const std::string name = m_settings.model( ).row_name( setting );
		if( name.empty( ) )
			return false;

		const row_binds_t binds = row_binds( m_client->game( ).m_engine, kind, name.c_str( ) );
		bool              any_cleared{ };

		for( const std::string& command : binds.m_commands ) {
			const bool cleared = m_game_options.clear_setting_bind( command.c_str( ) );
			any_cleared        = any_cleared || cleared;
		}

		return any_cleared;
	}

	// -- the custom actions --

	void SettingsPart::install_custom_actions( ) {
		custom_actions::targets_t targets{ };
		targets.m_context = m_client;

		// a step goes in as the row's own control does, a game action as a console command.
		targets.m_read    = settings_callback< &SettingsPart::read_step >;
		targets.m_write   = settings_callback< &SettingsPart::write_step >;
		targets.m_command = settings_callback< &SettingsPart::run_step_command >;

		// what goes back once a toggle or a hold ends.
		targets.m_sent = settings_callback< &SettingsPart::sent_text >;
		targets.m_held = &m_held_values;

		// the keys the actions have themselves, and where the player is, for an action's place.
		targets.m_filter  = settings_callback< &SettingsPart::filter_keys >;
		targets.m_here    = rows_callback< &settings::FeatureSettings::here >;
		targets.m_playing = settings_callback< &SettingsPart::playing >;

		// the demos have each run.
		targets.m_ran = settings_callback< &SettingsPart::action_ran >;

		m_custom_actions.set_targets( targets );

		// their values from before, kept through a crash.
		const settings::held_sources_t held{ m_client, settings_callback< &SettingsPart::read_held >,
		                                     settings_callback< &SettingsPart::send_held > };

		m_client->require( m_held_values.install( m_client->config( ), held ),
		                   "held values: the config refused their setting" );

		// load the player's actions.
		const bool installed = m_custom_actions.install( m_client->config( ), m_client->user_data( ) );

		m_client->require( installed, "custom actions: the config refused their setting" );

		// a number's two values, once chosen, wait for their key on Keys & mouse.
		m_settings.set_value_capture(
		    settings_callback< &SettingsPart::m_game_options, &game_options::GameOptionsScreen::capture_setting_bind >,
		    m_client );
	}

	bool SettingsPart::read_step( const custom_actions::step_t& step, std::string& value ) {
		return custom_actions::read_step( m_client->config( ), m_game_options.model( ), step, value );
	}

	command_asker_t SettingsPart::step_source( ) const noexcept {
		const std::uint32_t action = m_custom_actions.running( );

		if( action == 0 )
			return { command_origin_t::client };

		return { command_origin_t::action, static_cast< std::int32_t >( action ) };
	}

	bool SettingsPart::run_step_command( const char* command ) {
		const CommandWatch::SourceScope from{ m_client->game( ).m_engine.command_watch( ), step_source( ) };

		return m_client->run_command( command );
	}

	void SettingsPart::action_ran( const custom_actions::run_t& run ) {
		m_client->demos( ).m_demo_stamps.action_ran( run.m_action->m_id, custom_actions::run_text( run ) );
	}

	bool SettingsPart::write_step( const custom_actions::step_t& step, const char* value ) {
		const CommandWatch::SourceScope from{ m_client->game( ).m_engine.command_watch( ), step_source( ) };

		return custom_actions::write_step( m_client->config( ), m_settings.model( ), m_game_options.model( ), step,
		                                   value );
	}

	bool SettingsPart::sent_text( const custom_actions::step_t& step, std::string& text ) {
		return custom_actions::sent_text( m_client->config( ), m_game_options.model( ), step, text );
	}

	bool SettingsPart::read_held( settings::held_kind_t kind, const char* name, std::string& text ) {
		if( kind == settings::held_kind_t::row )
			return read_step( { custom_actions::step_kind_t::setting, name, "" }, text );

		const GamePart& game = m_client->game( );

		if( game.variable_text( name, text ) )
			return true;

		// a row with a command of the client's behind it.
		float value{ };

		if( !game.variable_value( name, value ) )
			return false;

		text = format_decimal( value );
		return true;
	}

	bool SettingsPart::send_held( settings::held_kind_t kind, const char* name, const char* text, bool locks ) {
		if( kind == settings::held_kind_t::row ) {
			const custom_actions::step_t step{ custom_actions::step_kind_t::setting, name, "" };

			return locks ? write_step( step, text ) : custom_actions::store_row( m_client->config( ), step, text );
		}

		if( !run_step_command( ( std::string{ name } + " \"" + text + "\"" ).c_str( ) ) )
			return false;

		// the video options are in a file of their own.
		const game_options::GameOptionsModel& options = m_game_options.model( );

		if( options.in_video_config( options.find( name ) ) )
			m_client->run_command( "mat_savechanges" );

		return true;
	}

	void SettingsPart::filter_keys( bool active ) {
		KeyReleases::filter_fn_t filter{ };

		if( active )
			filter = settings_callback< &SettingsPart::filter_key >;

		m_client->game( ).m_engine.key_releases( ).set_filter( filter, m_client );
	}

	// -- where the player is, which the values by place follow --

	// they change at the events below, never per frame. these listeners come first, so every
	// feature already acts on the row's value when its own listener runs.
	void SettingsPart::follow_places( ) {
		follow_play( "", false, "client start" );

		Events& events = m_client->events( );

		// the map and the level.
		bool listens = events.add_listener< map_loaded_event_t >( settings_callback< &SettingsPart::map_loaded >,
		                                                          m_client );

		listens = listens && events.add_listener< level_start_event_t >(
		                         settings_callback< &SettingsPart::level_started >, m_client );

		listens = listens &&
		          events.add_listener< level_end_event_t >( settings_callback< &SettingsPart::level_ended >, m_client );

		// the game's end, and the mode.
		listens = listens && install_game_config( );

		listens = listens && events.add_listener< mode_changed_event_t >(
		                         settings_callback< &SettingsPart::mode_changed >, m_client );

		// the end of an attempt, which held the crosshair.
		listens = listens &&
		          events.add_listener< timer_reset_event_t >( settings_callback< &SettingsPart::run_reset >, m_client );

		listens = listens && events.add_listener< timer_finish_event_t >(
		                         settings_callback< &SettingsPart::run_finished >, m_client );

		m_client->require( listens, "settings rows: no room for the listeners their places follow" );
	}

	settings::play_t SettingsPart::play_at( const char* map, bool started ) const noexcept {
		const game_state_t& state = m_client->game_state( );
		settings::play_t    play{ };

		// the map, and whether it is played in coop.
		play.m_in_level = map && map[ 0 ];
		play.m_coop     = play.m_in_level && ( cm::coop_map( map ) || state.m_coop_role != coop_role_t::none );

		// until the level started, the player may be either colour.
		play.m_blue   = !started || state.m_coop_role == coop_role_t::host;
		play.m_orange = !started || state.m_coop_role == coop_role_t::guest || state.m_splitscreen;

		// the two modes.
		play.m_challenge_mode = state.m_challenge_mode;
		play.m_practice       = m_client->mode( ) == run_mode_t::practice;

		return play;
	}

	void SettingsPart::follow_play( const char* map, bool started, const std::string& trigger ) {
		const settings::play_t play = play_at( map, started );

		// the rows that affect gameplay change only where the rules let a place act.
		const settings::condition_t possible      = settings::possible_conditions( play );
		const bool                  gameplay_free = settings::gameplay_conditions_free( play );

		const place_changes_t changes = m_feature_settings.set_context( possible, map, gameplay_free );

		stamp_places( changes, trigger );

		// the keys may do something else here.
		m_custom_actions.place_changed( );
	}

	// a demo records each value by place that starts or stops holding, with what made it.
	void SettingsPart::stamp_places( const place_changes_t& changes, const std::string& trigger ) {
		demos::DemoStamps& stamps = m_client->demos( ).m_demo_stamps;

		for( const auto& change : changes )
			stamps.place_changed( Client::place_stamp( m_client->config( ), m_feature_settings, change.m_setting,
			                                           change.m_place, trigger ) );
	}

	void SettingsPart::map_loaded( const map_loaded_event_t& event ) {
		// a load is a good moment to write the settings.
		m_client->config( ).save( );

		follow_play( event.m_map, false, std::string{ "map " } + event.m_map + " loaded" );
		follow_funnel( );

		// the crosshair keeps what it has until the map unloads.
		follow_crosshair_lock( true, true );

		wait_load_delay( event.m_map );
	}

	void SettingsPart::level_started( const level_start_event_t& event ) {
		m_held_values.end_record( );
		follow_play( event.m_map, true, std::string{ "level " } + event.m_map + " started" );
		follow_funnel( );
	}

	void SettingsPart::level_ended( const level_end_event_t& ) {
		// a hold whose key comes up after the level is let go of here.
		m_feature_settings.release_holds( );

		// a Run mode attempt keeps its crosshair through the transition.
		if( crosshair_attempt( ) )
			m_feature_settings.hold_section_places( );

		follow_play( "", false, "level ended" );
		follow_crosshair_lock( false, true );

		m_held_values.look( );

		// the load that follows hides the write. a demo may set what it likes.
		if( !m_client->game_state( ).m_demo_playback )
			m_client->game( ).m_engine.game_config( ).write_changes( false );
	}

	void SettingsPart::mode_changed( const mode_changed_event_t& ) {
		const game_state_t& state = m_client->game_state( );

		// a map that still loads counts as none.
		const char* map     = state.m_loading ? "" : state.m_map;
		const bool  started = map[ 0 ] != '\0';

		follow_play( map, started, std::string{ "mode changed to " } + run_mode_name( m_client->mode( ) ) );
		follow_crosshair_lock( );
	}

	void SettingsPart::run_reset( const timer_reset_event_t& ) {
		follow_crosshair_lock( );
	}

	void SettingsPart::run_finished( const timer_finish_event_t& ) {
		follow_crosshair_lock( );
	}

	// SAR's sar_load_delay, in coop only. this runs inside the engine's end of the load, so the next
	// frame's game time takes the wait in as SAR's does (docs/re/engine_events.md).
	void SettingsPart::wait_load_delay( const char* map ) {
		if( !play_at( map, false ).m_coop || !m_client->feature_active( feature_t::load_delay ) )
			return;

		const int wait = m_client->features( )[ static_cast< std::size_t >( feature_t::load_delay ) ];

		console_detail( "[p2sr] load delay: waiting %d ms at the end of the load\n", wait );
		std::this_thread::sleep_for( std::chrono::milliseconds{ wait } );
	}

	// practice mode and a challenge mode run may switch the funnel off; a fullgame run keeps the game's.
	void SettingsPart::follow_funnel( ) {
		const int  row       = m_client->features( )[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ];
		const bool challenge = m_client->game_state( ).m_challenge_mode;

		m_cvar_rows.set_funnel_off( game_options::funnel_off( row, m_client->mode( ), challenge ) );
	}

	// -- the Crosshair section's lock --

	bool SettingsPart::crosshair_attempt( ) const noexcept {
		return m_crosshair_lock && m_client->mode( ) == run_mode_t::run && m_client->run( ).timer_running( );
	}

	void SettingsPart::follow_crosshair_lock( bool in_map, bool map_change ) {
		settings::FeatureSettings& rows = m_feature_settings;

		// a game test switched the lock off.
		if( !m_crosshair_lock ) {
			stamp_places( rows.release_section_places( ), "crosshair lock off" );
			rows.set_locked_section( nullptr, nullptr );

			return;
		}

		// an attempt that ended in a map lets go at the next map change, one that ended at the menu
		// at once: a map keeps what it loaded with.
		const bool attempt  = crosshair_attempt( );
		const bool may_free = map_change || !in_map;

		if( rows.section_places_held( ) && !attempt && may_free )
			stamp_places( rows.release_section_places( ), "attempt ended" );

		// lock the section, with why, or free it.
		if( rows.section_places_held( ) )
			rows.set_locked_section( crosshair::section, attempt ? crosshair::attempt_lock_note : crosshair::map_lock_note );
		else if( in_map )
			rows.set_locked_section( crosshair::section, crosshair::map_lock_note );
		else
			rows.set_locked_section( nullptr, nullptr );
	}

	void SettingsPart::follow_crosshair_lock( ) {
		const game_state_t& state = m_client->game_state( );

		follow_crosshair_lock( state.m_map[ 0 ] || state.m_loading, false );
	}
}
