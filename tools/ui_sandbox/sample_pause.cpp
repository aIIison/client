#include "sample_pause.h"

#include "../../tests/private_member.h"
#include "callback.h"
#include "sandbox_common.h"
#include "text.h"

#include <cstdio>

namespace p2sr::sandbox {
	namespace {
		// the made-up setup's badge, as run mode works it out.
		run_mode::badge_t setup_badge( run_mode_t mode, const feature_values_t& values, bool mods, bool modpacks,
		                               bool cheats, bool plugins, bool development_build, const std::string& state ) {
			feature_flags_t available{ };
			available.fill( true );
			run_mode::game_setup_t game{ };
			game.m_cheats             = cheats;
			game.m_plugins            = plugins;
			game.m_development_build  = development_build;
			game.m_instant_savestates = state == "all" || state == "instant";
			game.m_restart_possible   = true;

			return run_mode::make_badge( mode, values, available, mods, modpacks, game );
		}

		// the picked chamber's.
		cm::ChamberPanel pause::PauseScreen::* g_panel{ };
	}

	SamplePause::SamplePause( Client& client, tests::FakeGame& game )
	    : m_client( client ), m_state( game.m_state ), m_chambers( client, game ) {
	}

	SamplePause::~SamplePause( ) {
		g_badge_click = { };

		// the panel listens to the menu's events.
		if( m_panel )
			m_panel->remove( );

		m_preflight.remove( );
		m_screen.remove( );
	}

	void SamplePause::say( const char* text ) {
		m_ui.toast( text, toast_t::success );
	}

	// the host of a challenge mode session whose partner runs the client:
	// the swap's own view, with every action there and nothing done.
	void SamplePause::start_swap( bool partner_in_map ) {
		// every action succeeds and does nothing.
		coop::swap_actions_t actions{ };
		actions.m_context  = this;
		actions.m_send     = []( void*, const char* ) { return true; };
		actions.m_post     = []( void*, const char* ) { return true; };
		actions.m_read     = []( void* ) { return "0"; };
		actions.m_steam_id = []( void* ) { return std::uint64_t{ 76561198000000001ull }; };
		actions.m_leave    = []( void* ) { return true; };
		actions.m_host     = []( void*, const char*, lobby_mode_t ) { return true; };
		actions.m_invite   = []( void*, std::uint64_t ) { return true; };
		actions.m_join     = []( void*, std::uint64_t ) { return true; };
		actions.m_invites  = []( void*, lobby_invite_t*, std::size_t ) { return std::size_t{ }; };
		m_swap.set_actions( actions );

		// this player hosting.
		m_lobby           = { };
		m_lobby.m_role    = lobby_role_t::host;
		m_lobby.m_phase   = lobby_phase_t::game;
		m_lobby.m_lobby   = 9000;
		m_lobby.m_partner = true;
		copy_text( m_lobby.m_partner_name, "Partner" );
		copy_text( m_lobby.m_map, m_state.m_map );
		copy_text( m_lobby.m_mode, "coop_challenge" );

		// what the swap would see this frame.
		coop::swap_frame_t frame{ };
		frame.m_role            = coop_role_t::host;
		frame.m_partner         = coop_partner_t::p2sr;
		frame.m_protocol        = coop::swap_protocol;
		frame.m_linked          = true;
		frame.m_partner_present = partner_in_map;
		frame.m_map             = m_state.m_map;
		frame.m_lobby           = &m_lobby;
		m_swap.frame( frame );
	}

	bool SamplePause::start( const std::string& badge, bool preflight, bool invite, const std::string& state ) {
		if( !m_chambers.start( ) )
			return false;

		// what the menu is open over.
		const bool hub  = state == "hub";
		const bool swap = hub || state == "swap" || state == "swap-off";
		copy_text( m_state.m_map, swap ? "mp_coop_doors" : "sp_a1_intro2" );
		m_state.m_challenge_mode = !hub;
		m_state.m_demo_playback  = state == "demo";

		// a swap needs its own frame of the lobby.
		if( swap )
			m_state.m_coop_role = coop_role_t::host;

		read_badge_setup( badge, preflight );

		if( swap )
			start_swap( state != "swap-off" );

		if( invite )
			sample_invite( m_invite );

		if( !install_screen( swap ) || !m_chambers.install_check( ) )
			return false;

		// the badge opens the check.
		g_badge_click = { member_callback< &SamplePause::open_preflight >, this };

		// the mode, then the badge the menu shows.
		m_client.apply_mode( sample_mode( m_badge ) );
		show_badge( );

		return m_screen.open( ) && ( !preflight || m_preflight.open( ) );
	}

