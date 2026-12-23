#include "sample_cm.h"

#include "callback.h"
#include "board_maps.h"
#include "sample_coop_lobby.h"
#include "boards/board_import.h"
#include "clock.h"
#include "menus/menu_screen.h"
#include "sandbox_common.h"
#include "text.h"
#include "run/timer.h"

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
		// chapter 1, Incinerator and a coop chamber, as the public boards had
		// them (2026-12): the WR and its runner, and the board's time at the
		// player's rank plus 40, where the sample board ends. the player's PB,
		// attempts and rank are made up but where such a PB ranks; 0 for none.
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
		constexpr const char* runner_names[]{ "Aster",  "Bramble", "Cobalt", "Dune",    "Ember",   "Fennel",
		                                      "Garnet", "Hollow",  "Indigo", "Juniper", "Kestrel", "Lumen" };

		// the 16 finished attempts the chart draws; the 12th is the PB.
		constexpr std::size_t finished_count = 16;
		constexpr std::size_t pb_attempt     = 11;

		std::int32_t ticks( double seconds ) {
			return static_cast< std::int32_t >(
			    std::lround( seconds / static_cast< double >( default_interval_per_tick ) ) );
		}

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

		// a few runners on each board are Steam friends (the first places,
		// the players of the sample finish screen's friends, and some partners).
		bool friend_ids( void*, std::vector< std::uint64_t >& ids ) {
			ids = { 76561198000100001ull, 76561198000100003ull, 76561198000100005ull, 76561198000100014ull,
			        76561198000100055ull, 76561198000100080ull, 76561198000200002ull, 76561198000200003ull,
			        76561198000200007ull, 76561198000200064ull };

			return true;
		}

		// every runner has a picture but the ninth, whose Steam has none.
		avatar_status_t runner_avatar( void*, std::uint64_t id, avatar_t& out ) {
			if( id % 9 == 0 )
				return avatar_status_t::none;

			draw_avatar( id, out );

			return avatar_status_t::ready;
		}
	}

	SampleChambers::SampleChambers( Ui& ui ) : m_ui( ui ) {
	}

	SampleChambers::~SampleChambers( ) {
		m_boards.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleChambers::start( Events& events, bool imported, bool long_times ) {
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

		return install_parts( events, !imported );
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
	bool SampleChambers::install_parts( Events& events, bool own_times ) {
		// the timer, then the features the screen shows as on.
		timer::timer_sources_t timer_sources{ &events, &m_store, nullptr };
		timer_sources.m_config = &m_config;

		if( !m_timer.install( timer_sources ) )
			return false;

		m_values[ static_cast< std::size_t >( feature_t::pb_ghost ) ]   = 1;
		m_values[ static_cast< std::size_t >( feature_t::auto_demos ) ] = 1;

		// boards without a leaderboard: their answers are set by hand.
		boards::boards_sources_t board_sources{ };
		board_sources.m_config = &m_config;
		board_sources.m_store  = &m_store;

		if( !m_boards.install( board_sources ) )
			return false;

		m_boards.set_steam_id( std::strtoull( sample_profile, nullptr, 10 ) );
		fill_boards( own_times );

		return true;
	}

	cm::cm_actions_t SampleChambers::actions( ) {
		// the screen's questions and presses go to the members below.
		cm::cm_actions_t actions{ };
		actions.m_context          = this;
		actions.m_board            = member_callback< &SampleChambers::board >;
		actions.m_feature          = member_callback< &SampleChambers::feature >;
		actions.m_set_feature      = member_callback< &SampleChambers::set_feature >;
		actions.m_board_panel      = member_callback< &SampleChambers::panel >;
		actions.m_watch_run        = member_callback< &SampleChambers::watch_run >;
		actions.m_watch_video      = member_callback< &SampleChambers::watch_video >;
		actions.m_compare_run      = member_callback< &SampleChambers::compare_run >;
		actions.m_board_revision   = member_callback< &SampleChambers::revision >;
		actions.m_board_history    = member_callback< &SampleChambers::history >;
		actions.m_board_pending    = member_callback< &SampleChambers::pending >;
		actions.m_practice_partner = member_callback< &SampleChambers::practice_partner >;

		// the sample knows every coop player's robot at once.
		actions.m_partner_ready   = []( void*, const char*, std::int64_t ) { return cm::partner_ready_t::ready; };
		actions.m_partner_offered = []( void* ) { return true; };
		actions.m_friend_ids      = &friend_ids;
		actions.m_avatar          = &runner_avatar;

		return actions;
	}

	SampleCm::SampleCm( Ui& ui ) : m_ui( ui ), m_chambers( ui ) {
	}

	SampleCm::~SampleCm( ) {
		m_preflight.remove( );
		m_screen.remove( );
	}

	bool SampleCm::start( const std::string& badge, bool imported, const std::string& stats, bool long_times,
	                      bool loading, bool board, bool press_play ) {
		if( !m_chambers.start( m_events, imported, long_times ) )
			return false;

		// the screen over them.
		if( !install_screen( stats ) )
			return false;

		// open it in the badge's mode.
		// and the screen over the chambers.
		const run_mode_t mode = sample_mode( badge );
		m_events.dispatch( mode_changed_event_t{ mode, run_mode_t::run } );
		m_screen.set_badge( sample_badge( badge, mode ) );
		m_chambers.answer_after( loading ? 60 : 0 );

		if( !m_screen.open( ) )
			return false;

		if( board )
			m_screen.panel( ).show_board( true );

		if( press_play ) {
			m_cheats   = true;
			m_modpacks = true;

			return start_preflight( ) && m_screen.play( ) && m_preflight.holding( );
		}

		return true;
	}

	bool SampleCm::install_screen( const std::string& stats ) {
		// the browser selects Portal Carousel: it is the chamber Continue offers.
		Config&            config  = m_chambers.config( );
		const setting_id_t chamber = config.add( { menu::MenuScreen::last_chamber_setting, "client", "Menu",
		                                           "Last chamber", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		config.set_text( chamber, stats.empty( ) ? "sp_a1_intro2" : stats.c_str( ) );

		// the chambers answer the panel; Play, Practice and Watch too.
		cm::CmScreen::sources_t sources{ };
		sources.m_ui                 = &m_ui;
		sources.m_store              = &m_chambers.store( );
		sources.m_config             = &config;
		sources.m_events             = &m_events;
		sources.m_actions            = m_chambers.actions( );
		sources.m_actions.m_play     = member_callback< &SampleChambers::play >;
		sources.m_actions.m_practice = member_callback< &SampleChambers::practice >;
		sources.m_actions.m_watch    = member_callback< &SampleChambers::watch >;

		return m_screen.install( sources );
	}

	// Play goes through the check, as the client's does; its fixes change
	// the made-up setup.
	bool SampleCm::start_preflight( ) {
		preflight::preflight_actions_t actions{ };
		actions.m_context = this;
		actions.m_read    = member_callback< &SampleCm::read_setup >;
		actions.m_fix     = member_callback< &SampleCm::fix_setup >;

		if( !m_preflight.install( { &m_ui, &m_events, &m_state, actions } ) )
			return false;

		m_chambers.set_check( &m_preflight );

		return true;
	}

	void SampleCm::read_setup( preflight::setup_t& setup ) const {
		feature_flags_t available{ };
		available.fill( true );
		run_mode::game_setup_t game{ };
		game.m_cheats     = m_cheats;
		setup.m_values    = default_features( );
		setup.m_badge     = run_mode::make_badge( run_mode_t::run, setup.m_values, available, false, m_modpacks, game );
		setup.m_mode      = run_mode_t::run;
		setup.m_available = available;
	}

	bool SampleCm::fix_setup( preflight::fix_t fix, feature_t ) {
		// each fix changes the made-up setup and says what the game would do.
		if( fix == preflight::fix_t::cheats ) {
			// cheats off.
			m_cheats = false;
			m_ui.toast( "The game would run sv_cheats 0 now", toast_t::success );
		}

		else if( fix == preflight::fix_t::modpacks_off ) {
			m_modpacks = false;
			m_ui.toast( "The modpacks would come out now", toast_t::success );
		}

		else
			return false;

		m_preflight.refresh( );

		return true;
	}

	void SampleCm::frame( ) {
		// at the menu.
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}

	// without --cm play there is no check, and the start runs at once.
	bool SampleChambers::play( const char* map ) {
		if( !m_check )
			return start_chamber( map, nullptr );

		return m_check->start( { member_callback< &SampleChambers::start_chamber >, this, map, nullptr } );
	}

	bool SampleChambers::say( const char* format, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), format, map );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleChambers::start_chamber( const char* map, const char* ) {
		return say( "The game would start %s in challenge mode now", map );
	}

	bool SampleChambers::practice( const char* map ) {
		return say( "The game would switch to practice and start %s now", map );
	}

	bool SampleChambers::watch( const char* map ) {
		return say( "The game would play the PB demo of %s now", map );
	}

	bool SampleChambers::board( const char* map, cm::board_entry_t& entry ) {
		return m_boards.lookup( map, entry );
	}

	// each chamber's board: the real WR first, made-up runners spread up to
	// the board's time over 500 places (or 40 below the player), quickly at
	// first as on the real boards, and the player at their rank with their
	// PB. 500 runs show the row window scrolling a whole board.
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

		// most runs have a demo; some a video too.
		runner.m_demo_id = place % 7 == 3 ? 0 : 100000 + place;

		// the faster runs are the older ones.
		std::snprintf( entry.m_timestamp, sizeof( entry.m_timestamp ), "%04u-%02u-%02uT18:00:00",
		               ( 2026u - static_cast< unsigned >( place ) / 12u ) % 10000u,
		               12u - static_cast< unsigned >( place ) % 12u, 1u + static_cast< unsigned >( place ) * 7u % 28u );

		// coop runs have two, whose host older ones don't name.
		if( std::strncmp( chamber.m_map, "mp_", 3 ) == 0 )
			add_partner( place, entry );

		if( place % 3 == 0 )
			std::snprintf( runner.m_autorender_id, sizeof( runner.m_autorender_id ), "sample%04d",
			               static_cast< int >( place ) );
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

		// some partners uploaded a video of their own.
		if( place % 4 == 1 )
			std::snprintf( partner.m_youtube_id, sizeof( partner.m_youtube_id ), "partner%04d",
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

	bool SampleChambers::pending( const char*, bool ) const {
		return m_frames_left > 0;
	}

	std::size_t SampleChambers::history( const char* map, cm::pb_record_t* records, std::size_t capacity ) {
		return m_boards.history( map, records, capacity );
	}

	void SampleChambers::panel( const char* map, boards::board_panel_t& panel ) {
		m_boards.panel( map, panel, m_timer.comparison( ) );
	}

	// as in the client: the run becomes what the splits compare against.
	// without a network the sandbox shows the final-time-only note.
	bool SampleChambers::compare_run( const char* map, std::int32_t row ) {
		if( !m_boards.compare( map, row ) )
			return false;

		m_timer.set_comparison( timer::comparison_t::board_run );

		return true;
	}

	// as in the client: the player's run becomes the chosen one, then the
	// chamber would start with them as the recorded partner.
	bool SampleChambers::practice_partner( const char* map, std::int64_t demo ) {
		// the run whose demo was picked becomes the comparison.
		const auto* entries = m_boards.entries( map );

		if( !entries || !m_boards.compare_demo( map, demo ) )
			return false;

		m_timer.set_comparison( timer::comparison_t::board_run );

		// whose demo is it?
		const char* name = "this player";

		for( const leaderboard::board_entry_t& entry : *entries ) {
			for( const leaderboard::runner_t& runner : entry.m_runners ) {
				if( runner.m_demo_id == demo )
					name = runner.m_name;
			}
		}

		// the game is named what it would start.
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would start %s with %s as the recorded partner now", map, name );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	// the run at that place of a board and one of its two players; false when there is none.
	bool SampleChambers::picked_row( const char* map, std::int32_t row, std::int32_t runner,
	                                 boards::board_row_t& picked ) {
		const auto* entries = m_boards.entries( map );

		if( !entries || row < 0 || static_cast< std::size_t >( row ) >= entries->size( ) )
			return false;

		if( runner < 0 || runner > 1 )
			return false;

		picked = boards::entry_row( ( *entries )[ static_cast< std::size_t >( row ) ], row );

		return true;
	}

	// row is the place on the board, as in the client.
	bool SampleChambers::watch_run( const char* map, std::int32_t row, std::int32_t runner ) {
		boards::board_row_t picked{ };

		if( !picked_row( map, row, runner, picked ) || !picked.m_has_demo[ runner ] )
			return false;

		return say( "The game would download %s's run and play it now", picked.m_runners[ runner ] );
	}

	bool SampleChambers::watch_video( const char* map, std::int32_t row, std::int32_t runner ) {
		boards::board_row_t picked{ };

		if( !picked_row( map, row, runner, picked ) || !picked.m_has_video[ runner ] )
			return false;

		return say( "The browser would open %s's video now",
		            picked.m_coop ? picked.m_runners[ runner ] : picked.m_name );
	}

	std::uint32_t SampleChambers::revision( ) {
		// the browser reads it once a frame, so it counts the frames too.
		if( m_frames_left > 0 )
			--m_frames_left;

		return m_boards.revision( ) + ( m_frames_left > 0 ? 0 : 1 );
	}

	int SampleChambers::feature( feature_t which, bool& available ) const {
		available = true;
		return m_values[ static_cast< std::size_t >( which ) ];
	}

	bool SampleChambers::set_feature( feature_t which, int value ) {
		m_values[ static_cast< std::size_t >( which ) ] = value;
		return true;
	}
}
