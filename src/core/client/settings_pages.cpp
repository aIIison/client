#include "settings_part.h"

#include "clock.h"
#include "config.h"
#include "console.h"
#include "coop_part.h"
#include "demos/demos.h"
#include "events.h"
#include "feature_table.h"
#include "find_or_add.h"
#include "game_part.h"
#include "loading_part.h"
#include "menus_part.h"
#include "os.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "run/run_mode.h"
#include "settings/button_row.h"
#include "settings/settings_keys.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"
#include "version.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

// the Settings screen and its pages, and the rows of the tools that act when used.
namespace p2sr {

	namespace {
		// what a tool's row asks the practice tools.
		template < auto function >
		constexpr auto tools_callback = member_callback< &Client::tools, &ToolsPart::m_practice_tools, function >;

		// what Keys & mouse asks the custom actions.
		template < auto function >
		constexpr auto custom_actions_callback = settings_callback< &SettingsPart::m_custom_actions_page, function >;

		// the row this file adds itself.
		constexpr const char* import_row{ "tool_board_import" };
	}

	// -- the Settings screen --

	// it lists every setting the features added; each edit saves config.ini.
	void SettingsPart::install_screen( ) {
		m_client->require_ui( feature_t::settings_screen, settings::SettingsScreen::document,
		                      []( Client& client ) { return client.settings( ).m_settings.install( ); } );
	}

	// Import has a row that brings the player's own data over from the boards again.
	void SettingsPart::add_import_row( ) {
		if( !m_client->feature_available( feature_t::leaderboards ) )
			return;

		const setting_info_t row = settings::button_row( import_row, "Import times", "Leaderboards",
		                                                 "Your PBs, their history and golds." );

		settings::row_tool_t tool{ };
		tool.m_setting     = import_row;
		tool.m_labels[ 0 ] = "Import\xE2\x80\xA6";
		tool.m_act         = settings_callback< &SettingsPart::import_board_times >;

		const bool added = find_or_add( m_client->config( ), row ) != invalid_setting && add_tool_row( tool );
		m_client->require( added, "the leaderboards' import row couldn't be added" );
	}

	void SettingsPart::import_board_times( std::int32_t ) {
		m_client->menus( ).m_boards.import_again( );
	}

	// -- headings that follow the mode --

	void SettingsPart::practice_headings( ) {
		// the button acts in Run mode; Practice takes it away.
		settings::SettingsScreen::open_fn_t to_practice{ };

		if( in_run_mode( ) )
			to_practice = menus_callback< &MenusPart::switch_to_practice >;

		// one on each page with practice-only rows.
		const char*       sections[ settings::FeatureSettings::max_practice_sections ]{ };
		const std::size_t count = m_feature_settings.practice_sections( sections, std::size( sections ) );

		for( std::size_t index = 0; index < count; ++index )
			m_settings.set_heading_button( sections[ index ], "Switch to Practice", to_practice, m_client );

		// the takeover's Start.
		m_client->run( ).show_takeover_state( );
	}

	bool SettingsPart::in_run_mode( ) const {
		return m_client->mode( ) == run_mode_t::run;
	}

	// -- the tools' rows on Session settings --

	// each does what its bind does, through the same Practice action, so Run mode refuses both.
	bool SettingsPart::add_tool_rows( ) {
		if( !add_switch_rows( ) || !add_slot_rows( ) || !add_savestates_row( ) || !add_editors_row( ) )
			return false;

		// Restart segment is a button on the heading, as its bind is a key.
		return m_settings.set_heading_button( settings::loops_section, "Restart segment",
		                                      settings_callback< &SettingsPart::restart_segment >, m_client );
	}

	bool SettingsPart::add_tool_row( settings::row_tool_t tool ) {
		tool.m_context = m_client;

		return m_settings.set_row_tool( tool );
	}

