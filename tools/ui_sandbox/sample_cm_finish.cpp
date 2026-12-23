#include "sample_cm_finish.h"

#include "run/run_mode.h"
#include "sample_coop_lobby.h"
#include "text.h"

#include <cstdio>

namespace p2sr::sandbox {
	namespace {
		// about a second at 60 fps.
		constexpr int reopen_frames = 60;

	}

	SampleCmFinish::SampleCmFinish( Ui& ui ) : m_ui( ui ), m_chambers( ui ) {
	}

	SampleCmFinish::~SampleCmFinish( ) {
		m_screen.remove( );
	}

	bool SampleCmFinish::say( void* context, const char* text ) {
		// printed too, for a --timeline check of which keys acted (#1400).
		std::printf( "cm finish: %s\n", text );
		static_cast< SampleCmFinish* >( context )->m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleCmFinish::start( const std::string& state ) {
		if( !m_chambers.start( m_events ) )
			return false;

		const bool guest = state == "guest";

		// with a recorded partner that waited 12 s (#974); partner-splits: on
		// the Splits tab, the partner's waits under the splits (#1429).
		const bool partner_splits = state == "partner-splits";
		const bool partner        = state == "partner" || partner_splits;
		const bool coop = state == "coop";  // each player's splits against the PB's (#1101), on the Splits tab
		copy_text( m_state.m_map, guest || partner || coop ? "mp_coop_doors" : "sp_a1_intro3" );
		m_state.m_challenge_mode = true;

		// Portal Gun's splits (Doors' for a guest): the attempt's segments, the
		// golds before it and the final time, which ends the last segment.
		// a segment that beats its gold sets a new one, unless the attempt
		// doesn't count; the WR and the rank a PB that fast has are the public
		// boards' (2026-12).
		struct sample_t {
			std::int32_t      m_segments[ 3 ];
			std::int32_t      m_golds[ 3 ];
			std::int32_t      m_ticks;
			std::int32_t      m_previous_pb;
			cm::board_entry_t m_board;
		};

		constexpr sample_t portal_gun{ { 312, 486, 666 }, { 318, 471, 672 }, 1464, 1491, { 1346, 74 } };
		constexpr sample_t doors{ { 120, 180, 189 }, { 126, 171, 192 }, 489, 504, { 374, 52 } };
		const sample_t&    sample = guest || partner || coop ? doors : portal_gun;

		cm::finish_input_t input{ };
		input.m_map         = m_state.m_map;
		input.m_ticks       = sample.m_ticks;
		input.m_previous_pb = sample.m_previous_pb;

		if( state == "slower" )
			input.m_ticks = 1530;
		else if( state == "cheated" || state == "unguarded" )
			input.m_ticks = 1440;

		const char*         names[]{ "Entry", "Button", "Exit" };
		timer::live_split_t splits[ 3 ]{ };
		const bool          golds = state != "cheated" && state != "unguarded";
		std::int32_t        at{ };
		std::int32_t        sum_of_best{ };

		for( std::size_t index = 0; index < 3; ++index ) {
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

		input.m_splits         = splits;
		input.m_split_count    = 3;
		input.m_sum_of_best    = sum_of_best;
		input.m_check          = { false, true, false, 0 };
		input.m_saved          = true;
		input.m_guarded        = true;
		input.m_board_known    = state != "noboard";
		input.m_board          = sample.m_board;
		input.m_coop_guest     = guest;
		input.m_partner_waited = partner ? 720 : 0;

		// Doors with a partner that waited for the runner's portal, the door
		// and a press.
		partner_sync::log_t partner_log{ };

		if( partner ) {
			using partner_sync::kind_t;
			using partner_sync::wait_t;
			const partner_sync::event_t said[]{
			    { kind_t::waited, 30, 150, wait_t::portal },
			    { kind_t::waited, 7, 214, wait_t::door },
			    { kind_t::waited, 4, 220, wait_t::portal },  // under 0.10: not shown
			    { kind_t::waited, 18, 400, wait_t::press },
			};

			for( const partner_sync::event_t& event : said )
				partner_sync::record( partner_log, event );

			input.m_partner_sync = &partner_log;
		}

		// --cm-finish practice: the same attempt in practice mode, on the
		// splits tab: no gold or time save column, no sum of best (#1111).
		if( state == "practice" ) {
			input.m_saved            = false;
			input.m_check.m_practice = true;
		}

		if( state == "cheated" || state == "unguarded" ) {
			input.m_saved             = false;
			input.m_guarded           = state == "cheated";
			input.m_check.m_not_legal = 1u << static_cast< std::uint32_t >( state == "cheated"
			                                                                    ? run_mode::reason_t::cheats
			                                                                    : run_mode::reason_t::fixes );
		}

		// --cm-finish coop: Doors finished in 6.28 against a PB of 6.33. each
		// player's splits (hits) against the PB's, the checkpoints the rows
		// show, and Orange's button, which Blue has no split for.
		const auto live = []( const char* name, std::int32_t ticks, std::int32_t segment, std::int32_t gold ) {
			timer::live_split_t split{ };
			copy_text( split.m_split.m_name, name );
			split.m_split.m_ticks = ticks;
			split.m_segment       = segment;
			split.m_pb_delta      = no_time;
			split.m_gold          = gold;
			split.m_new_gold      = segment < gold;

			return split;
		};

		const timer::live_split_t hits[]{ live( "Ground Blue", 138, 138, 141 ),
		                                  live( "Ground Orange", 152, 152, 149 ),
		                                  live( "Portal", 236, 84, 92 ),
		                                  live( "Button Orange", 296, 60, 49 ),
		                                  live( "End Trigger Orange", 309, 73, 71 ),
		                                  live( "End Trigger Blue", 333, 97, 89 ),
		                                  live( "Flags Orange", 368, 35, 41 ),
		                                  live( "Flags Blue", 377, 44, 44 ) };
		const timer::live_split_t checkpoints[]{ live( "Ground", 152, 152, 149 ), live( "Portal", 236, 84, 92 ),
		                                         live( "Button Orange", 296, 60, 49 ),
		                                         live( "End Trigger", 333, 37, 40 ), live( "Flags", 377, 44, 44 ) };
		const split_t compare[]{ { "Ground Blue", 141 },        { "Ground Orange", 149 },    { "Button Orange", 290 },
		                         { "End Trigger Orange", 312 }, { "End Trigger Blue", 330 }, { "Flags Orange", 371 },
		                         { "Flags Blue", 374 } };
		const char*   rules[]{ "Ground Blue",      "Ground Orange",      "Portal",     "Button Orange",
		                       "End Trigger Blue", "End Trigger Orange", "Flags Blue", "Flags Orange" };
		timer::row_players_t players[ 5 ]{ };

		if( coop ) {
			for( std::size_t index = 0; index < 5; ++index )
				timer::row_players( checkpoints[ index ].m_split.m_name, rules, 8, hits, 8, compare, 7,
				                    players[ index ] );

			input.m_ticks       = 377;
			input.m_previous_pb = 380;
			input.m_splits      = checkpoints;
			input.m_split_count = 5;
			input.m_players     = players;
			input.m_sum_of_best = 366;
		}

		cm::build_finish( input, m_view );
		build_comparisons( input );

		cm::finish_actions_t actions{ };
		actions.m_context = this;
		actions.m_restart = []( void* context ) { return say( context, "The chamber would restart now" ); };
		actions.m_next    = []( void* context, const char* ) {
            return say( context, "The next chamber would start now" );
		};

		actions.m_leave = []( void* context ) {
			return say( context, "The game would leave the chamber; the chamber picked starts at the menu" );
		};

		actions.m_watch = []( void* context, const char* ) {
			return say( context, "This attempt's demo would play now" );
		};

		actions.m_comparison  = &comparison;
		actions.m_watch_board = []( void* context, const char*, std::int64_t ) {
			return say( context, "This leaderboard demo would play now" );
		};

		m_can_watch = !guest;

		// The sample board assigns these profiles by place, including runners
		// far outside both the top ten and the player's neighbourhood.
		actions.m_friend_ids = []( void*, std::vector< std::uint64_t >& ids ) {
			ids = { 76561198000100014ull, 76561198000100055ull, 76561198000100080ull, 76561198000100092ull,
			        76561198000100103ull };

			return true;
		};

		actions.m_avatar = []( void*, std::uint64_t id, avatar_t& avatar ) {
			draw_avatar( id, avatar );
			return avatar_status_t::ready;
		};

		// the level select's times and the board come from the sample
		// chambers; without boards the board column says why.
		cm::cm_actions_t browser = m_chambers.actions( );

		if( state == "noboard" ) {
			browser.m_board          = nullptr;
			browser.m_board_history  = nullptr;
			browser.m_board_panel    = nullptr;
			browser.m_board_revision = nullptr;
		}

		// the timer's Compare against, which the Splits tab starts at:
		// --cm-finish splits-best, splits-wr and splits-run pick another.
		setting_info_t compare_info{ timer::compare_setting,
		                             "client",
		                             "Timer",
		                             "Compare against",
		                             "",
		                             setting_type_t::choice,
		                             0.0,
		                             0.0,
		                             0.0,
		                             "pb" };
		compare_info.m_choices        = timer::comparison_choices( );
		compare_info.m_choice_count   = timer::comparison_count;
		const setting_id_t compare_id = m_config.find( timer::compare_setting ) != invalid_setting
		                                    ? m_config.find( timer::compare_setting )
		                                    : m_config.add( compare_info );
		const bool         splits_tab = state.rfind( "splits", 0 ) == 0;

		timer::comparison_t named{ };
		if( splits_tab && state.size( ) > 7 && timer::comparison_named( state.c_str( ) + 7, named ) )
			m_config.set_text( compare_id, timer::comparison_id( named ) );

		if( !m_screen.install(
		        { &m_ui, &m_events, actions, &m_chambers.store( ), browser, &m_chambers.boards( ), &m_config } ) )
			return false;

		if( state == "wr" || state == "friends" )
			m_config.set_text( m_config.find( cm::board_start_setting( ).m_name ), state.c_str( ) );

		if( !m_screen.open( m_view, m_can_watch ) )
			return false;

		if( splits_tab || state == "practice" || coop || partner_splits )
			m_screen.set_board_tab( static_cast< std::int32_t >( cm::finish_board_tab_t::splits ) );

		// --cm-finish splits-pick: PB at the start, then Best segments
		// picked on the tab, which tweens the columns in.
		if( state == "splits-pick" )
			m_screen.choose_comparison( static_cast< std::int32_t >( timer::comparison_t::best_segments ) );

		if( state == "browse" )
			m_screen.pick_level( m_view.m_next );

		return true;
	}

	void SampleCmFinish::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );

		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}

