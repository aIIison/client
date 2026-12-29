#include "partner_screen/partner_screen.h"

#include "callback.h"
#include "partner_segments.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"

#include <cstring>
#include <set>
#include <string>

// the screen of a full coop run with a recorded partner: picking the start and the robot, the download, and Start.
namespace p2sr::tests {
	namespace {
		using namespace partner_screen;
		using partner_session::start_point_t;
		using partner_session::start_points;

		// the client's side: the shipped list, with a made-up download.
		struct partner_menu_t {
			partner_sets::sources_t m_list{ partner_sets::amc_sources( ) };
			partner_sets::state_t   m_state{ };
			std::set< std::string > m_downloaded;  // run ids
			std::set< std::string > m_failed;
			const char*             m_blocked{ };
			robot_t                 m_robot{ robot_t::blue };
			std::string             m_log;

			Ui            m_ui;
			Events        m_events;
			game_state_t  m_game{ };
			PartnerScreen m_screen;

			partner_menu_t( ) {
				m_state.m_phase = partner_sets::phase_t::idle;
				m_state.m_runs  = m_list.m_downloads.size( );
				m_state.m_bytes = 249u * 1024 * 1024;
			}

			partner_sets::state_t state( ) const {
				return m_state;
			}

			partner_sets::level_t level( const char* map, std::int32_t visit ) const {
				partner_sets::level_t level{ };

				for( const auto& segment : m_list.m_segments ) {
					if( segment.m_map == map && segment.m_visit == visit )
						level.m_segment = &segment;
				}

				if( !level.m_segment )
					return level;

				for( const auto& download : m_list.m_downloads ) {
					if( download.m_run.m_id == level.m_segment->m_run_id )
						level.m_run = &download.m_run;
				}

				level.m_downloaded = m_downloaded.count( level.m_segment->m_run_id ) != 0;
				level.m_problem    = m_failed.count( level.m_segment->m_run_id ) != 0 ? "No answer" : nullptr;

				return level;
			}

			bool download( ) {
				m_log += "download;";
				m_state.m_phase = partner_sets::phase_t::downloading;
				return true;
			}

			void cancel( ) {
				m_log += "cancel;";
				m_state.m_phase = partner_sets::phase_t::cancelled;
			}

			const char* blocked( const start_point_t& ) const {
				return m_blocked;
			}

			const char* start( robot_t robot, const start_point_t& from ) {
				m_log += std::string( from.m_map ) + ( robot == robot_t::blue ? " blue;" : " orange;" );
				return nullptr;
			}

			robot_t robot( ) const {
				return m_robot;
			}

			void set_robot( robot_t robot ) {
				m_robot = robot;
			}

			void finish_download( ) {
				for( const auto& download : m_list.m_downloads )
					m_downloaded.insert( download.m_run.m_id );

				m_state.m_phase = partner_sets::phase_t::idle;
				m_state.m_runs  = 0;
			}

			bool install( ) {
				PartnerScreen::sources_t sources{ };
				sources.m_ui     = &m_ui;
				sources.m_events = &m_events;

				actions_t& actions  = sources.m_actions;
				actions.m_context   = this;
				actions.m_state     = member_callback< &partner_menu_t::state >;
				actions.m_level     = member_callback< &partner_menu_t::level >;
				actions.m_download  = member_callback< &partner_menu_t::download >;
				actions.m_cancel    = member_callback< &partner_menu_t::cancel >;
				actions.m_blocked   = member_callback< &partner_menu_t::blocked >;
				actions.m_start     = member_callback< &partner_menu_t::start >;
				actions.m_robot     = member_callback< &partner_menu_t::robot >;
				actions.m_set_robot = member_callback< &partner_menu_t::set_robot >;

				return m_screen.install( sources );
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 1, 0.01f, &m_game } );
			}

