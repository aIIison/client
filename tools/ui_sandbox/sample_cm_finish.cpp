#include "sample_cm_finish.h"

#include "../../tests/private_member.h"
#include "components.h"
#include "render/avatar_cache.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "sample_coop_lobby.h"
#include "sandbox_common.h"
#include "text.h"

#include <array>
#include <cstdint>
#include <vector>

namespace p2sr::sandbox {
	namespace {
		// what one sample attempt did: the segments, the golds before it and the final time, which ends the last
		// segment. the WR and the rank a PB that fast has are the public boards' (2026-12).
		struct sample_t {
			std::int32_t      m_segments[ 3 ];
			std::int32_t      m_golds[ 3 ];
			std::int32_t      m_ticks;
			std::int32_t      m_previous_pb;
			cm::board_entry_t m_board;
		};

		// Portal Gun's splits, and Doors' for coop.
		constexpr sample_t portal_gun{ { 312, 486, 666 }, { 318, 471, 672 }, 1464, 1491, { 1346, 74 } };
		constexpr sample_t doors{ { 120, 180, 189 }, { 126, 171, 192 }, 489, 504, { 374, 52 } };

		// the three splits, the sum of best with them. a segment that beats its gold sets a new one, unless the
		// attempt doesn't count.
		void add_splits( const sample_t& sample, bool golds, cm::finish_input_t& input,
		                 timer::live_split_t ( &splits )[ 3 ] ) {
			const char*  names[]{ "Entry", "Button", "Exit" };
			std::int32_t at{ };
			std::int32_t sum_of_best{ };

			// each segment, its time so far and its gold.
			for( std::size_t index = 0; index < 3; ++index ) {
				// the last one ends at the final time.
				const std::int32_t segment = index == 2 ? input.m_ticks - at : sample.m_segments[ index ];
				at += segment;
				copy_text( splits[ index ].m_split.m_name, names[ index ] );
				splits[ index ].m_split.m_ticks = at;
				splits[ index ].m_segment       = segment;
				splits[ index ].m_pb_delta      = no_time;
				splits[ index ].m_gold          = sample.m_golds[ index ];
				splits[ index ].m_new_gold      = golds && segment < sample.m_golds[ index ];
				sum_of_best += splits[ index ].m_new_gold ? segment : sample.m_golds[ index ];
			}

			// then the totals the view adds up.
			input.m_splits      = splits;
			input.m_split_count = 3;
			input.m_sum_of_best = sum_of_best;
		}

		// a partner that waited for the runner's portal, the door and a press.
		void add_partner_waits( partner_sync::log_t& log ) {
			using partner_sync::kind_t;
			using partner_sync::wait_t;

			// what the partner waited for, and at which tick.
			const partner_sync::event_t said[]{
			    { kind_t::waited, 30, 150, wait_t::portal },
			    { kind_t::waited, 7, 214, wait_t::door },
			    { kind_t::waited, 4, 220, wait_t::portal },  // under 0.10: not shown
			    { kind_t::waited, 18, 400, wait_t::press },
			};

			// record them as the client would.
			for( const partner_sync::event_t& event : said )
				partner_sync::record( log, event );
		}

		timer::live_split_t live_split( const char* name, std::int32_t ticks, std::int32_t segment,
		                                std::int32_t gold ) {
			timer::live_split_t split{ };
			copy_text( split.m_split.m_name, name );
			split.m_split.m_ticks = ticks;
			split.m_segment       = segment;
			split.m_pb_delta      = no_time;
			split.m_gold          = gold;
			split.m_new_gold      = segment < gold;

			return split;
		}