		if( ++m_closed_frames >= reopen_frames )
			m_screen.open( m_view, m_can_watch );
	}

	// what the Splits tab compares against (#1211), as the timer would build
	// each from the attempt: a PB a little off it at each split, the golds
	// before it added up, the WR known at its first split and its finish
	// only, and no board run chosen.
	void SampleCmFinish::build_comparisons( const cm::finish_input_t& input ) {
		const std::size_t count = input.m_split_count < max_store_splits ? input.m_split_count : max_store_splits;
		std::int32_t      golds{ };
		m_compares  = { };
		auto& pb    = m_compares[ static_cast< std::size_t >( timer::comparison_t::personal_best ) ];
		auto& best  = m_compares[ static_cast< std::size_t >( timer::comparison_t::best_segments ) ];
		auto& world = m_compares[ static_cast< std::size_t >( timer::comparison_t::world_record ) ];

		for( std::size_t index = 0; index < count; ++index ) {
			const split_t& split = input.m_splits[ index ].m_split;
			copy_text( pb.m_splits[ index ].m_name, split.m_name );
			pb.m_splits[ index ].m_ticks = index + 1 == count ? input.m_previous_pb
			                                                  : split.m_ticks + ( index % 2 == 0 ? 8 : -8 );
			golds += input.m_splits[ index ].m_gold;
			best.m_splits[ index ]         = pb.m_splits[ index ];
			best.m_splits[ index ].m_ticks = golds;
		}

		pb.m_count = best.m_count = count;
		pb.m_final                = input.m_previous_pb;
		best.m_final              = golds;
		world.m_final             = input.m_board.m_world_record_ticks;

		if( count > 1 ) {
			world.m_splits[ 0 ]         = pb.m_splits[ 0 ];
			world.m_splits[ 0 ].m_ticks = input.m_splits[ 0 ].m_split.m_ticks * world.m_final / input.m_ticks;
			world.m_splits[ 1 ]         = pb.m_splits[ count - 1 ];
			world.m_splits[ 1 ].m_ticks = world.m_final;
			world.m_count               = 2;
		}
	}

	std::size_t SampleCmFinish::comparison( void* context, timer::comparison_t comparison, split_t* splits,
	                                        std::size_t capacity, std::int32_t& final_ticks ) {
		const compare_t& from =
		    static_cast< SampleCmFinish* >( context )->m_compares[ static_cast< std::size_t >( comparison ) ];
		const std::size_t count = from.m_count < capacity ? from.m_count : capacity;
		final_ticks             = from.m_final;

		for( std::size_t index = 0; index < count; ++index )
			splits[ index ] = from.m_splits[ index ];

		return count;
	}
}