	// the --badge state is the setup the pre-run check reads and fixes:
	// "all" has something on every line.
	void SamplePause::read_badge_setup( const std::string& badge, bool preflight ) {
		m_badge = badge.empty( ) && preflight ? "all" : badge;

		// which parts of the setup are dirty.
		const bool all      = m_badge == "all";
		m_cheats            = all || m_badge == "cheats";
		m_plugins           = all || m_badge == "plugins";
		m_development_build = all || m_badge == "devbuild";
		m_mods              = all || m_badge == "mods" || m_badge == "both";
		m_modpacks          = all || m_badge == "modpacks";
		m_client.features( )[ static_cast< std::size_t >( row_named( "no_viewmodel_shadow" ) ) ] =
		    all || m_badge == "fixes" || m_badge == "both" ? 1 : 0;
	}

	// the menu, each of its actions saying what the game would do.
	bool SamplePause::install_screen( bool swap ) {
		// the menu's entries go to the members below.
		pause::pause_actions_t actions{ };
		actions.m_context          = this;
		actions.m_resume           = member_callback< &SamplePause::resume >;
		actions.m_restart          = member_callback< &SamplePause::restart >;
		actions.m_settings         = member_callback< &SamplePause::open_settings >;
		actions.m_exit             = member_callback< &SamplePause::exit_map >;
		actions.m_quit             = member_callback< &SamplePause::quit >;
		actions.m_set_mode         = member_callback< &SamplePause::set_mode >;
		actions.m_run_going        = member_callback< &SamplePause::run_going >;
		actions.m_session_settings = member_callback< &SamplePause::session_settings >;
		actions.m_panel_showing    = member_callback< &SamplePause::panel_showing >;
		actions.m_clicked          = member_callback< &SamplePause::clicked >;
		actions.m_load_chamber     = member_callback< &SamplePause::load_chamber >;

		if( swap ) {
			// the swap entries only show when given.
			actions.m_swap_view = member_callback< &SamplePause::swap_view >;
			actions.m_swap      = member_callback< &SamplePause::swap_host >;
		}

		// the chambers' store and boards behind Select chamber.
		pause::PauseScreen::sources_t sources{ };
		sources.m_ui          = &m_ui;
		sources.m_events      = &m_events;
		sources.m_state       = &m_state;
		sources.m_actions     = actions;
		sources.m_store       = &m_chambers.store( );
		sources.m_config      = &m_chambers.config( );
		sources.m_invite_card = &m_invite;

		m_chambers.keep_on( m_screen, pause::PauseScreen::which( ) );
		if( !m_screen.install( sources ) )
			return false;

		m_chambers.draw_pictures( m_screen.*g_panel );
		return true;
	}

	bool SamplePause::resume( ) {
		say( "The game would unpause now (gameui_hide)" );
		return true;
	}

	bool SamplePause::restart( ) {
		say( "The game would unpause and restart the chamber now" );
		return true;
	}

	bool SamplePause::open_settings( ) {
		say( "The settings screen would open over the menu" );
		return true;
	}

	bool SamplePause::exit_map( ) {
		say( "The game would leave the map for the main menu now" );
		return true;
	}

	void SamplePause::quit( ) {
		say( "The game would quit now" );
	}

	void SamplePause::set_mode( run_mode_t mode ) {
		m_client.apply_mode( mode );
		show_badge( );
	}

	// a chamber attempt runs in Run mode, so leaving it asks first.
	bool SamplePause::run_going( ) const {
		return m_client.mode( ) == run_mode_t::run;
	}

	bool SamplePause::session_settings( ) {
		if( m_panel )
			return m_panel->open( );

		say( "The Session settings panel would open over the menu" );
		return true;
	}

	bool SamplePause::panel_showing( ) const {
		return m_panel && m_panel->showing( );
	}

	void SamplePause::clicked( ) {
		if( m_panel )
			m_panel->clicked_outside( );
	}

	bool SamplePause::load_chamber( const char* map ) {
		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "The game would load %s in this session now", map );
		say( text );

		return true;
	}

	void SamplePause::swap_view( coop::swap_view_t& view ) {
		m_swap.view( view );
	}

	bool SamplePause::swap_host( ) {
		say( "Your partner would be asked to press Swap host too" );
		return true;
	}

	void SamplePause::show_badge( ) {
		const run_mode::badge_t shown = setup_badge( m_client.mode( ), m_client.features( ), m_mods, m_modpacks, m_cheats,
		                                             m_plugins, m_development_build, m_badge );
		if( m_chambers.set_badge( shown ) )
			m_screen.set_badge( shown );
	}

	bool SamplePause::open_preflight( ) {
		return m_preflight.open( );
	}

	void SamplePause::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

		// what a fix of the check changed.
		if( m_chambers.say_commands( ) )
			m_cheats = false;

		show_badge( );

		if( reopens( m_screen.showing( ), m_closed_frames ) )
			m_screen.open( );
	}
}

namespace p2sr {
	template struct tests::private_member_t< sandbox::g_panel, &pause::PauseScreen::m_panel >;
}
