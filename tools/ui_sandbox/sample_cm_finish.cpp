#include "sample_cm_finish.h"

#include "run_mode/run_mode.h"
#include "sample_coop_lobby.h"
#include "text.h"

namespace p2sr::sandbox {
	namespace {
		// about a second at 60 fps.
		constexpr int reopen_frames = 60;
	}

	SampleCmFinish::SampleCmFinish( Ui& ui )
	    : m_ui( ui ), m_chambers( ui ) {
	}

	SampleCmFinish::~SampleCmFinish( ) {
		m_screen.remove( );
	}

	bool SampleCmFinish::say( void* context, const char* text ) {
		static_cast< SampleCmFinish* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleCmFinish::start( const std::string& state ) {
		if( !m_chambers.start( m_events ) )
			return false;

		const bool guest   = state == "guest";
		const bool partner = state == "partner";  // with a recorded partner that waited 12 s (#974)
		copy_text( m_state.m_map, guest || partner ? "mp_coop_doors" : "sp_a1_intro3" );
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
		const sample_t&    sample = guest || partner ? doors : portal_gun;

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
		if( state == "cheated" || state == "unguarded" ) {
			input.m_saved             = false;
			input.m_guarded           = state == "cheated";
			input.m_check.m_not_legal = 1u << static_cast< std::uint32_t >( state == "cheated" ? run_mode::reason_t::cheats : run_mode::reason_t::fixes );
		}
		cm::build_finish( input, m_view );

		cm::finish_actions_t actions{ };
		actions.m_context = this;
		actions.m_restart = []( void* context ) {
			return say( context, "The chamber would restart now" );
		};
		actions.m_next = []( void* context, const char* ) {
			return say( context, "The next chamber would start now" );
		};
		actions.m_leave = []( void* context ) {
			return say( context, "The game would leave the chamber; the chamber picked starts at the menu" );
		};
		actions.m_watch = []( void* context, const char* ) {
			return say( context, "This attempt's demo would play now" );
		};
		actions.m_watch_board = []( void* context, const char*, std::int64_t ) {
			return say( context, "This leaderboard demo would play now" );
		};
		m_can_watch = !guest;
		// The sample board assigns these profiles by place, including runners
		// far outside both the top ten and the player's neighbourhood.
		actions.m_friend_ids = []( void*, std::vector< std::uint64_t >& ids ) {
			ids = { 76561198000100014ull, 76561198000100055ull, 76561198000100080ull, 76561198000100092ull, 76561198000100103ull };
			return true;
		};
		actions.m_avatar = []( void*, std::uint64_t id, lobby_avatar_t& avatar ) {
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
		if( !m_screen.install( { &m_ui, &m_events, actions, &m_chambers.store( ), browser, &m_chambers.boards( ), &m_config } ) )
			return false;
		if( state == "wr" || state == "friends" )
			m_config.set_text( m_config.find( cm::board_start_setting( ).m_name ), state.c_str( ) );
		if( !m_screen.open( m_view, m_can_watch ) )
			return false;
		if( state == "splits" )
			m_screen.set_board_tab( static_cast< std::int32_t >( cm::finish_board_tab_t::splits ) );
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
}
