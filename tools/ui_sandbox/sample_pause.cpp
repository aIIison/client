#include "sample_pause.h"

#include "sandbox_common.h"
#include "text.h"

#include <cstdio>

namespace p2sr::sandbox {
	namespace {
		// about a second at 60 fps.
		constexpr int reopen_frames = 60;

		// the made-up setup's badge, as run mode works it out.
		run_mode::badge_t setup_badge( run_mode_t mode, const feature_values_t& values, bool mods, bool modpacks, bool cheats, bool plugins, bool development_build, const std::string& state ) {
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
	}

	SamplePause::SamplePause( Ui& ui )
	    : m_ui( ui ), m_chambers( ui ) {
	}

	SamplePause::~SamplePause( ) {
		g_badge_click = { };
		m_preflight.remove( );
		m_screen.remove( );
	}

	void SamplePause::say( void* context, const char* text ) {
		static_cast< SamplePause* >( context )->m_ui.toast( text, toast_t::success );
	}

	// the host of a challenge mode session whose partner runs the client:
	// the swap's own view, with every action there and nothing done.
	void SamplePause::start_swap( bool partner_in_map ) {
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

		m_lobby           = { };
		m_lobby.m_role    = lobby_role_t::host;
		m_lobby.m_phase   = lobby_phase_t::game;
		m_lobby.m_lobby   = 9000;
		m_lobby.m_partner = true;
		copy_text( m_lobby.m_partner_name, "Partner" );
		copy_text( m_lobby.m_map, m_state.m_map );
		copy_text( m_lobby.m_mode, "coop_challenge" );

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

	bool SamplePause::start( const std::string& badge, bool preflight, bool invite, const std::string& swap ) {
		if( !m_chambers.start( m_events ) )
			return false;

		copy_text( m_state.m_map, swap.empty( ) ? "sp_a1_intro2" : "mp_coop_doors" );
		m_state.m_challenge_mode = true;
		if( !swap.empty( ) )
			m_state.m_coop_role = coop_role_t::host;
		m_badge = badge.empty( ) && preflight ? "all" : badge;
		m_mode  = sample_mode( m_badge );
		// the --badge state is the setup the pre-run check reads and fixes:
		// "all" has something on every line.
		const bool all                                                           = m_badge == "all";
		m_cheats                                                                 = all || m_badge == "cheats";
		m_plugins                                                                = all || m_badge == "plugins";
		m_development_build                                                      = all || m_badge == "devbuild";
		m_mods                                                                   = all || m_badge == "mods" || m_badge == "both";
		m_modpacks                                                               = all || m_badge == "modpacks";
		m_values[ static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) ] = all || m_badge == "fixes" || m_badge == "both" ? 1 : 0;

		pause::pause_actions_t actions{ };
		actions.m_context = this;
		actions.m_resume  = []( void* context ) {
            say( context, "The game would unpause now (gameui_hide)" );
            return true;
		};
		actions.m_restart = []( void* context ) {
			say( context, "The game would unpause and restart the chamber now" );
			return true;
		};
		actions.m_settings = []( void* context ) {
			say( context, "The settings screen would open over the menu" );
			return true;
		};
		actions.m_exit = []( void* context ) {
			say( context, "The game would leave the map for the main menu now" );
			return true;
		};
		actions.m_quit = []( void* context ) {
			say( context, "The game would quit now" );
		};
		actions.m_set_mode = []( void* context, run_mode_t mode ) {
			auto& sample  = *static_cast< SamplePause* >( context );
			sample.m_mode = mode;
			sample.m_events.dispatch( mode_changed_event_t{ mode, mode == run_mode_t::run ? run_mode_t::practice : run_mode_t::run } );
			sample.show_badge( );
		};
		// a chamber attempt runs in Run mode, so leaving it asks first.
		actions.m_run_going = []( void* context ) {
			return static_cast< const SamplePause* >( context )->m_mode == run_mode_t::run;
		};
		actions.m_session_settings = []( void* context ) {
			say( context, "The Session settings panel would open over the menu" );
			return true;
		};
		actions.m_load_chamber = []( void* context, const char* map ) {
			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "The game would load %s in this session now", map );
			say( context, text );
			return true;
		};
		if( !swap.empty( ) ) {
			start_swap( swap == "swap" );
			actions.m_swap_view = []( void* context, coop::swap_view_t& view ) {
				static_cast< SamplePause* >( context )->m_swap.view( view );
			};
			actions.m_swap = []( void* context ) {
				say( context, "Your partner would be asked to press Swap host too" );
				return true;
			};
		}
		pause::PauseScreen::sources_t sources{ };
		sources.m_ui              = &m_ui;
		sources.m_events          = &m_events;
		sources.m_state           = &m_state;
		sources.m_actions         = actions;
		sources.m_store           = &m_chambers.store( );
		sources.m_config          = &m_chambers.config( );
		sources.m_chamber_actions = m_chambers.actions( );
		sources.m_invite_card     = &m_invite;
		if( invite )
			sample_invite( m_invite );
		if( !m_screen.install( sources ) || !start_preflight( ) )
			return false;