	// the rows with a switch, which shows whether the tool is on.
	bool SettingsPart::add_switch_rows( ) {
		settings::row_tool_t noclip{ };
		noclip.m_setting = practice::noclip_row_setting;
		noclip.m_state   = tools_callback< &practice::Practice::noclipping >;
		noclip.m_act     = settings_callback< &SettingsPart::toggle_noclip >;

		settings::row_tool_t timescale{ };
		timescale.m_setting = practice::timescale_row_setting;
		timescale.m_state   = tools_callback< &practice::Practice::timescaled >;
		timescale.m_act     = settings_callback< &SettingsPart::toggle_timescale >;

		// a loop action stops any loop that runs; each row shows its own kind.
		settings::row_tool_t split_loop{ };
		split_loop.m_setting = practice::loop_row_setting;
		split_loop.m_state   = tools_callback< &practice::Practice::looping_splits >;
		split_loop.m_act     = settings_callback< &SettingsPart::toggle_split_loop >;

		settings::row_tool_t bookmark_loop{ };
		bookmark_loop.m_setting = practice::bookmark_loop_row_setting;
		bookmark_loop.m_state   = tools_callback< &practice::Practice::looping_bookmarks >;
		bookmark_loop.m_act     = settings_callback< &SettingsPart::toggle_bookmark_loop >;

		settings::row_tool_t partner{ };
		partner.m_setting = recorded_partner::row_setting;
		partner.m_state   = settings_callback< &SettingsPart::partner_plays >;
		partner.m_act     = settings_callback< &SettingsPart::toggle_partner >;

		// add them, up to the first the screen refuses.
		for( const settings::row_tool_t& tool : { noclip, timescale, split_loop, bookmark_loop, partner } ) {
			if( !add_tool_row( tool ) )
				return false;
		}

		return true;
	}

	// the rows with buttons: Save and Load beside a slot, Set beside the EHM serial.
	bool SettingsPart::add_slot_rows( ) {
		settings::row_tool_t savestates{ };
		savestates.m_setting    = practice::savestate_slot_setting;
		savestates.m_act        = settings_callback< &SettingsPart::savestate_action >;
		savestates.m_icons[ 0 ] = "save";
		savestates.m_icons[ 1 ] = "export";
		savestates.m_tips[ 0 ]  = "Save savestate";
		savestates.m_tips[ 1 ]  = "Load savestate";

		settings::row_tool_t bookmarks{ };
		bookmarks.m_setting    = practice::bookmark_slot_setting;
		bookmarks.m_act        = settings_callback< &SettingsPart::bookmark_action >;
		bookmarks.m_icons[ 0 ] = "save";
		bookmarks.m_icons[ 1 ] = "export";
		bookmarks.m_tips[ 0 ]  = "Save bookmark";
		bookmarks.m_tips[ 1 ]  = "Load bookmark";

		settings::row_tool_t serial{ };
		serial.m_setting    = practice::ehm_serial_setting;
		serial.m_act        = settings_callback< &SettingsPart::set_slot_serial >;
		serial.m_icons[ 0 ] = "check";
		serial.m_tips[ 0 ]  = "Set slot serial";

		// add them, up to the first the screen refuses.
		return add_tool_row( savestates ) && add_tool_row( bookmarks ) && add_tool_row( serial );
	}

	// a switch that needs a new game: with savestates that load in a blink, or for runs without them.
	bool SettingsPart::add_savestates_row( ) {
		const setting_info_t row = settings::button_row( settings::instant_savestates_row, settings::savestates_section,
		                                                 "Instant savestates",
		                                                 "Save and load in a blink. Changing it restarts the game." );

		settings::row_tool_t tool{ };
		tool.m_setting     = settings::instant_savestates_row;
		tool.m_labels[ 0 ] = "Restart to change";
		tool.m_state       = settings_callback< &SettingsPart::instant_savestates >;
		tool.m_shown       = settings_callback< &SettingsPart::can_restart >;
		tool.m_act         = settings_callback< &SettingsPart::restart_savestates >;

		// a key on the row never restarts the game.
		tool.m_button_only = true;

		return find_or_add( m_client->config( ), row ) != invalid_setting && add_tool_row( tool );
	}

	bool SettingsPart::instant_savestates( ) const {
		return m_client->loading( ).m_instant_session;
	}

	bool SettingsPart::can_restart( ) const {
		return m_client->loading( ).can_restart( );
	}

	void SettingsPart::restart_savestates( std::int32_t ) {
		m_client->loading( ).restart_game( !instant_savestates( ) );
	}

