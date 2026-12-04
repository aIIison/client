#include "events.h"
#include "game_state.h"
#include "preflight/preflight.h"
#include "preflight/preflight_screen.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <string>

namespace p2sr::tests {
	namespace {
		using preflight::fix_t;
		using preflight::line_t;
		using run_mode::reason_t;

		std::uint32_t bit( reason_t reason ) noexcept {
			return 1u << static_cast< std::uint32_t >( reason );
		}

		// a run mode setup with every row installed, at its default but for
		// instant savestates: on, a pending row for the fixes reason.
		preflight::setup_t stock_setup( std::uint32_t reasons ) {
			preflight::setup_t setup{ };
			setup.m_badge  = { reasons ? run_mode::badge_level_t::unverified : run_mode::badge_level_t::legal, "Run", reasons };
			setup.m_mode   = run_mode_t::run;
			setup.m_values = default_features( );
			setup.m_available.fill( true );
			setup.m_values[ static_cast< std::size_t >( feature_t::instant_savestates ) ] = 1;
			return setup;
		}

		std::size_t lines_for( const preflight::setup_t& setup, line_t ( &lines )[ preflight::max_lines ] ) {
			return preflight::build_lines( setup, lines, preflight::max_lines );
		}

		// every reason the badge can give is a line with a fix or a note on
		// when it clears; the ones that stop an attempt counting say so.
		bool test_every_reason( ) {
			bool ok = true;
			for( std::size_t index = 0; index < static_cast< std::size_t >( reason_t::count ); ++index ) {
				const auto  reason = static_cast< reason_t >( index );
				line_t      lines[ preflight::max_lines ]{ };
				std::size_t count  = lines_for( stock_setup( bit( reason ) ), lines );
				bool        usable = count > 0;
				for( std::size_t at = 0; at < count; ++at ) {
					usable = usable && ( lines[ at ].m_can_fix || lines[ at ].m_when[ 0 ] ) && lines[ at ].m_title[ 0 ] && lines[ at ].m_note[ 0 ];
					usable = usable && lines[ at ].m_counts == ( run_mode::counting_reasons( bit( reason ) ) != 0 ) && lines[ at ].m_index == static_cast< std::int32_t >( at );
				}
				if( !usable )
					std::printf( "[preflight] reason %zu has no usable line\n", index );
				ok = ok && usable;
			}

			// each reason's own fix.
			const auto fix_of = [ & ]( reason_t reason ) {
				line_t lines[ preflight::max_lines ]{ };
				return lines_for( stock_setup( bit( reason ) ), lines ) ? static_cast< fix_t >( lines[ 0 ].m_fix ) : fix_t::none;
			};
			return ok && fix_of( reason_t::practice ) == fix_t::run_mode && fix_of( reason_t::cheats ) == fix_t::cheats && fix_of( reason_t::timescale ) == fix_t::timescale &&
			       fix_of( reason_t::game_unknown ) == fix_t::none && fix_of( reason_t::plugins ) == fix_t::none && fix_of( reason_t::mods ) == fix_t::mods_off &&
			       fix_of( reason_t::fixes ) == fix_t::feature_off && fix_of( reason_t::modpacks ) == fix_t::modpacks_off;
		}

		// a legal setup has no lines; the counting reasons come first, in the
		// badge's order.
		bool test_legal_and_order( ) {
			line_t     lines[ preflight::max_lines ]{ };
			const bool legal = lines_for( stock_setup( 0 ), lines ) == 0;

			const std::size_t count = lines_for( stock_setup( bit( reason_t::modpacks ) | bit( reason_t::practice ) | bit( reason_t::fixes ) | bit( reason_t::cheats ) ), lines );
			return legal && count == 4 && text_is( lines[ 0 ].m_title, "Practice mode" ) && text_is( lines[ 1 ].m_title, "Cheats are on" ) && lines[ 0 ].m_counts && lines[ 1 ].m_counts &&
			       text_is( lines[ 2 ].m_title, "Instant savestates" ) && !lines[ 2 ].m_counts && text_is( lines[ 3 ].m_title, "Modpacks loaded" ) && !lines[ 3 ].m_counts;
		}

