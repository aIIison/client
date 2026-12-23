#include "sample_cm.h"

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
	namespace {
		// chapter 1, Incinerator and a coop chamber, as the public boards had
		// them (2026-12): the WR and its runner, and the board's time at the
		// player's rank plus 40, where the sample board ends. the player's PB,
		// attempts and rank are made up but where such a PB ranks; 0 for none.
		struct sample_chamber_t {
			const char*  m_map;
			double       m_pb;
			double       m_world_record;
			const char*  m_holder;
			double       m_tail;
			std::int32_t m_attempts;
			std::int32_t m_rank;
		};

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

		// the player's own board times (#166): Container Ride is better on the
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
		if( long_times )
			m_longer = 5000.0;

		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_cm_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );

		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// each chamber's attempts: resets, then 16 finished times, the PB and
		// a made-up spread above it of up to 8% (2 s at most). an imported
		// player has played none here yet.
		std::uint32_t total{ };

		for( std::size_t index = 0; !imported && index < sizeof( chambers ) / sizeof( chambers[ 0 ] ); ++index ) {
			const sample_chamber_t& chamber = chambers[ index ];

			const std::int32_t finished = chamber.m_attempts < static_cast< std::int32_t >( finished_count )
			                                  ? chamber.m_attempts
			                                  : static_cast< std::int32_t >( finished_count );
			for( std::int32_t reset = 0; reset < chamber.m_attempts - finished; ++reset )
				m_store.record_attempt( attempt( chamber.m_map, attempt_result_t::reset, 120 + reset ), nullptr, 0 );

			for( std::int32_t run = 0; run < finished; ++run ) {
				const double noise   = std::sin( ( run + 1 ) * 12.9898 + ( index + 1 ) * 78.233 ) * 43758.5453;
				const double pb      = chamber.m_pb + m_longer;
				const double spread  = std::min( 2.0, chamber.m_pb * 0.08 );
				const double seconds = static_cast< std::size_t >( run ) == pb_attempt
				                           ? pb
				                           : pb + 0.05 + ( noise - std::floor( noise ) ) * spread;
				m_store.record_attempt(
				    attempt( chamber.m_map, attempt_result_t::finished, ticks( seconds ),
				             static_cast< std::int64_t >( finished_count - static_cast< std::size_t >( run ) ) *
				                 86400 ),
				    nullptr, 0 );
			}

			total += static_cast< std::uint32_t >( chamber.m_attempts );
		}

		// the writes land on the store's worker; its cache shows them once it
		// caught up with Incinerator, the last single player chamber.
		const sample_chamber_t& incinerator = chambers[ 8 ];
		const auto              deadline    = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		chamber_stats_t         last{ };

		if( imported )
			import_times( );
		while( std::chrono::steady_clock::now( ) < deadline &&
		       ( !m_store.chamber( incinerator.m_map, timer::cm_category, last ) ||
		         ( imported ? last.m_board_pb_ticks == no_time
		                    : last.m_attempts < static_cast< std::uint32_t >( incinerator.m_attempts ) ) ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

		if( imported )
			std::printf( "sample store: imported from the boards\n" );
		else
			std::printf( "sample store: %u attempts\n", static_cast< unsigned >( total ) );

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
		fill_boards( !imported );

		return true;
	}

	cm::cm_actions_t SampleChambers::actions( ) {
		cm::cm_actions_t actions{ nullptr,      nullptr,  nullptr,    nullptr,      &board,  &feature,
		                          &set_feature, &panel,   &watch_run, &watch_video, nullptr, &compare_run,
		                          &revision,    &history, nullptr,    &pending,     nullptr, this };

		// the sample knows every coop player's robot at once (#1100).
		actions.m_partner_ready    = []( void*, const char*, std::int64_t ) { return cm::partner_ready_t::ready; };
		actions.m_practice_partner = &practice_partner;
		actions.m_partner_offered  = []( void* ) { return true; };

		// a few runners on each board are Steam friends (the first places,
		// the players of the sample finish screen's friends, and some partners).
		actions.m_friend_ids = []( void*, std::vector< std::uint64_t >& ids ) {
			ids = { 76561198000100001ull, 76561198000100003ull, 76561198000100005ull, 76561198000100014ull,
			        76561198000100055ull, 76561198000100080ull, 76561198000200002ull, 76561198000200003ull,
			        76561198000200007ull, 76561198000200064ull };

			return true;
		};

		// every runner has a picture but the ninth, whose Steam has none.
		actions.m_avatar = []( void*, std::uint64_t id, avatar_t& out ) {
			if( id % 9 == 0 )
				return avatar_status_t::none;

			draw_avatar( id, out );
			return avatar_status_t::ready;
		};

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

		// the browser selects Portal Carousel: it is the chamber Continue offers.
		Config&            config  = m_chambers.config( );
		const setting_id_t chamber = config.add( { menu::MenuScreen::last_chamber_setting, "client", "Menu",
		                                           "Last chamber", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		config.set_text( chamber, stats.empty( ) ? "sp_a1_intro2" : stats.c_str( ) );

		cm::CmScreen::sources_t sources{ };
		sources.m_ui                 = &m_ui;
		sources.m_store              = &m_chambers.store( );
		sources.m_config             = &config;
		sources.m_events             = &m_events;
		sources.m_actions            = m_chambers.actions( );
		sources.m_actions.m_play     = &play;
		sources.m_actions.m_practice = &practice;
		sources.m_actions.m_watch    = &watch;

		if( !m_screen.install( sources ) )
			return false;

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_events.dispatch( mode_changed_event_t{ mode, run_mode_t::run } );
		m_screen.set_badge( shown );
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

	// Play goes through the check, as the client's does; its fixes change
	// the made-up setup.
	bool SampleCm::start_preflight( ) {
		preflight::preflight_actions_t actions{ };
		actions.m_context = this;
		actions.m_read    = []( void* context, preflight::setup_t& setup ) {
            const auto&     sample = *static_cast< const SampleCm* >( context );
            feature_flags_t available{ };
            available.fill( true );
            run_mode::game_setup_t game{ };
            game.m_cheats  = sample.m_cheats;
            setup.m_values = default_features( );
            setup.m_badge  = run_mode::make_badge( run_mode_t::run, setup.m_values, available, false, sample.m_modpacks,
			                                          game );

            setup.m_mode      = run_mode_t::run;
            setup.m_available = available;
		};

		actions.m_fix = []( void* context, preflight::fix_t fix, feature_t ) {
			auto& sample = *static_cast< SampleCm* >( context );

			if( fix == preflight::fix_t::cheats ) {
				sample.m_cheats = false;
				sample.m_ui.toast( "The game would run sv_cheats 0 now", toast_t::success );
			}
			else if( fix == preflight::fix_t::modpacks_off ) {
				sample.m_modpacks = false;
				sample.m_ui.toast( "The modpacks would come out now", toast_t::success );
			}
			else
				return false;

			sample.m_preflight.refresh( );
			return true;
		};

		if( !m_preflight.install( { &m_ui, &m_events, &m_state, actions } ) )
			return false;

		m_chambers.set_check( &m_preflight );
		return true;
	}

	void SampleCm::frame( ) {
		// at the menu.
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}

	// the browser's actions run with the chambers as their context. without
	// --cm play there is no check, and the start runs at once.
	bool SampleCm::play( void* context, const char* map ) {
		preflight::PreflightScreen* check = static_cast< SampleChambers* >( context )->check( );
		return check ? check->start( { &start_chamber, context, map, nullptr } )
		             : start_chamber( context, map, nullptr );
	}

	bool SampleCm::start_chamber( void* context, const char* map, const char* ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would start %s in challenge mode now", map );
		static_cast< SampleChambers* >( context )->ui( ).toast( text, toast_t::success );

		return true;
	}

	bool SampleCm::practice( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would switch to practice and start %s now", map );
		static_cast< SampleChambers* >( context )->ui( ).toast( text, toast_t::success );

		return true;
	}

	bool SampleCm::watch( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would play the PB demo of %s now", map );
		static_cast< SampleChambers* >( context )->ui( ).toast( text, toast_t::success );

		return true;
	}

	bool SampleChambers::board( void* context, const char* map, cm::board_entry_t& entry ) {
		return static_cast< SampleChambers* >( context )->m_boards.lookup( map, entry );
	}

	// each chamber's board: the real WR first, made-up runners spread up to
	// the board's time over 500 places (or 40 below the player), quickly at
	// first as on the real boards, and the player at their rank with their
	// PB. 500 runs show the row window scrolling a whole board (#1097).
	void SampleChambers::fill_boards( bool own_times ) {
		for( const sample_chamber_t& chamber : chambers ) {
			const std::int32_t                        places  = std::max( chamber.m_rank + 40, 500 );
			const double                              pb      = chamber.m_pb > 0.0 ? chamber.m_pb + m_longer : 0.0;
			const double                              record  = chamber.m_world_record + m_longer * 0.2;
			const double                              slowest = chamber.m_tail + m_longer;
			std::vector< leaderboard::board_entry_t > entries( static_cast< std::size_t >( places ) );

			for( std::int32_t place = 0; place < places; ++place ) {
				leaderboard::board_entry_t& entry = entries[ static_cast< std::size_t >( place ) ];
				const bool                  you   = place + 1 == chamber.m_rank;
				const double                share = places > 1 ? static_cast< double >( place ) / ( places - 1 ) : 0.0;
				entry                             = { };
				entry.m_rank                      = place + 1;
				entry.m_score                     = static_cast< std::int32_t >(
                    std::lround( ( you ? pb : record + ( slowest - record ) * std::pow( share, 0.6 ) ) * 100.0 ) );
				entry.m_runner_count          = 1;
				entry.m_portals               = -1;
				leaderboard::runner_t& runner = entry.m_runners[ 0 ];

				if( you ) {
					copy_text( runner.m_profile, sample_profile );
					copy_text( runner.m_name, "You" );
				}
				else {
					// made-up profiles, never the player's.
					std::snprintf( runner.m_profile, sizeof( runner.m_profile ), "7656119800010%04d",
					               static_cast< int >( place ) );

					if( place == 0 )
						copy_text( runner.m_name, chamber.m_holder );
					else
						std::snprintf( runner.m_name, sizeof( runner.m_name ), "%s %d",
						               runner_names[ static_cast< std::size_t >( place ) %
						                             ( sizeof( runner_names ) / sizeof( runner_names[ 0 ] ) ) ],
						               static_cast< int >( place + 1 ) );
				}

				// most runs have a demo; some a video too.
				runner.m_demo_id = place % 7 == 3 ? 0 : 100000 + place;

				// the faster runs are the older ones.
				std::snprintf( entry.m_timestamp, sizeof( entry.m_timestamp ), "%04u-%02u-%02uT18:00:00",
				               ( 2026u - static_cast< unsigned >( place ) / 12u ) % 10000u,
				               12u - static_cast< unsigned >( place ) % 12u,
				               1u + static_cast< unsigned >( place ) * 7u % 28u );

				// coop runs have two, whose host older ones don't name.
				if( std::strncmp( chamber.m_map, "mp_", 3 ) == 0 ) {
					entry.m_runner_count = 2;
					entry.m_roles        = place % 5 != 4;

					if( place == 0 )
						copy_text( entry.m_runners[ 1 ].m_name, coop_holder );
					else
						std::snprintf( entry.m_runners[ 1 ].m_name, sizeof( entry.m_runners[ 1 ].m_name ),
						               place == 1 ? "Partner with a very long name %d" : "Partner %d",
						               static_cast< int >( place + 1 ) );

					// each player of a coop run has their own demo.
					runner.m_demo_id               = 100000 + place;
					entry.m_runners[ 1 ].m_demo_id = 200000 + place;
					std::snprintf( entry.m_runners[ 1 ].m_profile, sizeof( entry.m_runners[ 1 ].m_profile ),
					               "7656119800020%04d", static_cast< int >( place ) );

					// some partners uploaded a video of their own (#1100).
					if( place % 4 == 1 )
						std::snprintf( entry.m_runners[ 1 ].m_youtube_id, sizeof( entry.m_runners[ 1 ].m_youtube_id ),
						               "partner%04d", static_cast< int >( place ) );
				}

				if( place % 3 == 0 )
					std::snprintf( runner.m_autorender_id, sizeof( runner.m_autorender_id ), "sample%04d",
					               static_cast< int >( place ) );
			}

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

		if( !own_times )
			return;

		std::vector< leaderboard::score_t > scores;

		for( const sample_score_t& time : board_times ) {
			leaderboard::score_t score{ };
			copy_text( score.m_map, time.m_steam_id );
			copy_text( score.m_timestamp, time.m_timestamp );
			score.m_score = time.m_centiseconds;
			scores.push_back( score );
		}

		m_boards.set_scores( scores );

		std::vector< leaderboard::change_t > changes;

		for( const sample_score_t& time : carousel_changes ) {
			leaderboard::change_t change{ };
			copy_text( change.m_map, time.m_steam_id );
			copy_text( change.m_timestamp, time.m_timestamp );
			change.m_score = time.m_centiseconds;
			changes.push_back( change );
		}

		m_boards.set_changes( "sp_a1_intro2", changes );
	}

	// what the boards would answer for the player: their PB on every
	// chamber they finished (the sample PBs, set a few days apart) and
	// Portal Carousel's changelog, written the way the import writes them.
	void SampleChambers::import_times( ) {
		std::vector< leaderboard::score_t > scores;

		for( std::size_t index = 0; index < sizeof( chambers ) / sizeof( chambers[ 0 ] ); ++index ) {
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

		std::vector< leaderboard::change_t > changes;

		for( const sample_score_t& time : carousel_changes ) {
			leaderboard::change_t change{ };
			copy_text( change.m_map, time.m_steam_id );
			copy_text( change.m_timestamp, time.m_timestamp );
			change.m_score = time.m_centiseconds;
			changes.push_back( change );
		}

		std::vector< board_pb_t > pbs;
		std::vector< pb_t >       history;
		boards::import_pbs( scores, pbs );
		boards::import_history( "sp_a1_intro2", changes, history );
		m_store.import_board( timer::cm_category, pbs.data( ), pbs.size( ), history.data( ), history.size( ), nullptr,
		                      0 );
	}

	bool SampleChambers::pending( void* context, const char*, bool ) {
		return static_cast< SampleChambers* >( context )->m_frames_left > 0;
	}

	std::size_t SampleChambers::history( void* context, const char* map, cm::pb_record_t* records,
	                                     std::size_t capacity ) {
		return static_cast< SampleChambers* >( context )->m_boards.history( map, records, capacity );
	}

	void SampleChambers::panel( void* context, const char* map, boards::board_panel_t& panel ) {
		auto* sample = static_cast< SampleChambers* >( context );
		sample->m_boards.panel( map, panel, sample->m_timer.comparison( ) );
	}

	// as in the client: the run becomes what the splits compare against.
	// without a network the sandbox shows the final-time-only note.
	bool SampleChambers::compare_run( void* context, const char* map, std::int32_t row ) {
		auto* sample = static_cast< SampleChambers* >( context );
		if( !sample->m_boards.compare( map, row ) )
			return false;

		sample->m_timer.set_comparison( timer::comparison_t::board_run );
		return true;
	}

	// as in the client: the player's run becomes the chosen one, then the
	// chamber would start with them as the recorded partner (#857, #1100).
	bool SampleChambers::practice_partner( void* context, const char* map, std::int64_t demo ) {
		auto*       sample  = static_cast< SampleChambers* >( context );
		const auto* entries = sample->m_boards.entries( map );
		if( !entries || !sample->m_boards.compare_demo( map, demo ) )
			return false;

		sample->m_timer.set_comparison( timer::comparison_t::board_run );
		const char* name = "this player";

		for( const leaderboard::board_entry_t& entry : *entries ) {
			for( const leaderboard::runner_t& runner : entry.m_runners ) {
				if( runner.m_demo_id == demo )
					name = runner.m_name;
			}
		}

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would start %s with %s as the recorded partner now", map, name );
		sample->m_ui.toast( text, toast_t::success );

		return true;
	}

	// row is the place on the board, as in the client.
	bool SampleChambers::watch_run( void* context, const char* map, std::int32_t row, std::int32_t runner ) {
		auto*       sample  = static_cast< SampleChambers* >( context );
		const auto* entries = sample->m_boards.entries( map );
		if( !entries || row < 0 || static_cast< std::size_t >( row ) >= entries->size( ) || runner < 0 || runner > 1 )
			return false;

		const boards::board_row_t picked = boards::entry_row( ( *entries )[ static_cast< std::size_t >( row ) ], row );
		if( !picked.m_has_demo[ runner ] )
			return false;

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would download %s's run and play it now",
		               picked.m_runners[ runner ] );
		sample->m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleChambers::watch_video( void* context, const char* map, std::int32_t row, std::int32_t runner ) {
		auto*       sample  = static_cast< SampleChambers* >( context );
		const auto* entries = sample->m_boards.entries( map );
		if( !entries || row < 0 || static_cast< std::size_t >( row ) >= entries->size( ) || runner < 0 || runner > 1 )
			return false;

		const boards::board_row_t picked = boards::entry_row( ( *entries )[ static_cast< std::size_t >( row ) ], row );
		if( !picked.m_has_video[ runner ] )
			return false;

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The browser would open %s's video now",
		               picked.m_coop ? picked.m_runners[ runner ] : picked.m_name );
		sample->m_ui.toast( text, toast_t::success );

		return true;
	}

	std::uint32_t SampleChambers::revision( void* context ) {
		// the browser reads it once a frame, so it counts the frames too.
		auto& self = *static_cast< SampleChambers* >( context );
		if( self.m_frames_left > 0 )
			--self.m_frames_left;

		return self.m_boards.revision( ) + ( self.m_frames_left > 0 ? 0 : 1 );
	}

	int SampleChambers::feature( void* context, feature_t which, bool& available ) {
		available = true;
		return static_cast< SampleChambers* >( context )->m_values[ static_cast< std::size_t >( which ) ];
	}

	bool SampleChambers::set_feature( void* context, feature_t which, int value ) {
		static_cast< SampleChambers* >( context )->m_values[ static_cast< std::size_t >( which ) ] = value;
		return true;
	}
}