	// the Session settings panel sets its buttons (settings::SessionPanel).
	bool SettingsPart::add_editors_row( ) {
		const setting_info_t row = settings::button_row( settings::editors_row, settings::tools_section, "Editors",
		                                                 "Move split triggers and viewsnaps in the world." );

		return find_or_add( m_client->config( ), row ) != invalid_setting;
	}

	bool SettingsPart::restart_segment( ) {
		m_client->tools( ).m_practice_tools.action( "restart_segment" );
		return true;
	}

	void SettingsPart::toggle_noclip( std::int32_t ) {
		m_client->tools( ).m_practice_tools.action( "noclip" );
	}

	void SettingsPart::toggle_timescale( std::int32_t ) {
		m_client->tools( ).m_practice_tools.action( "timescale" );
	}

	void SettingsPart::toggle_split_loop( std::int32_t ) {
		m_client->tools( ).m_practice_tools.action( "loop_splits" );
	}

	void SettingsPart::toggle_bookmark_loop( std::int32_t ) {
		m_client->tools( ).m_practice_tools.action( "loop_bookmarks" );
	}

	void SettingsPart::savestate_action( std::int32_t action ) {
		m_client->tools( ).m_practice_tools.action( action == 0 ? "save_savestate" : "load_savestate" );
	}

	void SettingsPart::bookmark_action( std::int32_t action ) {
		m_client->tools( ).m_practice_tools.action( action == 0 ? "save_bookmark" : "load_bookmark" );
	}

	void SettingsPart::set_slot_serial( std::int32_t ) {
		m_client->tools( ).m_practice_tools.action( "slot_serial" );
	}

	bool SettingsPart::partner_plays( ) const {
		const recorded_partner::RecordedPartner& partner = m_client->coop( ).m_recorded_partner;

		return partner.session( ) || partner.armed( );
	}

	// on starts this coop chamber again with a partner, as the Practice screen does.
	void SettingsPart::toggle_partner( std::int32_t ) {
		// off stops the one that plays.
		if( partner_plays( ) ) {
			m_client->coop( ).m_recorded_partner.stop( );
			return;
		}

		// only a coop chamber with a board run has one.
		const char* map = m_client->game_state( ).m_map;

		if( !cm::coop_map( map ) || !m_client->coop( ).start_partner( map ) )
			m_client->ui( ).toast( "A recorded partner plays in a coop chamber with a board run", toast_t::info );
	}

	// -- the menus' sounds --

	// the UI asks for them as it is used, and the game thread plays them through the engine.
	void SettingsPart::install_menu_sounds( ) {
		UiSounds&  sounds    = UiBackend::instance( ).sounds( );
		const bool installed = m_menu_sounds.install( m_client->config( ), sounds );

		m_client->require( installed, "menu sounds: their settings couldn't be added" );

		sounds.set_player( settings_callback< &SettingsPart::play_menu_sound >, m_client );
	}

	void SettingsPart::play_menu_sound( ui_sound_t sound, const char* file, float volume ) {
		EngineBridge& engine = m_client->game( ).m_engine;
		const bool    played = engine.play_ui_sound( file, volume );

		// a game test reads the sounds from the console log.
		if( !m_client->test_mode( ) )
			return;

		const char* problem = "";

		if( !played )
			problem = ", not played: no engine sound interface";
		else if( !engine.ui_sound_plays_paused( ) )
			problem = ", held while paused: no UI sound mark";

		console_detail( "[p2sr] ui sound %s: %s at %.2f%s\n", ui_sound_name( sound ), file, volume, problem );
	}

	// -- the game's own options --

	// rows of Settings' pages, and Keys & mouse. their values are the game's cvars and binds, changed through console
	// commands as the stock menu does; the game writes its config itself.
	void SettingsPart::install_game_options( ) {
		const bool installed = m_game_options.install( game_option_sources( ), m_client->ui( ), m_settings );

		m_client->require( installed, "the game's options couldn't start: the UI refused their document or data" );

		// Your keys' Go to opens the Settings row or the custom action behind a key.
		game_options::owners_t owners{ };
		owners.m_setting = member_callback< &Client::config, &Config::find >;
		owners.m_context = m_client;

		// the custom actions are the page's last section.
		owners.m_action_entries = custom_actions_callback< &custom_actions::CustomActionsPage::search_entries >;
		owners.m_show_action    = custom_actions_callback< &custom_actions::CustomActionsPage::show_action >;
		owners.m_actions_opened = custom_actions_callback< &custom_actions::CustomActionsPage::refresh >;
		owners.m_actions_escape = custom_actions_callback< &custom_actions::CustomActionsPage::escape >;

		m_game_options.set_owners( owners );
	}