		// Doors finished in 6.28 against a PB of 6.33: the checkpoints the rows show, and each player's splits
		// (hits) against the PB's, with Orange's button, which Blue has no split for.
		void add_coop_splits( cm::finish_input_t& input, timer::live_split_t ( &checkpoints )[ 5 ],
		                      timer::row_players_t ( &players )[ 5 ] ) {
			// the splits each player reached, the PB's, and the rules' names.
			const timer::live_split_t hits[]{ live_split( "Ground Blue", 138, 138, 141 ),
			                                  live_split( "Ground Orange", 152, 152, 149 ),
			                                  live_split( "Portal", 236, 84, 92 ),
			                                  live_split( "Button Orange", 296, 60, 49 ),
			                                  live_split( "End Trigger Orange", 309, 73, 71 ),
			                                  live_split( "End Trigger Blue", 333, 97, 89 ),
			                                  live_split( "Flags Orange", 368, 35, 41 ),
			                                  live_split( "Flags Blue", 377, 44, 44 ) };

			const split_t compare[]{
			    { "Ground Blue", 141 },
			    { "Ground Orange", 149 },
			    { "Button Orange", 290 },
			    { "End Trigger Orange", 312 },
			    { "End Trigger Blue", 330 },
			    { "Flags Orange", 371 },
			    { "Flags Blue", 374 },
			};
			const char* rules[]{ "Ground Blue", "Ground Orange", "Portal", "Button Orange",
			                     "End Trigger Blue", "End Trigger Orange", "Flags Blue", "Flags Orange" };

			// the checkpoints the two share, each with both players' times.
			checkpoints[ 0 ] = live_split( "Ground", 152, 152, 149 );
			checkpoints[ 1 ] = live_split( "Portal", 236, 84, 92 );
			checkpoints[ 2 ] = live_split( "Button Orange", 296, 60, 49 );
			checkpoints[ 3 ] = live_split( "End Trigger", 333, 37, 40 );
			checkpoints[ 4 ] = live_split( "Flags", 377, 44, 44 );

			// who reached each checkpoint.
			for( std::size_t index = 0; index < 5; ++index )
				timer::row_players( checkpoints[ index ].m_split.m_name, { rules, 8 }, { hits, 8 }, { compare, 7 },
				                    players[ index ] );

			// then the run's totals over those checkpoints.
			input.m_ticks       = 377;
			input.m_previous_pb = 380;
			input.m_splits      = checkpoints;
			input.m_split_count = 5;
			input.m_players     = players;
			input.m_sum_of_best = 366;
		}

		// the states where the attempt isn't saved.
		void apply_unsaved( const std::string& state, cm::finish_input_t& input ) {
			// practice: no gold or time save column, no sum of best.
			if( state == "practice" ) {
				input.m_saved            = false;
				input.m_check.m_practice = true;
			}

			if( state != "cheated" && state != "unguarded" )
				return;

			const run_mode::reason_t reason = state == "cheated" ? run_mode::reason_t::cheats

			                                                     // cheats or an illegal fix: the run isn't saved.
			                                                     : run_mode::reason_t::fixes;
			input.m_saved                   = false;
			input.m_guarded                 = state == "cheated";
			input.m_check.m_not_legal       = run_mode::reason_bit( reason );
		}

		// the sample board assigns these profiles by place, including runners far outside both the top ten and
		// the player's neighbourhood.
		const std::vector< std::uint64_t > friends{ 76561198000100014ull, 76561198000100055ull, 76561198000100080ull,
		                                            76561198000100092ull, 76561198000100103ull };

		avatar_status_t friend_avatar( void*, std::uint64_t id, avatar_t& avatar ) {
			draw_avatar( id, avatar );
			return avatar_status_t::ready;
		}

		// the pictures on the board.
		AvatarCache cm::CmFinishScreen::* g_pictures{ };

		// what the timer measured the attempt against.
		using splits_t = std::array< split_t, max_store_splits >;
		char ( timer::Timer::*g_map )[ max_store_map ]{ };
		splits_t timer::Timer::* g_pb{ };
		std::size_t timer::Timer::* g_pb_count{ };
		std::int32_t timer::Timer::* g_pb_ticks{ };
		splits_t timer::Timer::* g_route{ };
		std::size_t timer::Timer::* g_route_count{ };
		splits_t timer::Timer::* g_golds{ };
		std::size_t timer::Timer::* g_gold_count{ };
		std::int32_t timer::Timer::* g_finish_gold{ };
		boards::RunCache boards::Boards::* g_board_runs{ };
	}