			// the picked level's map.
			bool at( const char* map ) const {
				return text_is( start_points( )[ static_cast< std::size_t >( m_screen.selected( ) ) ].m_map, map );
			}
		};

		// every start point is on one of its tabs, in the run's order.
		bool test_partner_screen_levels( ) {
			partner_menu_t menu;
			if( !menu.install( ) || !menu.m_screen.open( ) )
				return false;

			std::int32_t next{ };
			for( std::size_t course = 0; course < course_count; ++course ) {
				menu.m_screen.select_course( static_cast< std::int32_t >( course ) );

				for( std::size_t row = 0; row < menu.m_screen.row_count( ); ++row ) {
					if( menu.m_screen.rows( )[ row ].m_index != next++ )
						return false;
				}
			}

			return static_cast< std::size_t >( next ) == start_points( ).size( );
		}

		// the keys pick the level, the course and the robot, and Enter starts there.
		bool test_partner_screen_keys( ) {
			partner_menu_t menu;
			menu.finish_download( );
			if( !menu.install( ) || !menu.m_screen.open( ) || !menu.at( "mp_coop_start" ) )
				return false;

			menu.m_screen.key( ui_key::right );
			const bool course = menu.at( "mp_coop_doors" ) &&
			                    text_is( menu.m_screen.runners( ), "Led_Astray & Rattlery" );

			menu.m_screen.key( ui_key::down );
			menu.m_screen.key( ui_key::tab );
			menu.m_screen.key( ui_key::enter );
			menu.m_screen.key( ui_key::up );
			menu.m_screen.key( ui_key::tab );
			menu.m_screen.key( ui_key::enter );
			const bool started = menu.m_log == "mp_coop_race_2 orange;mp_coop_doors blue;";

			menu.m_screen.key( ui_key::escape );
			const bool closed = !menu.m_screen.showing( ) && menu.m_events.listener_count( event_t::frame ) == 0;

			// it opens where it was left, and closes as the level runs.
			const bool kept = menu.m_screen.open( ) && menu.at( "mp_coop_doors" );
			copy_text( menu.m_game.m_map, "mp_coop_doors" );
			menu.frame( );

			return course && started && closed && kept && !menu.m_screen.showing( );
		}

		// the size first, then the progress, a cancel, and the rest.
		bool test_partner_screen_download( ) {
			partner_menu_t menu;
			menu.m_blocked = "not yet";
			if( !menu.install( ) || !menu.m_screen.open( ) )
				return false;

			const PartnerScreen& screen = menu.m_screen;
			checks_t             check;
			check( screen.download_state( ) == download_t::needed );
			check( text_is( screen.download_text( ), "5 runs to download \xC2\xB7 249.0 MB" ) );
			check( !menu.m_screen.start( ) && text_is( screen.why( ), "not yet" ) && menu.m_log.empty( ) );

			// the second of five runs, half way.
			menu.m_screen.key( ui_key::d );
			menu.m_state.m_finished = 1;
			menu.m_state.m_received = 50;
			menu.m_state.m_total    = 100;
			menu.frame( );
			check( screen.download_state( ) == download_t::downloading && screen.percent( ) == 30 );
			check( text_is( screen.download_text( ), "Run 2 of 5 \xC2\xB7 30%" ) );

			// cancelled, and then all of it.
			menu.m_screen.key( ui_key::d );
			menu.frame( );
			check( screen.download_state( ) == download_t::needed && menu.m_log == "download;cancel;" );

			menu.m_blocked = nullptr;
			menu.finish_download( );
			menu.frame( );
			check( screen.download_state( ) == download_t::ready && !screen.why( )[ 0 ] );
			check( text_is( screen.rows( )[ 0 ].m_demos, "Ready" ) && menu.m_screen.start( ) );

			return check.m_passed;
		}

		// a level whose demos couldn't be downloaded says so, and is passed over.
		bool test_partner_screen_missing( ) {
			partner_menu_t menu;
			menu.finish_download( );

			// Team Building's second level is from this run.
			menu.m_downloaded.erase( "zxq2k9km" );
			menu.m_failed.insert( "zxq2k9km" );
			menu.m_state.m_runs = 1;

			if( !menu.install( ) || !menu.m_screen.open( ) )
				return false;

			menu.m_screen.select_course( 1 );
			const level_row_t row = menu.m_screen.rows( )[ 1 ];

			checks_t check;
			check( row.m_missing && text_is( row.m_demos, "Couldn't be downloaded" ) );

			menu.m_screen.select_level( row.m_index );
			check( menu.at( "mp_coop_doors" ) );
			menu.m_screen.key( ui_key::down );
			check( menu.at( "mp_coop_laser_2" ) );
			menu.m_screen.key( ui_key::up );
			check( menu.at( "mp_coop_doors" ) );
			check( std::strstr( menu.m_screen.download_text( ), "levels couldn't be downloaded" ) != nullptr );
			check( text_is( menu.m_screen.trouble( ), "No answer" ) );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "partner screen levels", test_partner_screen_levels },
		    { "partner screen keys", test_partner_screen_keys },
		    { "partner screen download", test_partner_screen_download },
		    { "partner screen missing level", test_partner_screen_missing },
		};
	}

	test_table_t partner_screen_tests( ) noexcept {
		return make_table( tests );
	}
}