	game_options::sources_t SettingsPart::game_option_sources( ) const {
		game_options::sources_t sources{ };
		sources.m_context = m_client;

		// the game's variables, binds and video mode.
		sources.m_variable   = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_command    = member_callback< &Client::run_command >;
		sources.m_binding    = engine_callback< &EngineBridge::key_binding >;
		sources.m_video_mode = settings_callback< &SettingsPart::video_mode >;
		sources.m_changed    = settings_callback< &SettingsPart::option_changed >;

		// the binds of the client's own Settings rows.
		sources.m_setting_text    = settings_callback< &SettingsPart::setting_text >;
		sources.m_setting_section = settings_callback< &SettingsPart::setting_section >;

		// the player's custom actions get a key row each, and their "Key does..." steps join Your keys.
		sources.m_custom_action = settings_callback< &SettingsPart::custom_action_at >;
		sources.m_key_remap     = settings_callback< &SettingsPart::key_remap_at >;
		sources.m_remap_key     = settings_callback< &SettingsPart::move_key_remap >;

		return sources;
	}

	bool SettingsPart::video_mode( game_options::video_mode_t& mode ) const {
		const EngineBridge& engine = m_client->game( ).m_engine;
		bool                windowed{ };
		bool                borderless{ };

		// does the material system know it?
		if( engine.video_mode( mode.m_width, mode.m_height, windowed, borderless ) ) {
			if( !windowed )
				mode.m_display = game_options::display_mode_t::fullscreen;
			else if( borderless )
				mode.m_display = game_options::display_mode_t::borderless;
			else
				mode.m_display = game_options::display_mode_t::windowed;

			return true;
		}

		// without it (p2sr_status says why), the screen's size.
		view_matrix_t matrix{ };
		float         width{ };
		float         height{ };

		if( !engine.view( matrix, width, height ) )
			return false;

		mode.m_width   = static_cast< std::int32_t >( width );
		mode.m_height  = static_cast< std::int32_t >( height );
		mode.m_display = game_options::display_mode_t::unknown;

		return true;
	}

	// a Settings row's binds show its label and description.
	bool SettingsPart::setting_text( const char* setting, const char*& label, const char*& description ) const {
		const Config&         config = m_client->config( );
		const setting_info_t* info   = config.info( config.find( setting ) );

		if( !info )
			return false;

		label       = info->m_label;
		description = info->m_description;

		return true;
	}

	// the section that holds the row, as its heading says it, for Your keys.
	const char* SettingsPart::setting_section( const char* setting ) const {
		const Config&         config = m_client->config( );
		const setting_info_t* info   = config.info( config.find( setting ) );

		return info ? settings::section_label( settings::shown_section( *info ) ) : nullptr;
	}

	// -- the custom actions, on Keys & mouse --

	// the action's bind command and its name; false past the last.
	bool SettingsPart::custom_action_at( std::size_t index, char* command, std::size_t command_size, char* name,
	                                     std::size_t name_size ) const {
		const std::vector< custom_actions::action_t >& actions = m_custom_actions.actions( );

		if( index >= actions.size( ) )
			return false;

		copy_text( command, command_size, custom_actions::action_bind( actions[ index ].m_id ) );
		copy_text( name, name_size, actions[ index ].m_name );

		return true;
	}

	bool SettingsPart::key_remap_at( std::size_t index, game_options::key_remap_t& remap ) const {
		return game_options::remap_at( m_custom_actions.actions( ), index, remap );
	}

	// no key takes the step away.
	bool SettingsPart::move_key_remap( std::uint32_t action, std::size_t step, std::int32_t code ) {
		if( code == settings::key_none )
			return m_custom_actions.remove_step( action, step );

		return m_custom_actions.set_remap_key( action, step, code );
	}

