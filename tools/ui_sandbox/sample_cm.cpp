#include "sample_cm.h"

#include "../../tests/private_member.h"
#include "board_maps.h"
#include "boards/board_import.h"
#include "callback.h"
#include "clock.h"
#include "components.h"
#include "demos/demos.h"
#include "menus/menu_screen.h"
#include "practice/practice_screen.h"
#include "render/avatar_cache.h"
#include "run/ghost.h"
#include "sample_coop_lobby.h"
#include "sandbox_common.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace p2sr::sandbox {
	struct sample_chamber_t {
		const char*  m_map;
		double       m_pb;
		double       m_world_record;
		const char*  m_holder;
		double       m_tail;
		std::int32_t m_attempts;
		std::int32_t m_rank;
	};

	namespace {
		// chapter 1, Incinerator and a coop chamber, as the public boards had them (2026-12): the WR and its runner,
		// and the board's time at the player's rank plus 40, where the sample board ends. the player's PB, attempts
		// and rank are made up but where such a PB ranks; 0 for none.
		constexpr sample_chamber_t chambers[]{
		    { "sp_a1_intro1", 346.95, 344.73, "MilkyFrenchToast", 347.36, 23, 146 },
		    { "sp_a1_intro2", 25.45, 23.63, "i spider", 25.93, 211, 81 },
		    { "sp_a1_intro3", 24.40, 22.43, "i spider", 24.90, 57, 74 },
		    { "sp_a1_intro4", 22.65, 20.76, "i spider", 23.28, 133, 67 },
		    { "sp_a1_intro5", 13.05, 12.08, "i spider", 13.35, 96, 84 },
		    { "sp_a1_intro6", 21.85, 19.98, "i spider", 22.48, 40, 67 },
		    { "sp_a1_intro7", 14.20, 12.40, "Kendal", 15.76, 162, 39 },
		    { "sp_a1_wakeup", 0.0, 163.03, "Jythonscript", 171.86, 0, 0 },
		    { "sp_a2_intro", 34.60, 31.84, "Throw", 36.84, 48, 34 },
		    { "mp_coop_doors", 8.15, 6.23, "Luke", 8.61, 31, 52 },
		};

		// the coop WR's second runner.
		constexpr const char* coop_holder = "RealCreative";

		// the player's own board times: Container Ride is better on the
		// board than the local PB, Portal Carousel the same run, and Wakeup
		// only on the board. Portal Carousel has a changelog too.
		struct sample_score_t {
			const char*  m_map;
			const char*  m_steam_id;
			std::int32_t m_centiseconds;
			const char*  m_timestamp;
		};

		constexpr sample_score_t board_times[]{
		    { "sp_a1_intro1", "62761", 34680, "2026-09-14T19:02:11" },
		    { "sp_a1_intro2", "62758", 2545, "2026-11-20T21:40:05" },
		    { "sp_a1_wakeup", "62759", 17015, "2025-12-02T17:15:48" },
		};

		constexpr sample_score_t carousel_changes[]{
		    { "sp_a1_intro2", "62758", 2545, "2026-11-20T21:40:05" },
		    { "sp_a1_intro2", "62758", 2588, "2025-06-12T18:31:27" },
		    { "sp_a1_intro2", "62758", 2695, "2025-03-01T14:03:59" },
		};

		// the player on the fake boards.
		constexpr const char* sample_profile = "76561198000000042";

		// made-up runners below the WR; none is a real player.
		constexpr const char* runner_names[]{ "Aster", "Bramble", "Cobalt", "Dune", "Ember", "Fennel",
		                                      "Garnet", "Hollow", "Indigo", "Juniper", "Kestrel", "Lumen" };

		// the 16 finished attempts the chart draws; the 12th is the PB.
		constexpr std::size_t finished_count = 16;
		constexpr std::size_t pb_attempt     = 11;

		attempt_t attempt( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t age = 0 ) {
			attempt_t out{ };
			copy_text( out.m_map, map );
			copy_text( out.m_category, timer::cm_category );
			out.m_result     = result;
			out.m_ticks      = ticks;
			out.m_started_at = unix_time( ) - age;

			return out;
		}

		std::vector< leaderboard::change_t > sample_changes( ) {
			std::vector< leaderboard::change_t > changes;

			for( const sample_score_t& time : carousel_changes ) {
				leaderboard::change_t change{ };
				copy_text( change.m_map, time.m_steam_id );
				copy_text( change.m_timestamp, time.m_timestamp );
				change.m_score = time.m_centiseconds;
				changes.push_back( change );
			}

			return changes;
		}

		// every runner has a picture but the ninth, whose Steam has none.
		avatar_status_t runner_avatar( void*, std::uint64_t id, avatar_t& out ) {
			if( id % 9 == 0 )
				return avatar_status_t::none;

			draw_avatar( id, out );

			return avatar_status_t::ready;
		}

		bool Component::* g_works{ };
		run_mode::badge_t run_mode::RunMode::* g_badge{ };
		std::int64_t boards::Boards::* g_scores_asked_at{ };
		AvatarCache cm::ChamberPanel::* g_panel_pictures{ };
		cm::ChamberPanel cm::CmScreen::* g_browser_panel{ };
	}

	SampleChambers::SampleChambers( Client& client, tests::FakeGame& game ) : m_client( client ), m_game( game ) {
	}

	SampleChambers::~SampleChambers( ) {
		m_boards.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleChambers::start( bool imported, bool long_times ) {
		m_client.available( ).fill( true );

		// long times: five thousand seconds more on every one.
		if( long_times )
			m_longer = 5000.0;

		if( !open_store( ) )
			return false;

		// an imported player has played none here yet: their times come from the boards.
		std::uint32_t total{ };

		if( imported )
			import_times( );

		else
			total = record_attempts( );

		wait_for_store( imported );

		if( imported )
			std::printf( "sample store: imported from the boards\n" );

		else
			std::printf( "sample store: %u attempts\n", static_cast< unsigned >( total ) );

		return install_parts( !imported );
	}

	// a store in a temp folder of its own.
	bool SampleChambers::open_store( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_cm_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );

		return m_store.open( m_folder.c_str( ) );
	}

	// each chamber's attempts: resets, then 16 finished times, the PB and
	// a made-up spread above it of up to 8% (2 s at most). returns how many.
	std::uint32_t SampleChambers::record_attempts( ) {
		// each chamber's resets and finishes.
		std::uint32_t total{ };

		for( std::size_t index = 0; index < sizeof( chambers ) / sizeof( chambers[ 0 ] ); ++index ) {
			const sample_chamber_t& chamber = chambers[ index ];

			const std::int32_t finished = chamber.m_attempts < static_cast< std::int32_t >( finished_count )
			                                  ? chamber.m_attempts
			                                  : static_cast< std::int32_t >( finished_count );

			// the resets first.
			for( std::int32_t reset = 0; reset < chamber.m_attempts - finished; ++reset )
				m_store.record_attempt( attempt( chamber.m_map, attempt_result_t::reset, 120 + reset ), nullptr, 0 );

			// then the finishes, one a day.
			for( std::int32_t run = 0; run < finished; ++run ) {
				const double noise   = std::sin( ( run + 1 ) * 12.9898 + ( index + 1 ) * 78.233 ) * 43758.5453;
				const double pb      = chamber.m_pb + m_longer;
				const double spread  = std::min( 2.0, chamber.m_pb * 0.08 );
				double       seconds = pb;

				if( static_cast< std::size_t >( run ) != pb_attempt )
					seconds = pb + 0.05 + ( noise - std::floor( noise ) ) * spread;

				const std::int64_t at =
				    static_cast< std::int64_t >( finished_count - static_cast< std::size_t >( run ) ) * 86400;
				m_store.record_attempt( attempt( chamber.m_map, attempt_result_t::finished, ticks( seconds ), at ),
				                        nullptr, 0 );
			}

			total += static_cast< std::uint32_t >( chamber.m_attempts );
		}

		return total;
	}

	// the writes land on the store's worker; its cache shows them once it
	// caught up with Incinerator, the last single player chamber.
	void SampleChambers::wait_for_store( bool imported ) {
		const sample_chamber_t& incinerator = chambers[ 8 ];

		// Incinerator is recorded last: its row shows the store has caught up.
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		chamber_stats_t last{ };

		// wait for that, twenty seconds at most.
		while( std::chrono::steady_clock::now( ) < deadline ) {
			if( m_store.chamber( incinerator.m_map, timer::cm_category, last ) ) {
				const bool caught_up = imported
				                           ? last.m_board_pb_ticks != no_time
				                           : last.m_attempts >= static_cast< std::uint32_t >( incinerator.m_attempts );

				if( caught_up )
					return;
			}

			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
		}
	}

	// the timer and the boards over the store; own_times also gives the boards the player's times.
	bool SampleChambers::install_parts( bool own_times ) {
		m_client.components( ).install( m_timer );

		if( !m_timer.works( ) )
			return false;

		// the features the screens show as on.
		m_client.features( )[ static_cast< std::size_t >( ghost::Ghost::which( ) ) ] = 1;
		m_client.features( )[ static_cast< std::size_t >( demos::Demos::which( ) ) ] = 1;

		// boards without a leaderboard: their answers are set by hand.
		boards::boards_sources_t board_sources{ };
		board_sources.m_config = &m_config;
		board_sources.m_store  = &m_store;

		if( !m_boards.install( board_sources ) )
			return false;

		keep_on( m_boards, boards::Boards::which( ) );
		m_boards.set_steam_id( std::strtoull( sample_profile, nullptr, 10 ) );
		fill_boards( own_times );

		return true;
	}

	void SampleChambers::keep_on( FeatureBase& feature, feature_t which ) {
		feature.*g_works                                            = true;
		m_client.features( )[ static_cast< std::size_t >( which ) ] = 1;
		feature.switch_to( true );
	}

	void SampleChambers::draw_pictures( cm::ChamberPanel& panel ) {
		( panel.*g_panel_pictures ).set_source( &runner_avatar, nullptr );
	}

	void SampleChambers::answer_after( std::int32_t frames ) {
		m_frames_left               = frames;
		m_boards.*g_scores_asked_at = unix_time( );
	}

	void SampleChambers::frame( ) {
		// the boards answer now: the screens see it from what they have.
		if( m_frames_left > 0 && --m_frames_left == 0 ) {
			m_boards.*g_scores_asked_at = 0;
			set_own_times( );
		}
	}

	// not with its own install( ), which asks the game's display whether anything can show.
	bool SampleChambers::install_check( ) {
		services_t services = services_of( m_client );
		services.m_ui       = &m_ui;

		auto& check = m_client.get< preflight::PreflightScreen >( );
		check.use( services );
		check.ScreenBase::install( );

		return check.installed( );
	}

	bool SampleChambers::set_badge( const run_mode::badge_t& badge ) {
		run_mode::badge_t& shown = m_client.get< run_mode::RunMode >( ).*g_badge;
		if( same_badge( shown, badge ) )
			return false;

		shown = badge;
		m_client.get< preflight::PreflightScreen >( ).refresh( );

		return true;
	}

	bool SampleChambers::say_commands( ) {
		bool cheats_off{ };

		for( const std::string& command : m_game.m_commands ) {
			say( m_ui, "The game would run %s now", command.c_str( ) );
			cheats_off = cheats_off || command == "sv_cheats 0";
		}

		m_game.m_commands.clear( );
		return cheats_off;
	}

	SampleCm::SampleCm( Client& client, tests::FakeGame& game ) : m_chambers( client, game ) {
	}

	SampleCm::~SampleCm( ) {
		m_client.get< practice::PracticeScreen >( ).remove( );
		m_preflight.remove( );
		m_screen.remove( );
	}

	bool SampleCm::start( const std::string& badge, bool imported, const std::string& stats, bool long_times,
	                      bool loading, bool board, bool press_play ) {
		if( !m_chambers.start( imported, long_times ) )
			return false;

		// the screen over them.
		if( !install_screen( stats ) )
			return false;

		// open it in the badge's mode.
		const run_mode_t mode = sample_mode( badge );
		m_client.apply_mode( mode );
		m_screen.set_badge( sample_badge( badge, mode ) );

		if( loading )
			m_chambers.answer_after( 60 );

		if( !m_screen.open( ) )
			return false;

		( m_screen.*g_browser_panel ).show_board( board || stats.empty( ) );

		if( press_play ) {
			show_setup( true );

			return m_chambers.install_check( ) && m_screen.play( ) && m_preflight.holding( );
		}

		return true;
	}

	bool SampleCm::install_screen( const std::string& stats ) {
		// the browser selects Portal Carousel: it is the chamber Continue offers.
		Config&            config  = m_client.config( );
		const setting_id_t chamber = config.add( { menu::MenuScreen::last_chamber_setting, "client", "Menu",
		                                           "Last chamber", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		config.set_text( chamber, stats.empty( ) ? "sp_a1_intro2" : stats.c_str( ) );

		// without the main menu, which it goes in after.
		m_screen.install( );

		if( !m_screen.installed( ) )
			return false;

		m_chambers.draw_pictures( m_screen.*g_browser_panel );
		m_client.get< practice::PracticeScreen >( ).install( );

		return true;
	}

	void SampleCm::show_setup( bool cheats ) {
		run_mode::game_setup_t game{ };
		game.m_cheats = cheats;

		m_chambers.set_badge(
		    run_mode::make_badge( run_mode_t::run, m_client.features( ), m_client.available( ), false, true, game ) );
	}

	void SampleCm::frame( ) {
		// at the menu.
		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_chambers.state( ) } );
		m_chambers.frame( );

		// a fix of the check took them off.
		if( m_chambers.say_commands( ) )
			show_setup( false );
	}

	// each chamber's board: the real WR first, made-up runners spread up to the board's time over 500 places (or 40
	// below the player), quickly at first as on the real boards, and the player at their rank with their PB. 500 runs
	// show the row window scrolling a whole board.
	void SampleChambers::fill_boards( bool own_times ) {
		for( const sample_chamber_t& chamber : chambers )
			fill_board( chamber );

		if( own_times )
			set_own_times( );
	}

	void SampleChambers::fill_board( const sample_chamber_t& chamber ) {
		const std::int32_t                        places = std::max( chamber.m_rank + 40, 500 );
		std::vector< leaderboard::board_entry_t > entries( static_cast< std::size_t >( places ) );

		for( std::int32_t place = 0; place < places; ++place )
			fill_entry( chamber, place, places, entries[ static_cast< std::size_t >( place ) ] );

		// the player's own time keeps the board in order.
		std::sort( entries.begin( ), entries.end( ),
		           []( const leaderboard::board_entry_t& left, const leaderboard::board_entry_t& right ) {
			           return left.m_score < right.m_score;
		           } );

		for( std::size_t place = 0; place < entries.size( ); ++place )
			entries[ place ].m_rank = static_cast< std::int32_t >( place + 1 );

		// Wakeup is shown as an old answer, the way an offline board reads.
		const bool stale = std::strcmp( chamber.m_map, "sp_a1_wakeup" ) == 0;
		m_boards.set_board( chamber.m_map, std::move( entries ), stale ? board_status_t::stale : board_status_t::ok,
		                    leaderboard::source_t::new_boards, unix_time( ) - ( stale ? 3 * 60 * 60 : 30 ) );
	}

	// one row of a chamber's board, at place (0 the first).
	void SampleChambers::fill_entry( const sample_chamber_t& chamber, std::int32_t place, std::int32_t places,
	                                 leaderboard::board_entry_t& entry ) const {
		const double pb      = chamber.m_pb > 0.0 ? chamber.m_pb + m_longer : 0.0;
		const double record  = chamber.m_world_record + m_longer * 0.2;
		const double slowest = chamber.m_tail + m_longer;
		const bool   you     = place + 1 == chamber.m_rank;
		const double share   = places > 1 ? static_cast< double >( place ) / ( places - 1 ) : 0.0;
		const double seconds = you ? pb : record + ( slowest - record ) * std::pow( share, 0.6 );

		entry                         = { };
		entry.m_rank                  = place + 1;
		entry.m_score                 = static_cast< std::int32_t >( std::lround( seconds * 100.0 ) );
		entry.m_runner_count          = 1;
		entry.m_portals               = -1;
		leaderboard::runner_t& runner = entry.m_runners[ 0 ];

		// your own row, or a made-up runner's.
		if( you ) {
			copy_text( runner.m_profile, sample_profile );
			copy_text( runner.m_name, "You" );
		}

		else
			name_runner( chamber, place, runner );

		// most runs have a demo.
		runner.m_demo_id = place % 7 == 3 ? 0 : 100000 + place;

		// the faster runs are the older ones.
		std::snprintf( entry.m_timestamp, sizeof( entry.m_timestamp ), "%04u-%02u-%02uT18:00:00",
		               ( 2026u - static_cast< unsigned >( place ) / 12u ) % 10000u,
		               12u - static_cast< unsigned >( place ) % 12u, 1u + static_cast< unsigned >( place ) * 7u % 28u );

		// coop runs have two, whose host older ones don't name.
		if( std::strncmp( chamber.m_map, "mp_", 3 ) == 0 )
			add_partner( place, entry );
	}

	// made-up profiles, never the player's.
	void SampleChambers::name_runner( const sample_chamber_t& chamber, std::int32_t place,
	                                  leaderboard::runner_t& runner ) const {
		std::snprintf( runner.m_profile, sizeof( runner.m_profile ), "7656119800010%04d", static_cast< int >( place ) );

		if( place == 0 ) {
			copy_text( runner.m_name, chamber.m_holder );
			return;
		}

		constexpr std::size_t names = sizeof( runner_names ) / sizeof( runner_names[ 0 ] );
		std::snprintf( runner.m_name, sizeof( runner.m_name ), "%s %d",
		               runner_names[ static_cast< std::size_t >( place ) % names ], static_cast< int >( place + 1 ) );
	}

	void SampleChambers::add_partner( std::int32_t place, leaderboard::board_entry_t& entry ) const {
		leaderboard::runner_t& partner = entry.m_runners[ 1 ];
		entry.m_runner_count           = 2;
		entry.m_roles                  = place % 5 != 4;

		if( place == 0 )
			copy_text( partner.m_name, coop_holder );

		else
			std::snprintf( partner.m_name, sizeof( partner.m_name ),
			               place == 1 ? "Partner with a very long name %d" : "Partner %d",
			               static_cast< int >( place + 1 ) );

		// each player of a coop run has their own demo.
		entry.m_runners[ 0 ].m_demo_id = 100000 + place;
		partner.m_demo_id              = 200000 + place;
		std::snprintf( partner.m_profile, sizeof( partner.m_profile ), "7656119800020%04d",
		               static_cast< int >( place ) );
	}

	// the player's board times and Portal Carousel's changelog, as the boards would answer them.
	void SampleChambers::set_own_times( ) {
		std::vector< leaderboard::score_t > scores;

		// your board times, as the boards list them.
		for( const sample_score_t& time : board_times ) {
			leaderboard::score_t score{ };
			copy_text( score.m_map, time.m_steam_id );
			copy_text( score.m_timestamp, time.m_timestamp );
			score.m_score = time.m_centiseconds;
			scores.push_back( score );
		}

		// the boards have these, and the changes of one chamber.
		m_boards.set_scores( scores );
		m_boards.set_changes( "sp_a1_intro2", sample_changes( ) );
	}

	// what the boards would answer for the player: their PB on every
	// chamber they finished (the sample PBs, set a few days apart) and
	// Portal Carousel's changelog, written the way the import writes them.
	void SampleChambers::import_times( ) {
		std::vector< leaderboard::score_t > scores;

		// the chambers you have a time on, dated a few days apart.
		for( std::size_t index = 0; index < sizeof( chambers ) / sizeof( chambers[ 0 ] ); ++index ) {
			// only chambers the boards know.
			const sample_chamber_t& chamber = chambers[ index ];
			const char*             id      = boards::board_map_id( chamber.m_map );
			if( chamber.m_pb <= 0.0 || !id )
				continue;

			leaderboard::score_t score{ };
			copy_text( score.m_map, id );
			std::snprintf( score.m_timestamp, sizeof( score.m_timestamp ), "2026-11-%02uT18:%02u:00",
			               static_cast< unsigned >( 2 + index * 3 ), static_cast< unsigned >( index * 7 ) );
			score.m_score = static_cast< std::int32_t >( std::lround( chamber.m_pb * 100.0 ) );
			scores.push_back( score );
		}

		// they go into the store as an import does.
		std::vector< board_pb_t > pbs;
		std::vector< pb_t >       history;
		boards::import_pbs( scores, pbs );
		boards::import_history( "sp_a1_intro2", sample_changes( ), history );
		m_store.import_board( timer::cm_category, { pbs.data( ), pbs.size( ) }, { history.data( ), history.size( ) },
		                      { } );
	}
}

namespace p2sr {
	template struct tests::private_member_t< sandbox::g_works, &Component::m_works >;
	template struct tests::private_member_t< sandbox::g_badge, &run_mode::RunMode::m_badge >;
	template struct tests::private_member_t< sandbox::g_scores_asked_at, &boards::Boards::m_scores_first_ask >;
	template struct tests::private_member_t< sandbox::g_panel_pictures, &cm::ChamberPanel::m_avatars >;
	template struct tests::private_member_t< sandbox::g_browser_panel, &cm::CmScreen::m_panel >;
}