		// "Unverified fixes on" splits into what is behind it: each pending
		// row with its own switch, Render scale and Intensity, and a line
		// for something it can't name.
		bool test_fixes_split( ) {
			preflight::setup_t setup                                                       = stock_setup( bit( reason_t::fixes ) );
			setup.m_values[ static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) ] = 1;
			setup.m_render_scale                                                           = 0.75f;
			setup.m_intensity                                                              = 1.2f;
			line_t      lines[ preflight::max_lines ]{ };
			std::size_t count = lines_for( setup, lines );
			bool        ok    = count == 4 && lines[ 1 ].m_feature == static_cast< std::int32_t >( feature_t::instant_savestates ) &&
			          lines[ 0 ].m_feature == static_cast< std::int32_t >( feature_t::no_viewmodel_shadow ) && text_is( lines[ 0 ].m_button, "Turn off" ) &&
			          static_cast< fix_t >( lines[ 2 ].m_fix ) == fix_t::render_scale && text_is( lines[ 2 ].m_button, "Set to 100%" ) &&
			          static_cast< fix_t >( lines[ 3 ].m_fix ) == fix_t::intensity && lines[ 3 ].m_feature == -1;

			// the modpacks row has its own reason; a row that isn't installed isn't active.
			setup                                                                         = stock_setup( bit( reason_t::fixes ) );
			setup.m_values[ static_cast< std::size_t >( feature_t::instant_savestates ) ] = 0;
			count                                                                         = lines_for( setup, lines );
			ok                                                                            = ok && count == 1 && text_is( lines[ 0 ].m_title, "Unverified fixes on" ) && !lines[ 0 ].m_can_fix;

			// in practice mode practice_only rows don't count as pending.
			setup = stock_setup( bit( reason_t::practice ) );
			count = lines_for( setup, lines );
			return ok && count == 1 && text_is( lines[ 0 ].m_button, "Switch to Run" );
		}

		// a fix that holds a while says until when, in place of its button.
		bool test_waiting( ) {
			preflight::setup_t setup = stock_setup( bit( reason_t::fixes ) | bit( reason_t::mods ) | bit( reason_t::modpacks ) );
			line_t             lines[ preflight::max_lines ]{ };
			std::size_t        count = lines_for( setup, lines );
			bool               ok    = count == 3 && lines[ 0 ].m_can_fix && lines[ 1 ].m_can_fix && lines[ 2 ].m_can_fix && !lines[ 0 ].m_when[ 0 ];

			setup.m_next_off[ static_cast< std::size_t >( feature_t::instant_savestates ) ] = true;
			setup.m_mods_next_off                                                           = true;
			setup.m_modpacks_leaving                                                        = true;
			count                                                                           = lines_for( setup, lines );
			ok                                                                              = ok && count == 3 && !lines[ 0 ].m_can_fix && text_is( lines[ 0 ].m_when, "Next start" ) && text_is( lines[ 0 ].m_title, "Unverified mods loaded" ) &&
			     !lines[ 1 ].m_can_fix && text_is( lines[ 1 ].m_when, "Next start" ) && text_is( lines[ 1 ].m_title, "Instant savestates" ) && !lines[ 2 ].m_can_fix &&
			     text_is( lines[ 2 ].m_when, "Leaving the map" );

			// too little room drops the rest, never writes past it.
			line_t one[ 1 ]{ };
			return ok && preflight::build_lines( setup, one, 1 ) == 1 && preflight::build_lines( setup, nullptr, 4 ) == 0;
		}

		// what the screen's fixes did, and the setup they change.
		struct log_t {
			std::string        m_log;
			preflight::setup_t m_setup{ };
			bool               m_paused{ true };
		};

		struct rig_t {
			Ui                         m_ui;
			Events                     m_events;
			game_state_t               m_state{ };
			log_t                      m_log{ };
			preflight::PreflightScreen m_screen;