	SampleCmFinish::SampleCmFinish( Client& client, tests::FakeGame& game )
	    : m_chambers( client, game ), m_steam( friends ) {
	}

	SampleCmFinish::~SampleCmFinish( ) {
		m_screen.remove( );
	}

	bool SampleCmFinish::start( const std::string& state ) {
		// the chambers behind the panel.
		if( !m_chambers.start( ) )
			return false;

		// the attempt the panel shows, then its view.
		attempt_t attempt{ };
		make_attempt( state, attempt );
		cm::build_finish( attempt.m_input, m_view );
		set_comparisons( attempt.m_input );

		m_can_watch = state != "guest";

		if( !install_screen( state ) )
			return false;

		return open_at( state );
	}

	// the attempt as the timer would hand it over.
	void SampleCmFinish::make_attempt( const std::string& state, attempt_t& attempt ) {
		// which state is asked for decides the chamber and its sample.
		const bool guest = state == "guest";

		// partner: with a recorded partner that waited 12 s; partner-splits: the same on the Splits tab.
		const bool partner = state == "partner" || state == "partner-splits";
		const bool coop    = state == "coop";  // each player's splits against the PB's, on the Splits tab
		copy_text( m_state.m_map, guest || partner || coop ? "mp_coop_doors" : "sp_a1_intro3" );
		m_state.m_challenge_mode = true;

		const sample_t& sample = guest || partner || coop ? doors : portal_gun;

		cm::finish_input_t& input = attempt.m_input;

		// the final time and what it is compared with.
		input.m_map         = m_state.m_map;
		input.m_ticks       = sample.m_ticks;
		input.m_previous_pb = sample.m_previous_pb;

		if( state == "slower" )
			input.m_ticks = 1530;

		else if( state == "cheated" || state == "unguarded" )
			input.m_ticks = 1440;

		add_splits( sample, state != "cheated" && state != "unguarded", input, attempt.m_splits );

		// the run's flags.
		input.m_check          = { false, true, false, 0 };
		input.m_saved          = true;
		input.m_guarded        = true;
		input.m_board_known    = state != "noboard";
		input.m_board          = sample.m_board;
		input.m_coop_guest     = guest;
		input.m_partner_waited = partner ? 720 : 0;

		if( partner ) {
			add_partner_waits( attempt.m_partner_log );
			input.m_partner_sync = &attempt.m_partner_log;
		}

		apply_unsaved( state, input );

		if( coop )
			add_coop_splits( input, attempt.m_checkpoints, attempt.m_players );
	}

	bool SampleCmFinish::install_screen( const std::string& state ) {
		// without boards the board column says why.
		if( state == "noboard" )
			m_chambers.boards( ).switch_to( false );

		// --cm-finish splits-best, splits-wr and splits-run start the Splits tab at another comparison.
		timer::comparison_t named{ };
		const bool          compares = state.rfind( "splits-", 0 ) == 0 && timer::comparison_named( state.c_str( ) + 7, named );

		if( compares )
			m_client.get< timer::Timer >( ).set_comparison( named );

		// without the browser, which it goes in after.
		m_client.components( ).install( m_client.get< restart::Restart >( ) );
		m_screen.install( );

		if( !m_screen.installed( ) )
			return false;

		( m_screen.*g_pictures ).set_source( &friend_avatar, nullptr );

		if( state == "wr" || state == "friends" )
			m_client.config( ).set_text( m_client.config( ).find( cm::board_start_setting( ).m_name ), state.c_str( ) );

		return true;
	}

