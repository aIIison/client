// what ui_sandbox opens at the start: the screen the options ask for, over the sample data, and its callbacks.
#include "sandbox_common.h"

#include "config_file.h"
#include "hud/crosshair.h"
#include "os.h"
#include "sample_settings.h"
#include "text.h"
#include "ui_backend.h"
#include "ui_bind.h"
#include "update_check/update_check.h"
#include "version.h"

#include <cstdio>
#include <filesystem>
#include <iterator>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// the release a development build offers in the sample.
		constexpr const char* sample_offer{ "0.5.0-beta.2" };

		// false for no such setting, or one that can't have this value.
		bool set_from_text( Config& config, const std::string& name, const std::string& value ) {
			const setting_id_t    setting = config.find( name.c_str( ) );
			const setting_info_t* info    = config.info( setting );
			if( !info )
				return false;

			if( config.set_text( setting, value.c_str( ) ) )
				return true;

			double number{ };
			if( !parse_config_number( info->m_type, value, number ) )
				return false;

			if( info->m_type == setting_type_t::toggle )
				return config.set_toggle( setting, number != 0.0 );

			if( info->m_type == setting_type_t::decimal )
				return config.set_decimal( setting, static_cast< float >( number ) );

			return config.set_integer( setting, static_cast< std::int32_t >( number ) );
		}
	}

	bool Sandbox::start( IDirect3DDevice9* device, void* window ) {
		// the same order each time, so shots can be compared.
		constexpr std::uint32_t seed = 1;

		// before the UI starts, nothing waits for a picture.
		m_pictures.start( seed );
		m_pictures.next( );

		if( !attach_ui( device, window ) )
			return false;

		m_device = device;
		bind_sample_model( );
		start_screen( );
		add_extras( );
		show_start_toasts( );
		m_start = std::chrono::steady_clock::now( );

		return true;
	}

	bool Sandbox::attach_ui( IDirect3DDevice9* device, void* window ) {
		// the documents and the theme are copied next to the executable.
		const std::string executable = os::executable_path( );
		const std::string folder     = folder_of( executable );
		const std::string ui         = ( folder.empty( ) ? std::string{ "." } : folder ) + "/ui";

		// --record: the UI's clock moves with the frames from the start.
		if( !m_options.m_record.empty( ) ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( m_options.m_record ), error );
		}

		if( m_options.steps( ) )
			set_ui_clock( &record_clock );

		// read the script before anything shows.
		std::string wrong;

		if( !m_options.m_timeline.empty( ) && !m_timeline.load( m_options.m_timeline, wrong ) ) {
			std::printf( "--timeline: %s\n", wrong.c_str( ) );
			return false;
		}

		m_cursor_shown = m_timeline.moves_pointer( );

		// start RmlUi on the device, its log on ours.
		UiBackend& backend = UiBackend::instance( );
		UiBackend::set_log_sink( []( const char* line ) { std::fputs( line, stdout ); } );

		if( !backend.attach( device, m_options.m_hidden ? nullptr : window, ui.c_str( ) ) ) {
			std::printf( "RmlUi couldn't start\n" );
			return false;
		}

		// the menus' sounds go to the log: what plays, from which file, how loud.
		if( !m_menu_sounds.install( m_config, backend.sounds( ) ) ) {
			std::printf( "the menu sounds' settings couldn't be added\n" );
			return false;
		}

		backend.sounds( ).set_player(
		    []( void*, ui_sound_t sound, const char* file, float volume ) {
			    std::printf( "[p2sr] ui sound %s: %s at %.2f\n", ui_sound_name( sound ), file, volume );
		    },
		    nullptr );

		return true;
	}

	void Sandbox::bind_sample_model( ) {
		m_model = m_ui.create_model( "sandbox" );

		const ui_field_t row_fields[]{
		    { "name", ui_value_t::text, offsetof( row_t, m_name ), sizeof( row_t::m_name ) },
		    { "value", ui_value_t::integer, offsetof( row_t, m_value ), 0 },
		    { "on", ui_value_t::toggle, offsetof( row_t, m_on ), 0 },
		};

		model_binder_t bind{ m_ui, m_model, this };
		bind.value( "time", m_time );
		bind.value( "frames", m_frames );
		bind.list( "rows", row_fields, m_rows, m_row_count );
	}

	// -- the screen --

	// the first of the options that names a screen wins.
	void Sandbox::start_screen( ) {
		// the screens with the profile box in their top bar. a map's end can have the Workshop page behind it.
		if( m_options.m_cm || m_options.m_fullgame_menu || m_options.m_practice || m_options.m_demos ||
		    m_options.m_pause || m_options.m_in_map || m_options.m_coop_lobby || !m_options.m_workshop.empty( ) ||
		    m_options.m_workshop_finish || !m_options.m_partner.empty( ) )
			start_player( );

		// one screen: the first the options ask for, else the document.
		if( m_options.m_hud )
			start_hud( );
		else if( m_options.m_menu )
			start_menu( );
		else if( m_options.m_mods )
			start_mods( );
		else if( m_options.m_cm )
			start_cm( );
		else if( m_options.m_fullgame_menu ) {
			if( !m_fullgame_menu.start( m_options.m_badge, m_options.m_stats ) )
				std::printf( "the Full game screen couldn't start\n" );
		}
		else if( !m_options.m_partner.empty( ) ) {
			if( !m_partner.start( m_options.m_partner ) )
				std::printf( "the partner screen couldn't start\n" );
		}
		else if( m_options.m_practice ) {
			if( !m_practice.start( m_options.m_badge, m_options.m_practice_partner, m_options.m_practice_takeover ) )
				std::printf( "the Practice screen couldn't start\n" );
		}
		else if( m_options.m_demos ) {
			if( !m_demos.start( m_options.m_badge ) )
				std::printf( "the Demos screen couldn't start\n" );
		}
		else if( !m_options.m_workshop.empty( ) ) {
			if( !m_workshop.start( m_options.m_badge, m_options.m_workshop ) )
				std::printf( "the Workshop page couldn't start\n" );
		}
		else if( m_options.m_custom_actions )
			start_custom_actions( );
		else if( m_options.m_viewsnaps )
			start_viewsnaps( );
		else if( m_options.m_triggers )
			start_triggers( );
		else if( m_options.m_session )
			start_session( );
		else if( m_options.m_pause )
			start_pause( );
		else if( m_options.m_loading )
			start_loading( );
		else if( m_options.m_cm_finish ) {
			if( !m_cm_finish.start( m_options.m_cm_finish_state ) )
				std::printf( "the run-finished panel couldn't start\n" );
		}
		else if( m_options.m_workshop_finish ) {
			if( !m_workshop_finish.start( m_options.m_workshop_finish_state ) )
				std::printf( "the panel at a workshop map's end couldn't start\n" );
		}
		else if( m_options.m_coop_lobby ) {
			if( !m_coop_lobby.start( m_options.m_coop_lobby_screen ) )
				std::printf( "the coop lobby couldn't start\n" );
		}
		else if( m_options.m_console ) {
			if( !m_console.start( m_options.m_console_state ) )
				std::printf( "the console couldn't start\n" );
		}
		else if( m_options.m_chat ) {
			if( !m_chat.start( m_options.m_chat_state.empty( ) ? "feed" : m_options.m_chat_state ) )
				std::printf( "the chat couldn't start\n" );
		}
		else if( m_options.m_settings )
			start_settings( );
		else
			start_document( );
	}

	void Sandbox::start_hud( ) {
		if( !m_hud.start( m_options.m_badge, m_options.m_hud_coop, m_options.m_hud_long, m_options.m_compare,
		                  m_options.m_hud_layout ) )
			std::printf( "the HUD couldn't start\n" );
		else if( !m_hud.add_elements( m_options.m_hud_elements ) )
			std::printf( "a --hud-element couldn't join the HUD\n" );
		else if( !m_hud.set_options( m_options.m_hud_options ) )
			std::printf( "a --hud-option names no element, option or value\n" );
		else if( m_options.m_hud_editor && !m_hud.edit( m_options.m_hud_editor_state ) )
			std::printf( "the HUD layout editor couldn't start\n" );
	}

	void Sandbox::start_player( ) {
		if( !m_player.start( m_options.m_player ) )
			std::printf( "the player card couldn't start\n" );
	}

	void Sandbox::start_menu( ) {
		add_sample_settings( m_config );
		start_player( );

		const bool started = m_settings.install( ) && m_menu.start( m_options.m_badge, m_player.card( ),
		                                                            m_pictures, m_options.m_invite );
		if( !started )
			std::printf( "the main menu couldn't start\n" );
		else if( m_options.m_checklist && !m_menu.open_checklist( m_options.m_checklist_state ) )
			std::printf( "the runner checklist couldn't start\n" );
	}

	void Sandbox::start_mods( ) {
		add_sample_settings( m_config );

		if( !m_settings.install( ) || !m_modpacks.start( ) || !m_mods.start( m_options.m_mods_view ) )
			std::printf( "the Mods page couldn't start\n" );
	}

	void Sandbox::start_cm( ) {
		if( !m_cm.start( m_options.m_badge, m_options.m_cm_imported, m_options.m_stats, m_options.m_cm_long,
		                 m_options.m_cm_loading, m_options.m_cm_board, m_options.m_cm_play ) )
			std::printf( "the challenge mode browser couldn't start\n" );
		else if( m_options.m_chapter > 0 )
			m_cm.show_chapter( static_cast< std::size_t >( m_options.m_chapter - 1 ) );
	}

	void Sandbox::start_custom_actions( ) {
		add_sample_settings( m_config );

		const bool pages = m_settings.install( ) && m_custom_actions.prepare( ) && m_game_options.start( );

		if( !pages || !m_custom_actions.start( m_options.m_custom_actions_state ) )
			std::printf( "the custom actions couldn't start\n" );
	}

	void Sandbox::start_viewsnaps( ) {
		add_sample_settings( m_config );

		if( m_options.m_viewsnaps_state.rfind( "page", 0 ) == 0 && !m_settings.install( ) )
			std::printf( "the settings screen couldn't start\n" );

		if( !m_viewsnaps.start( m_options.m_viewsnaps_state ) )
			std::printf( "the viewsnap route editor couldn't start\n" );
	}

	void Sandbox::start_triggers( ) {
		add_sample_settings( m_config );

		if( !m_settings.install( ) || !m_triggers.start( m_options.m_triggers_screen ) )
			std::printf( "the Split triggers page or the trigger editor couldn't start\n" );
	}

	void Sandbox::start_pause( ) {
		if( !m_pause.start( m_options.m_badge, m_options.m_preflight, m_options.m_invite, m_options.m_pause_state ) )
			std::printf( "the pause menu couldn't start\n" );
		else if( m_options.m_pause_chambers )
			m_pause.show_chambers( m_options.m_chapter > 0 ? m_options.m_chapter - 1 : 0 );
	}

	void Sandbox::start_loading( ) {
		bool started{ };

		if( !m_options.m_switching.empty( ) )
			started = m_loading.start_switching( m_options.m_switching == "instant" );

		else if( !m_options.m_boot.empty( ) )
			started = m_loading.start_boot( m_options.m_boot );

		else
			started = m_loading.start( m_options.m_badge, m_options.m_loading_fullgame, m_options.m_loading_hung,
			                           m_options.m_loading_picture );

		if( !started )
			std::printf( "the loading screen couldn't start\n" );
	}

	void Sandbox::start_document( ) {
		m_ui.add_screen( "document", m_options.m_document.c_str( ) );
		m_ui.open( "document" );
		m_ui.toast( "ui_sandbox: fake data model 'sandbox' (time, frames, rows)", toast_t::info );
	}

	// -- the Session settings panel --

	// over the feature rows and the sample settings, with the row menus the client gives them.
	void Sandbox::start_session( ) {
		m_feature_settings.use_session( &m_session_rows );
		m_settings.set_session( &m_session_rows );

		// --badge no-instant or instant-practice: a game started without instant savestates.
		const bool no_savestates = m_options.m_badge == "no-instant" || m_options.m_badge == "instant-practice";
		const bool in_chamber    = m_options.m_session_place != "fullgame" && m_options.m_session_place != "story";
		add_sample_feature_settings( m_config, m_feature_settings, m_options.m_session_practice,
		                             m_options.m_all_available, no_savestates, in_chamber );
		add_sample_settings( m_config );

		// --session viewsnaps: Viewsnaps on, its rows under it.
		if( m_options.m_session_place == "viewsnaps" )
			m_config.set_toggle( m_config.find( "feature_viewsnaps" ), true );

		use_feature_rows( );

		// the panel's buttons and where the player is, from the sandbox.
		settings::SessionPanel::sources_t panel{ };
		panel.m_ui             = &m_ui;
		panel.m_events         = &m_pause.events( );
		panel.m_settings       = &m_settings;
		panel.m_context        = this;
		panel.m_edit_triggers  = member_callback< &Sandbox::open_trigger_editor >;
		panel.m_edit_viewsnaps = member_callback< &Sandbox::open_viewsnap_editor >;
		panel.m_run_mode       = member_callback< &Sandbox::session_run_mode >;
		panel.m_practice       = member_callback< &Sandbox::switch_session_practice >;
		panel.m_where          = member_callback< &Sandbox::session_place >;

		// the menu under it.
		m_pause.use_panel( m_session );

		if( !m_pause.start( m_options.m_badge, false, false ) )
			std::printf( "the pause menu couldn't start\n" );

		add_sample_tool_rows( m_settings );

		if( !m_settings.install( ) || !m_session.install( panel ) || !m_session.open( ) )
			std::printf( "the Session settings panel couldn't start\n" );
	}

	bool Sandbox::open_trigger_editor( ) {
		m_ui.toast( "The trigger editor would open for this map", toast_t::success );
		return true;
	}

	bool Sandbox::open_viewsnap_editor( ) {
		m_ui.toast( "The viewsnap editor would open for this map", toast_t::success );
		return true;
	}

	bool Sandbox::session_run_mode( ) const {
		return !m_options.m_session_practice && !m_session_switched;
	}

	// Switch to Practice: the mode changes at once, the panel stays.
	void Sandbox::switch_session_practice( ) {
		m_session_switched = true;
		set_sample_practice( true );
	}

	// --session ... partner: a coop chamber; story: one out of challenge mode; host: one hosted online.
	void Sandbox::session_place( settings::session_where_t& where ) const {
		const std::string& place = m_options.m_session_place;
		where.m_coop             = place == "partner" || place == "story" || place == "host";
		where.m_coop_chamber     = where.m_coop;
		where.m_hosting          = place == "host";
		where.m_takeover         = place == "takeover";

		if( place == "viewsnaps" )
			copy_text( where.m_map, "sp_a3_crazy_box" );
	}

	// -- the settings screen --

	// every page the game adds to the navigation; the list shows.
	void Sandbox::start_settings( ) {
		// the feature rows first, as the client adds them, so each switch leads its section.
		add_sample_feature_settings( m_config, m_feature_settings, false, m_options.m_all_available );
		add_sample_settings( m_config );
		add_sample_latency_rows( m_config, m_options.m_gpu, m_options.m_gpu_value );

		// the rows' menus, with a few values by place; a bind opens
		// Keys & mouse at its row, waiting for a key.
		use_feature_rows( );

		add_heading_buttons( );
		add_row_buttons( );
		add_import_rows( );
		start_crosshair_preview( );

		// --set: what the player chose; the crosshair's own settings are folded in by now.
		for( const auto& [ name, value ] : m_options.m_set ) {
			if( !set_from_text( m_config, name, value ) )
				std::printf( "--set: %s takes no %s\n", name.c_str( ), value.c_str( ) );
		}

		install_settings_pages( );

		if( m_options.m_sar_import &&
		    !m_sar_import.start( m_options.m_sar_import_state, m_options.m_sar_import_query ) )
			std::printf( "the SAR setup import's review couldn't start\n" );

		show_by_place( );

		// the pages load ahead as in the client (Client::preload_frame).
		m_game_options.fill( );

		for( std::size_t index = 0; index < m_settings.page_count( ); ++index )
			UiBackend::instance( ).preload( m_settings.pages( )[ index ].m_screen );
	}

	void Sandbox::use_feature_rows( ) {
		m_feature_settings.rows_added( );
		m_settings.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &m_feature_settings );
		m_settings.set_heading_state( member_callback< &settings::FeatureSettings::heading_state >, &m_feature_settings );
		use_row_menu( );
	}

	// the headings' buttons the client adds; here they only say what they'd do.
	void Sandbox::add_heading_buttons( ) {
		// --in-map: a map is loaded, so the Crosshair section is locked, and the paused game shows behind Settings.
		if( m_options.m_in_map ) {
			m_feature_settings.set_locked_section( crosshair::section, crosshair::map_lock_note );
			m_settings.set_in_map( []( void* ) { return true; }, nullptr );
			start_pause( );
		}

		// a development build's way back, with the client's labels.
		m_settings.set_heading_button(
		    update_check::UpdateCheck::section,
		    update_check::UpdateCheck::install_label( update_check::dev_install_t::idle, sample_offer ).c_str( ),
		    member_callback< &Sandbox::press_offer >, this );
	}

	// the rows with a button of their own.
	void Sandbox::add_row_buttons( ) {
		add_sample_tool_rows( m_settings );

		settings::row_tool_t layout{ "feature_hud" };
		layout.m_context     = this;
		layout.m_labels[ 0 ] = "Edit layout";
		layout.m_act         = member_callback< &Sandbox::press_edit_layout >;
		layout.m_beside      = true;
		m_settings.set_row_tool( layout );

		// both styles' folder, each with something in it that can't be listed.
		settings::row_tool_t folder{ crosshair::style_setting };
		folder.m_context    = this;
		folder.m_icons[ 0 ] = "folder";
		folder.m_tips[ 0 ]  = "Open pictures folder";
		folder.m_act        = member_callback< &Sandbox::press_open_folder >;
		folder.m_note       = []( void* ) { return "Not listed: dot (1).png (a name can only have A-Z, 0-9, spaces, dots, - and _)"; };
		folder.m_beside     = true;
		m_settings.set_row_tool( folder );

		folder.m_setting = crosshair::quickhud_style_setting;
		folder.m_note    = []( void* ) { return "Not listed: pads (orange_placed.png is missing)"; };
		m_settings.set_row_tool( folder );

		settings::row_tool_t times{ "tool_board_import" };
		times.m_context     = this;
		times.m_labels[ 0 ] = "Import…";
		times.m_act         = member_callback< &Sandbox::press_import_times >;
		m_settings.set_row_tool( times );

		add_sample_account_row( m_settings, m_options.m_board_account );
	}

	void Sandbox::press_edit_layout( std::int32_t ) {
		m_ui.toast( "The game would open the HUD layout editor now", toast_t::success );
	}

	void Sandbox::press_import_times( std::int32_t ) {
		// each press is nine chambers further, up to the last.
		constexpr std::int32_t chambers{ 54 };
		m_imported = m_imported < chambers ? m_imported + 9 : 0;

		if( m_imported == chambers ) {
			m_ui.progress( "", 0.0f );
			m_ui.toast( "Imported from the boards: 54 PBs, 120 golds and 310 PB history entries", toast_t::success );
			return;
		}

		const std::string text = "Importing your times · " + std::to_string( m_imported ) + " / 54 chambers";
		m_ui.progress( text.c_str( ), static_cast< float >( m_imported ) / static_cast< float >( chambers ) );
	}

	void Sandbox::press_open_folder( std::int32_t ) {
		m_ui.toast( "The crosshairs folder would open now", toast_t::info );
	}

	// the first press asks, the second says what the client would do.
	bool Sandbox::press_offer( ) {
		const bool asked = m_offer_step == update_check::dev_install_t::confirming;

		// the first press asks to confirm, the second installs.
		m_offer_step = asked ? update_check::dev_install_t::installing : update_check::dev_install_t::confirming;

		std::string toast = "The client would download and check the package now.";

		// the toast says what that press means.
		if( !asked )
			toast = "Version " + std::string{ sample_offer } +
			        " replaces this development build the next time you start. Press Confirm to download it.";

		m_ui.toast( toast.c_str( ), toast_t::info );

		return m_settings.set_heading_button(
		    update_check::UpdateCheck::section,
		    update_check::UpdateCheck::install_label( m_offer_step, sample_offer ).c_str( ),
		    member_callback< &Sandbox::press_offer >, this );
	}

	// the imports' rows as the client adds them: Import… and, as after an import, Undo with the import's date.
	void Sandbox::add_import_rows( ) {
		settings::row_tool_t checklist{ "tool_checklist" };
		checklist.m_labels[ 0 ] = "Open";
		checklist.m_act         = []( void*, std::int32_t ) {};
		m_settings.set_row_tool( checklist );

		// both imports show as done once, so each row offers Undo.
		settings::row_tool_t import{ "tool_sar_import" };
		import.m_context     = this;
		import.m_labels[ 0 ] = "Import…";
		import.m_labels[ 1 ] = "Undo";
		import.m_act         = member_callback< &Sandbox::press_sar_import >;
		import.m_note        = []( void* ) { return "Imported 2026-12-16 15:05"; };
		m_settings.set_row_tool( import );

		settings::row_tool_t livesplit{ "livesplit_import" };
		livesplit.m_context     = this;
		livesplit.m_labels[ 0 ] = "Import…";
		livesplit.m_labels[ 1 ] = "Undo";
		livesplit.m_act         = member_callback< &Sandbox::press_livesplit_import >;
		livesplit.m_note        = []( void* ) { return "Imported 2026-12-16 15:12"; };
		m_settings.set_row_tool( livesplit );

		// the crosshair's colours take their opacity digits, as in the game.
		for( const char* colour : { "crosshair_colour", "quickhud_blue", "quickhud_orange" } )
			m_settings.set_colour_alpha( colour, nullptr );
	}

	void Sandbox::press_sar_import( std::int32_t action ) {
		if( action == 0 )
			m_sar_import.start( m_options.m_sar_import_state, m_options.m_sar_import_query );

		else
			m_ui.toast( "The game would undo the SAR setup import now", toast_t::info );
	}

	void Sandbox::press_livesplit_import( std::int32_t action ) {
		const char* said = action == 0 ? "The system's file picker would open now"
		                               : "The game would undo the LiveSplit import now";

		m_ui.toast( said, toast_t::info );
	}

	// false at the first page that couldn't start.
	bool Sandbox::add_settings_pages( ) {
		const std::string folder = folder_of( os::executable_path( ) );

		if( !m_settings.install( ) || !m_custom_actions.prepare( ) || !m_game_options.start( ) )
			return false;

		m_config.set_text( m_config.find( settings::SettingsScreen::favourites_setting ),
		                   "mat_vsync,sensitivity,hud_scale,crosshair_colour,tool_noclip,console_height," );

		if( !m_custom_actions.start( "list" ) || !m_modpacks.start( ) || !m_mods.start( ) )
			return false;

		return m_viewsnaps.start( "page" ) && m_triggers.start( "page" ) &&
		       m_about.install( m_config, m_settings, version( ), folder.c_str( ) ) && m_settings.show( -1 );
	}

	// every page the client adds, in its order.
	void Sandbox::install_settings_pages( ) {
		if( !add_settings_pages( ) )
			std::printf( "the settings screen couldn't start\n" );

		else if( !m_options.m_settings_section.empty( ) &&
		         !show_settings( m_options.m_settings_section, m_options.m_settings_subsection ) )
			std::printf( "no settings page or section %s\n", m_options.m_settings_section.c_str( ) );
	}

	// the real Crosshair feature over the sample rows, which builds the preview beside them.
	void Sandbox::start_crosshair_preview( ) {
		// the preview reads the sandbox's config and draws its own crosshair.
		crosshair::crosshair_sources_t sources{ };
		sources.m_events        = &m_crosshair_events;
		sources.m_config        = &m_config;
		sources.m_draw          = &m_crosshair_draw;
		sources.m_portal_gun    = []( void*, std::int32_t, crosshair::quickhud_state_t& ) { return false; };
		sources.m_window_height = member_callback< &Sandbox::window_height >;
		sources.m_set_preview   = member_callback< &Sandbox::set_crosshair_preview >;
		sources.m_context       = this;
		sources.m_ui            = &m_ui;

		// --scaling: smooth or point.
		if( !m_options.m_scaling.empty( ) &&
		    !m_config.set_text( m_config.find( crosshair::scaling_setting ), m_options.m_scaling.c_str( ) ) )
			std::printf( "--scaling takes no %s\n", m_options.m_scaling.c_str( ) );

		if( !m_crosshair.install( sources ) )
			std::printf( "the Crosshair feature couldn't start\n" );
	}

	float Sandbox::window_height( ) const {
		return static_cast< float >( m_options.m_height );
	}

	void Sandbox::set_crosshair_preview( const char* source, std::int32_t width ) {
		m_settings.set_preview( source, width );
	}

	// -- row menus and values by place --

	void Sandbox::use_row_menu( ) {
		settings::RowMenu::source_t row_menu{ };

		// a row's menu, as the client offers it.
		row_menu.m_context    = this;
		row_menu.m_offers     = member_callback< &Sandbox::row_offers >;
		row_menu.m_place      = member_callback< &Sandbox::place_label >;
		row_menu.m_edit_place = member_callback< &Sandbox::edit_place >;
		row_menu.m_bind       = member_callback< &Sandbox::bind_row >;
		row_menu.m_favourite  = member_callback< &Sandbox::turn_favourite >;
		m_settings.set_row_menu( member_callback< &settings::FeatureSettings::row_menu >, &m_feature_settings, row_menu );

		// the editor of a setting's per-place values.
		settings::PlaceEditor::source_t places{ };
		places.m_context    = &m_feature_settings;
		places.m_places     = member_callback< &settings::FeatureSettings::places >;
		places.m_set_places = member_callback< &settings::FeatureSettings::set_places >;
		m_settings.places( ).set_source( places );
	}

	std::uint32_t Sandbox::row_offers( setting_id_t row ) const {
		return m_settings.model( ).offers( row );
	}

	void Sandbox::turn_favourite( setting_id_t row ) {
		m_settings.turn_favourite( row );
	}

	bool Sandbox::place_label( setting_id_t row, std::size_t index, char* label, std::size_t size ) const {
		const setting_id_t setting = m_settings.model( ).place_setting( row );
		return settings::place_item( m_feature_settings.places( setting ), *m_config.info( setting ), index, label,
		                             size );
	}

	void Sandbox::edit_place( setting_id_t row, std::int32_t index ) {
		m_settings.places( ).open( m_settings.model( ).place_setting( row ), index );
	}

	void Sandbox::bind_row( setting_id_t setting, settings::bind_kind_t kind ) {
		const setting_info_t* info = m_config.info( setting );

		if( settings::number_bind( kind ) )
			m_settings.edit_values( setting, kind );

		else if( m_options.m_session )
			m_ui.toast( "Keys & mouse would wait for a key now", toast_t::info );

		else if( info )
			m_game_options.capture_setting_bind( settings::setting_bind( kind, info->m_name ).c_str( ) );
	}

	// the rows' values by place: Console's two numbers, and the PB ghost on only as the orange player in coop.
	void Sandbox::show_by_place( ) {
		namespace only_in                      = settings::only_in;
		const setting_id_t               lines = m_config.find( "console_notify_lines" );
		const std::vector< std::string > maps{ "sp_a1_intro3", "sp_a1_intro4", "sp_a2_laser_intro" };

		// made-up exceptions for a few settings.
		m_feature_settings.set_places( lines, { settings::exception_t{ { only_in::challenge_mode, {} }, 4.0 },
		                                        settings::exception_t{ { only_in::anywhere, maps }, 8.0 } } );
		m_feature_settings.set_places( m_config.find( "console_height" ),
		                               { settings::exception_t{ { only_in::practice, { "sp_a2_bts6" } }, 60.0 } } );
		m_feature_settings.set_places( m_config.find( "feature_pb_ghost" ),
		                               { settings::exception_t{ { only_in::coop | only_in::orange, {} }, 1.0 } } );

		// and the state asked for.
		if( m_options.m_by_place == "editor" )
			m_settings.places( ).open( lines, 0 );
		else if( m_options.m_by_place == "maps" )
			m_settings.places( ).open( lines, 1 );
		else if( m_options.m_by_place == "new" )
			m_settings.places( ).open( lines, -1 );
		else if( m_options.m_by_place == "filter" )
			m_settings.set_by_place( true );

		// the map list opens over the editor.
		if( m_options.m_by_place == "maps" )
			m_settings.places( ).open_maps( );
	}
}