	void SettingsPart::install_custom_actions_page( ) {
		custom_actions::page_sources_t sources{ };

		// what they work with.
		sources.m_ui      = &m_client->ui( );
		sources.m_actions = &m_custom_actions;
		sources.m_context = m_client;
		sources.m_rows    = settings_callback< &SettingsPart::step_rows >;

		// an action's keys, which are bound on the key map.
		sources.m_keys = settings_callback< &SettingsPart::key_labels >;
		sources.m_capture =
		    settings_callback< &SettingsPart::m_game_options, &game_options::GameOptionsScreen::capture_setting_bind >;
		sources.m_unbind =
		    settings_callback< &SettingsPart::m_game_options, &game_options::GameOptionsScreen::clear_setting_bind >;

		const bool installed = m_custom_actions_page.install( sources );

		m_client->require( installed, "the custom actions couldn't show: the UI refused their data" );
	}

	// every row a step can set, with the game's values read again.
	std::vector< custom_actions::step_row_t > SettingsPart::step_rows( ) {
		m_game_options.model( ).refresh( );

		return custom_actions::step_rows( m_client->config( ), m_game_options.model( ) );
	}

	std::string SettingsPart::key_labels( const char* command ) {
		return m_game_options.model( ).key_labels_of( command );
	}

	// -- About, and the update check --

	void SettingsPart::install_about( ) {
		const bool        has_settings  = m_client->feature_available( feature_t::settings_screen );
		const std::string client_folder = Client::core_folder( );

		if( has_settings ) {
			const bool installed = m_about.install( m_client->config( ), m_settings, version( ),
			                                        client_folder.c_str( ) );

			m_client->require( installed, "the rows about the client couldn't be added" );
		}

		update_check::UpdateCheck::sources_t sources{ };

		// it asks at every start on the leaderboard's worker, and answers with a toast and About's line.
		sources.m_leaderboard = &m_client->menus( ).m_leaderboard;
		sources.m_events      = &m_client->events( );
		sources.m_config      = &m_client->config( );
		sources.m_ui          = &m_client->ui( );
		sources.m_about       = &m_about;
		sources.m_log         = &console_detail_line;

		// a development build never asks: it offers the newest release on the Updates heading.
		sources.m_settings = has_settings ? &m_settings : nullptr;

		// this client: its version, when it started, and where an update is staged.
		sources.m_version       = version( );
		sources.m_now           = unix_time( );
		sources.m_test_mode     = m_client->test_mode( );
		sources.m_user_data     = m_client->user_data( ).c_str( );
		sources.m_client_folder = client_folder.c_str( );

		// the package of the OS this library was built for.
		const auto        library = os::module_containing( reinterpret_cast< const void* >( &Client::core_folder ) );
		const std::string path    = os::module_path( library );
		sources.m_package         = &update_check::package_for( path );

		const bool installed = m_update_check.install( sources );

		m_client->require(
		    installed,
		    "the update check couldn't start: the board worker isn't running or its setting couldn't be added" );
	}

	// -- loading ahead --

	// the first visit to a page would otherwise wait for its document, up to 450 ms in the game.
	void SettingsPart::install_preload( ) {
		if( !m_client->feature_available( feature_t::settings_screen ) )
			return;

		const bool listens = m_client->events( ).add_listener< frame_event_t >( &preload_frame, m_client );

		m_client->require( listens, "Settings' pages load when first opened: no room for their frame listener" );
	}

	void SettingsPart::preload_frame( void* client, const frame_event_t& ) {
		static_cast< Client* >( client )->settings( ).preload_pages( );
	}

	void SettingsPart::preload_pages( ) {
		// wait for the main menu: the UI loads them while it sits still.
		const bool has_menu = m_client->feature_available( feature_t::main_menu );

		if( has_menu && !m_client->menus( ).m_menu.showing( ) )
			return;

		m_client->events( ).remove_listener< frame_event_t >( &preload_frame, m_client );

		// the game's options are read before the pages load, from the game's values, which are there by now.
		m_game_options.fill( );

		// the screen, then each page.
		UiBackend& backend = UiBackend::instance( );
		backend.preload( settings::SettingsScreen::screen_id );

		for( std::size_t index = 0; index < m_settings.page_count( ); ++index )
			backend.preload( m_settings.pages( )[ index ].m_screen );
	}
}