		if( m_mode == run_mode_t::practice )
			m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
		show_badge( );

		return m_screen.open( ) && ( !preflight || m_preflight.open( ) );
	}

	void SamplePause::show_badge( ) {
		const run_mode::badge_t shown = setup_badge( m_mode, m_values, m_mods, m_modpacks, m_cheats, m_plugins, m_development_build, m_badge );
		m_screen.set_badge( shown );
		m_preflight.refresh( );
	}

	// the badge opens it; each fix changes the setup as the client's would
	// and says what the game would do.
	bool SamplePause::start_preflight( ) {
		preflight::preflight_actions_t actions{ };
		actions.m_context = this;
		actions.m_read    = []( void* context, preflight::setup_t& setup ) {
            const auto& sample = *static_cast< const SamplePause* >( context );
            setup.m_badge      = setup_badge( sample.m_mode, sample.m_values, sample.m_mods, sample.m_modpacks, sample.m_cheats, sample.m_plugins, sample.m_development_build, sample.m_badge );
            setup.m_mode       = sample.m_mode;
            setup.m_values     = sample.m_values;
            setup.m_available.fill( true );
            setup.m_mods_next_off = sample.m_mods_off;
		};
		actions.m_fix = []( void* context, preflight::fix_t fix, feature_t ) {
			auto& sample = *static_cast< SamplePause* >( context );
			switch( fix ) {
			case preflight::fix_t::run_mode:
				sample.m_mode = run_mode_t::run;
				sample.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
				break;
			case preflight::fix_t::restart:
				say( context, "The game would restart without instant savestates now" );
				break;
			case preflight::fix_t::cheats:
				sample.m_cheats = false;
				say( context, "The game would run sv_cheats 0 now" );
				break;
			case preflight::fix_t::feature_off:
				sample.m_values[ static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) ] = 0;
				say( context, "The portal gun would receive shadows again now" );
				break;
			case preflight::fix_t::mods_off:
				sample.m_mods_off = true;
				say( context, "The mods would stay off from the next start" );
				break;
			case preflight::fix_t::modpacks_off:
				sample.m_modpacks = false;
				say( context, "The modpacks would come out now" );
				break;
			default:
				return false;
			}
			sample.show_badge( );
			return true;
		};
		actions.m_paused = []( void* context ) {
			return static_cast< const SamplePause* >( context )->m_screen.showing( );
		};
		g_badge_click = { []( void* context ) {
			                 return static_cast< SamplePause* >( context )->m_preflight.open( );
		                 },
		                  this };
		return m_preflight.install( { &m_ui, &m_events, &m_state, actions } );
	}

	void SamplePause::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}
		if( ++m_closed_frames >= reopen_frames )
			m_screen.open( );
	}
}