			bool start( ) {
				m_log.m_setup = stock_setup( bit( reason_t::practice ) | bit( reason_t::fixes ) | bit( reason_t::plugins ) );
				preflight::preflight_actions_t actions{ };
				actions.m_context = &m_log;
				actions.m_read    = []( void* context, preflight::setup_t& setup ) {
                    setup = static_cast< const log_t* >( context )->m_setup;
				};
				// Switch to Run clears the practice line, Turn off on
				// instant savestates leaves them until the next start.
				actions.m_fix = []( void* context, fix_t fix, feature_t feature ) {
					auto& log = *static_cast< log_t* >( context );
					if( fix == fix_t::run_mode ) {
						log.m_setup.m_badge.m_reasons &= ~bit( reason_t::practice );
						log.m_log += "run;";
						return true;
					}
					if( fix == fix_t::feature_off && feature == feature_t::instant_savestates ) {
						log.m_setup.m_next_off[ static_cast< std::size_t >( feature_t::instant_savestates ) ] = true;
						log.m_log += "savestates off;";
						return true;
					}
					log.m_log += "other;";
					return false;
				};
				actions.m_paused = []( void* context ) {
					return static_cast< const log_t* >( context )->m_paused;
				};
				return m_screen.install( { &m_ui, &m_events, &m_state, actions } );
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
			}

			std::size_t listeners( ) const {
				return m_events.listener_count( event_t::frame );
			}
		};

		// it opens on the first line with a fix, splits the lines into the
		// two lists, and Enter fixes the focused one; the line follows the
		// setup the fix changed.
		bool test_screen_fixes( ) {
			rig_t rig;
			if( !rig.start( ) || rig.listeners( ) != 0 )
				return false;

			preflight::PreflightScreen& screen = rig.m_screen;
			const bool                  opened = screen.open( ) && screen.showing( ) && rig.m_ui.showing( preflight::PreflightScreen::screen_id ) && rig.listeners( ) == 1;
			// practice (fix), plugins (next start), instant savestates (fix).
			const bool lines = screen.line_count( ) == 3 && screen.focus( ) == 0 && !screen.legal( ) && !screen.line( 1 ).m_can_fix;

			screen.key( ui_key::enter );
			const bool run = rig.m_log.m_log == "run;" && screen.line_count( ) == 2 && text_is( screen.line( 0 ).m_title, "A server plugin is loaded" ) && screen.focus( ) == 1;

			// down from the last fix stays; up skips the plugin line, which has none.
			screen.key( ui_key::down );
			screen.key( ui_key::up );
			const bool stays = screen.focus( ) == 1;
			const bool fixed = screen.fix( 1 ) && rig.m_log.m_log == "run;savestates off;" && !screen.line( 1 ).m_can_fix && text_is( screen.line( 1 ).m_when, "Next start" ) && screen.focus( ) == -1;
			const bool none  = !screen.fix( 0 ) && !screen.fix( 7 ) && rig.m_log.m_log == "run;savestates off;";

			// nothing left: Run · legal.
			rig.m_log.m_setup = stock_setup( 0 );
			screen.refresh( );
			const bool legal = screen.legal( ) && screen.line_count( ) == 0;

			screen.key( ui_key::escape );
			const bool closed = !screen.showing( ) && !rig.m_ui.showing( preflight::PreflightScreen::screen_id ) && rig.listeners( ) == 0;
			screen.remove( );
			return opened && lines && run && stays && fixed && none && legal && closed && !screen.open( );
		}

		// from the menus a map starting closes it; over the pause menu the
		// game resuming or the map ending does.
		bool test_screen_closes( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			preflight::PreflightScreen& screen = rig.m_screen;
			screen.open( );
			rig.frame( );
			const bool menu_stays = screen.showing( );
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );
			rig.frame( );
			const bool started = !screen.showing( ) && rig.listeners( ) == 0;

			screen.open( );
			rig.frame( );
			const bool paused_stays = screen.showing( );
			rig.m_log.m_paused      = false;
			rig.frame( );
			const bool resumed = !screen.showing( );

			rig.m_log.m_paused = true;
			screen.open( );
			rig.m_state.m_loading = true;
			rig.frame( );
			const bool ended = !screen.showing( ) && rig.listeners( ) == 0;

			screen.remove( );
			return menu_stays && started && paused_stays && resumed && ended;
		}

		const test_t tests[]{
		    { "preflight every badge reason has a line", &test_every_reason },
		    { "preflight legal setup and line order", &test_legal_and_order },
		    { "preflight unverified fixes split", &test_fixes_split },
		    { "preflight fixes that wait", &test_waiting },
		    { "preflight screen fixes lines", &test_screen_fixes },
		    { "preflight screen closes with the game", &test_screen_closes },
		};
	}

	test_table_t preflight_tests( ) noexcept {
		return make_table( tests );
	}
}