	// open it at the state asked for.
	bool SampleCmFinish::open_at( const std::string& state ) {
		if( !m_screen.open( m_view, m_can_watch ) )
			return false;

		// then what the state picks on it.
		const bool splits = state.rfind( "splits", 0 ) == 0 || state == "practice";

		if( splits || state == "coop" || state == "partner-splits" )
			m_screen.set_board_tab( static_cast< std::int32_t >( cm::finish_board_tab_t::splits ) );

		// splits-pick: PB at the start, then Best segments picked on the tab, which tweens the columns in.
		if( state == "splits-pick" )
			m_screen.choose_comparison( static_cast< std::int32_t >( timer::comparison_t::best_segments ) );

		if( state == "browse" )
			m_screen.pick_level( m_view.m_next );

		// submitted: once the client submits runs, this comes a few seconds later.
		if( state == "submitted" )
			m_screen.set_submit_line( "Submitted to portal2.sr" );

		return true;
	}

	void SampleCmFinish::frame( ) {
		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
		m_chambers.say_commands( );

		if( reopens( m_screen.showing( ), m_closed_frames ) )
			m_screen.open( m_view, m_can_watch );
	}

	// what the Splits tab compares against: a PB a little off the attempt at each split, the golds before it, the WR
	// known at its first split and its finish only, and no board run chosen.
	void SampleCmFinish::set_comparisons( const cm::finish_input_t& input ) {
		const std::size_t count = input.m_split_count;
		splits_t          pb{ };
		splits_t          golds{ };

		for( std::size_t index = 0; index < count; ++index ) {
			const timer::live_split_t& split = input.m_splits[ index ];
			pb[ index ] = golds[ index ] = split.m_split;
			pb[ index ].m_ticks += index % 2 == 0 ? 8 : -8;
			golds[ index ].m_ticks = split.m_gold;
		}

		// the last split is the finish.
		pb[ count - 1 ].m_ticks = input.m_previous_pb;

		timer::Timer& timer = m_client.get< timer::Timer >( );
		copy_text( timer.*g_map, input.m_map );
		timer.*g_pb = timer.*g_route = pb;
		timer.*g_pb_count = timer.*g_route_count = timer.*g_gold_count = count;
		timer.*g_pb_ticks                                              = input.m_previous_pb;
		timer.*g_golds                                                 = golds;
		timer.*g_finish_gold                                           = 0;

		// the run at the top of the board.
		const auto* entries = m_chambers.boards( ).entries( input.m_map );
		const auto& record  = entries->front( ).m_runners[ 0 ];
		split_t     entry   = pb[ 0 ];
		split_t     finish  = pb[ count - 1 ];
		finish.m_ticks      = input.m_board.m_world_record_ticks;
		entry.m_ticks       = input.m_splits[ 0 ].m_split.m_ticks * finish.m_ticks / input.m_ticks;

		boards::cached_run_t& run = ( m_chambers.boards( ).*g_board_runs )
		                                .take( { cm::map_index( input.m_map ), record.m_demo_id,
		                                         leaderboard::source_t::new_boards, record.m_changelog_id } );
		run.m_status = boards::run_status_t::ready;
		run.m_splits = { entry, finish };
	}
}

namespace p2sr {
	template struct tests::private_member_t< sandbox::g_pictures, &cm::CmFinishScreen::m_avatars >;
	template struct tests::private_member_t< sandbox::g_map, &timer::Timer::m_map >;
	template struct tests::private_member_t< sandbox::g_pb, &timer::Timer::m_pb_splits >;
	template struct tests::private_member_t< sandbox::g_pb_count, &timer::Timer::m_pb_split_count >;
	template struct tests::private_member_t< sandbox::g_pb_ticks, &timer::Timer::m_pb_ticks >;
	template struct tests::private_member_t< sandbox::g_route, &timer::Timer::m_route >;
	template struct tests::private_member_t< sandbox::g_route_count, &timer::Timer::m_route_count >;
	template struct tests::private_member_t< sandbox::g_golds, &timer::Timer::m_golds >;
	template struct tests::private_member_t< sandbox::g_gold_count, &timer::Timer::m_gold_count >;
	template struct tests::private_member_t< sandbox::g_finish_gold, &timer::Timer::m_finish_gold >;
	template struct tests::private_member_t< sandbox::g_board_runs, &boards::Boards::m_runs >;
}
