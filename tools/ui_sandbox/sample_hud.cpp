#include "sample_hud.h"

#include "../../tests/private_member.h"
#include "callback.h"
#include "challenge_mode/cm_model.h"
#include "fullgame/fullgame_screen.h"
#include "hud/hud_connection.h"
#include "hud/hud_performance.h"
#include "hud/hud_position.h"
#include "hud/hud_status.h"
#include "run/run_mode.h"
#include "sandbox_common.h"
#include "screen_input.h"
#include "subtitles/subtitle_hud.h"
#include "takeover/takeover_hud.h"
#include "text.h"
#include "viewsnaps/viewsnap_hud.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// Doors' WR as the boards' segments give it: each player's splits, for --hud coop-splits --compare wr.
		constexpr split_t doors_record[]{
		    { "Ground Blue", 141 },
		    { "Ground Orange", 149 },
		    { "Portal", 241 },
		    { "Portal Entry", 262 },
		    { "End Trigger Blue", 293 },
		    { "End Trigger Orange", 312 },
		    { "Flags Orange", 371 },
		    { "Flags Blue", 374 },
		};

		boards::RunCache boards::Boards::* g_runs{ };

		// a board with its WR only; the runs have no demo. the changelog id leads to its splits.
		std::vector< leaderboard::board_entry_t > record_of( const char* name, std::int32_t centiseconds,
		                                                     std::int64_t changelog ) {
			leaderboard::board_entry_t entry{ };
			entry.m_rank                        = 1;
			entry.m_score                       = centiseconds;
			entry.m_runner_count                = 1;
			entry.m_runners[ 0 ].m_changelog_id = changelog;
			copy_text( entry.m_runners[ 0 ].m_name, name );

			return { entry };
		}

		// what plays and is measured nowhere but in the game.
		hud::Performance hud::PerformanceElement::* g_performance{ };
		demos::DemoValues boards::PlaybackControls::* g_demo_values{ };
		std::vector< demos::demo_moment_t > demos::DemoValues::* g_moments{ };

		// a demo of the sample's full-game run: its map and its length.
		struct run_demo_t {
			const char*  m_map;
			std::int32_t m_ticks;
		};

		// a single player run's first maps after the Container's start, Portal Gun in three demos (two reloads).
		constexpr run_demo_t run_demos[]{
		    { "sp_a1_intro1", 1404 },
		    { "sp_a1_intro2", 1578 },
		    { "sp_a1_intro3", 812 },
		    { "sp_a1_intro3", 240 },
		    { "sp_a1_intro3", 1131 },
		    { "sp_a1_intro4", 1820 },
		    { "sp_a1_intro5", 1702 },
		    { "sp_a1_intro6", 2190 },
		    { "sp_a1_intro6", 1514 },
		    { "sp_a1_intro7", 1650 },
		    { "sp_a1_wakeup", 3801 },
		    { "sp_a2_intro", 2433 },
		};

		// the one that plays: Portal Gun's second.
		constexpr std::size_t run_demo_playing = 3;

		bool follow_run( void*, fullgame::watched_t& run ) {
			run = { run_demo_playing, 0 };
			return true;
		}

		// a zone rule of the sample trigger set, anywhere: the sample splits by name.
		triggers::rule_t sample_zone( const char* name ) {
			triggers::rule_t rule;
			rule.m_name = name;
			rule.m_kind = triggers::rule_kind_t::zone;
			rule.m_zone = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };

			return rule;
		}
	}

	SampleHud::SampleHud( Client& client, tests::FakeGame& game ) : m_client( client ), m_game( game ) {
	}

	SampleHud::~SampleHud( ) {
		// removed in the reverse of the order they were installed in.
		m_playback.remove( );

		for( Component* const component : m_client.components( ).in_order( ) ) {
			if( hud::HudElementBase* const element = component->as_hud_element( ) )
				element->remove( );
		}

		m_fullgame.remove( );
		m_link.remove( );
		m_boards.remove( );
		m_client.components( ).remove( stage_t::start, stage_t::display );
		m_store.close( );

		// and the temp folder goes.
		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleHud::start( const std::string& badge, bool coop, bool grow, const std::string& compare,
	                       const std::string& layout ) {
		m_grow = grow;

		if( !open_store( ) )
			return false;

		// then the PBs and the timer over them.
		record_pbs( );

		if( !install_timer( ) )
			return false;

		play_session( );

		// the attempts land in the store on its worker; reopening waits for them.
		m_store.close( );

		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		if( coop && !link_partner( ) )
			return false;

		// the HUD and what is on it.
		if( !install_hud( ) )
			return false;

		if( layout.rfind( "viewsnap", 0 ) == 0 )
			show_viewsnap( layout );

		if( layout == "takeover" || layout == "takeover-cover" )
			show_takeover( layout == "takeover-cover" );

		if( layout.rfind( "subtitles", 0 ) == 0 )
			show_subtitles( layout );

		set_mode( badge, layout );
		set_up_game( coop );

		// then the run the layout asks for.
		if( layout == "fullgame" )
			return start_fullgame_run( );

		if( layout == "coop-splits" || layout == "coop-done" )
			return start_coop_splits( compare, layout == "coop-done" );

		if( layout == "coop-long" )
			return start_coop_long( );

		return start_carousel_run( compare, layout );
	}

	// a store in a temp folder of its own.
	bool SampleHud::open_store( ) {
		std::error_code error;
		const auto      path = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_hud_" +
		                    std::to_string( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );

		return m_store.open( m_folder.c_str( ) );
	}

	// the PBs the layouts compare against.
	void SampleHud::record_pbs( ) {
		// a Portal Carousel PB of 25.45 (1527 ticks) with Entry at 4.50 and Button at 13.20. --hud long uses an
		// hour-long PB with a long name, so the captures show how the split columns handle their longest values.
		const split_t  short_splits[]{ { "Entry", 270 }, { "Button", 792 }, { "Exit", 1527 } };
		const split_t  long_splits[]{ { "A very long split name that must not overlap anything", 216000 },
		                              { "Button", 252000 },
		                              { "Exit", 288000 } };
		const split_t* splits = m_grow ? long_splits : short_splits;
		record_pb( "sp_a1_intro2", "cm", m_grow ? 288000 : 1527, splits, 3 );

		// --hud coop-splits and coop-done: a Doors PB of 6.33 whose
		// players reached Ground, End Trigger and the flags each at their own
		// time, and a button only Orange presses.
		const split_t coop_splits[]{
		    { "Ground Blue", 141 },
		    { "Ground Orange", 149 },
		    { "Portal", 241 },
		    { "Button Orange", 290 },
		    { "End Trigger Orange", 312 },
		    { "End Trigger Blue", 330 },
		    { "Flags Orange", 371 },
		    { "Flags Blue", 374 },
		};
		record_pb( "mp_coop_doors", "cm", 380, coop_splits, std::size( coop_splits ) );

		// --hud coop-long: a Polarity PB of 16.33 with long split
		// names, which never reached Button Stick or End Trigger.
		const split_t long_coop_splits[]{ { "Catapult Landing Blue", 210 },
		                                  { "Catapult Landing Orange", 222 },
		                                  { "Excursion Funnel Reversal Button Orange", 405 },
		                                  { "Second Funnel Exit Orange", 690 },
		                                  { "Second Funnel Exit Blue", 702 } };
		record_pb( "mp_coop_tbeam_polarity", "cm", 980, long_coop_splits, std::size( long_coop_splits ) );

		// --hud fullgame: a Single Player PB of 58:58.00 whose first two maps
		// took 5:51.50 and 6:17.80, as a runner some way off the WR (54:54).
		const split_t fullgame_splits[]{ { "Container Ride", 21090 }, { "Portal Carousel", 22668 } };
		record_pb( "sp_a1_intro1", "fullgame:sp", 212280, fullgame_splits, 2 );
	}

	void SampleHud::record_pb( const char* map, const char* category, std::int32_t ticks, const split_t* splits,
	                           std::size_t count ) {
		attempt_t pb{ };
		std::snprintf( pb.m_map, sizeof( pb.m_map ), "%s", map );
		std::snprintf( pb.m_category, sizeof( pb.m_category ), "%s", category );
		pb.m_result     = attempt_result_t::finished;
		pb.m_ticks      = ticks;
		pb.m_started_at = 1;
		m_store.record_attempt( pb, splits, count );
	}

	bool SampleHud::install_timer( ) {
		// an attempt counts where Run mode finds these.
		m_game.m_variables = { { "sv_cheats", "0" }, { "host_timescale", "1" } };

		Components& components = m_client.components( );
		components.install( m_timer );
		components.install( m_attempts );
		components.install( m_client.get< run_mode::RunMode >( ) );
		m_timer.switch_to( true );
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );

		return m_attempts.works( ) && m_timer.works( ) && set_world_records( );
	}

	// the boards' WR of Portal Carousel is the real one, 23.63. Doors' has each player's splits too.
	bool SampleHud::set_world_records( ) {
		boards::boards_sources_t sources{ };
		sources.m_config = &m_client.config( );
		sources.m_store  = &m_store;

		if( !m_boards.install( sources ) )
			return false;

		m_boards.switch_to( true );

		const auto source = leaderboard::source_t::new_boards;
		m_boards.set_board( "sp_a1_intro2", record_of( "i spider", 2363, 1 ), board_status_t::ok, source, 1 );
		m_boards.set_board( "mp_coop_doors", record_of( "Doors", 623, 2 ), board_status_t::ok, source, 1 );

		boards::cached_run_t& doors = ( m_boards.*g_runs ).take( { cm::map_index( "mp_coop_doors" ), 0, source, 2 } );
		doors.m_status              = boards::run_status_t::ready;
		doors.m_splits.assign( std::begin( doors_record ), std::end( doors_record ) );

		return true;
	}

	// this session so far: resets on the way to Button (twice), Entry and
	// Exit, and finishes in 26.50 and 25.95. the session stats count them
	// before the timer ends each one, as in the client.
	void SampleHud::play_session( ) {
		m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		play_reset( 0, 1 );
		play_reset( 0, 2 );
		play_reset( 0, 0 );
		play_finish( 0, 1590 );
		play_reset( 0, 1 );
		play_finish( 0, 1557 );
	}

	// an attempt reset after this many of its splits.
	void SampleHud::play_reset( std::int32_t start, std::size_t reached ) {
		const char* names[]{ "Entry", "Button" };
		m_events.dispatch( cm_timer_start_event_t{ start } );

		for( std::size_t index = 0; index < reached; ++index )
			m_timer.split( names[ index ], start + 280 + static_cast< std::int32_t >( index ) * 530 );

		m_events.dispatch( restart_event_t{ "sp_a1_intro2", start + 1000 } );
	}

	void SampleHud::play_finish( std::int32_t start, std::int32_t ticks ) {
		m_events.dispatch( cm_timer_start_event_t{ start } );
		m_events.dispatch( cm_timer_stop_event_t{ start + ticks, ticks, true } );
	}

	// --hud coop: this player hosts, and the partner on the client has a
	// PB of 26.00 with Entry at 4.37 and Button at 13.50.
	bool SampleHud::link_partner( ) {
		const split_t partner[]{ { "Entry", 262 }, { "Button", 810 }, { "Exit", 1560 } };
		char          value[ coop::max_pb_setting + 1 ];

		if( !coop::format_pb_setting( "sp_a1_intro2", 1560, partner, 3, value, sizeof( value ) ) )
			return false;

		// the partner's PB is what its setting says.
		m_partner_pb = value;

		// a link whose partner is the made-up one.
		coop::link_sources_t link{ };
		link.m_events          = &m_events;
		link.m_timer           = &m_timer;
		link.m_context         = this;
		link.m_role            = []( void* ) { return coop_role_t::host; };
		link.m_partner         = []( void* ) { return coop_partner_t::p2sr; };
		link.m_send            = []( void*, const char* ) { return true; };
		link.m_set_setting     = []( void*, const char*, const char* ) { return true; };
		link.m_partner_setting = member_callback< &SampleHud::partner_setting >;

		m_link.switch_to( true );
		return m_link.install( link );
	}

	const char* SampleHud::partner_setting( const char* ) const {
		return m_partner_pb.c_str( );
	}

	// every element, also those whose feature doesn't run here; the layouts decide where each shows.
	bool SampleHud::install_hud( ) {
		m_client.components( ).install( m_fullgame );
		if( !m_fullgame.works( ) )
			return false;

		// a standing player's eyes, and a good link to the partner.
		m_game.m_eye_offset = vector_t{ 0.0f, 0.0f, 64.0f };
		m_game.m_connection = { coop_link_t::online, 0.042f, 0.0f, 0.0f };

		m_client.components( ).install( m_hud );
		m_hud.switch_to( true );
		bool joined = m_hud.works( );

		for( Component* const component : m_client.components( ).in_order( ) ) {
			hud::HudElementBase* const element = component->as_hud_element( );
			if( !element )
				continue;

			element->HudElementBase::install( );
			joined = element->problem( ).empty( ) && joined;
		}

		return joined;
	}

	// --hud viewsnap: Crazy Box's hard route, its first snap armed, its yaw locked and mouse smoothing on.
	// viewsnap-available: nothing armed yet. viewsnap-no-key: the same, and Arm next snap has no key.
	void SampleHud::show_viewsnap( const std::string& state ) {
		viewsnaps::hint_view_t view;
		view.m_shown = true;

		if( state == "viewsnap-available" || state == "viewsnap-no-key" ) {
			view.m_title = "Viewsnap available";
			view.m_label = "Route";
			view.m_move  = "Hard";

			if( state == "viewsnap-no-key" )
				view.m_note = "Arm next snap has no key. Bind one in Settings > Keys & mouse.";
			else
				view.m_key = "Mouse 4";
		}
		else {
			view.m_title = "Snap";
			view.m_step  = 1;
			view.m_steps = 2;
			view.m_label = "Move";
			view.m_move  = "1 up 1 right";
			view.m_lock  = "Yaw locked";
			view.m_note  = "Mouse smoothing is on: the snap may land a little off";
		}

		m_client.get< viewsnaps::ViewsnapHud >( ).show( view );
	}

	// --hud takeover: the run plays up to a portal; covered: it still hurries there.
	void SampleHud::show_takeover( bool covered ) {
		takeover::takeover_view_t view{ };
		view.m_covered = covered;
		view.m_line    = !covered;
		view.m_name    = "Blue portal 2";
		view.m_ticks   = 120;

		// the fourth try there.
		view.m_tries    = 3;
		view.m_best_gap = -14;
		m_client.get< takeover::TakeoverHud >( ).show( view );
	}

	// --hud subtitles: lines of ours, a quarter of a second a word.
	void SampleHud::show_subtitles( const std::string& state ) {
		const char* const text = state == "subtitles-long"
		                             ? "<clr:29,172,214>Wheatley: This one goes on for longer than a page holds. The page ends "
		                               "where a sentence does, so nothing is torn apart in the middle of a thought. What "
		                               "comes after it waits for its turn, and then it fades in where this one was."
		                             : "<clr:163,193,173>GLaDOS: The cube is dropped when I say incinerator.";

		subtitles::subtitle_t subtitle = subtitles::parse_subtitle( text );

		std::vector< subtitles::word_time_t > times;
		for( std::size_t word = 0; word < subtitle.m_words.size( ); ++word )
			times.push_back( { static_cast< std::uint16_t >( word * 25 ), static_cast< std::uint16_t >( word * 25 + 24 ) } );

		const subtitles::SpokenLine timed{ std::move( subtitle ), { times.data( ), times.size( ) } };
		const subtitles::SpokenLine plain{ subtitles::parse_subtitle( "<clr:255,201,4>Defective Turret: Is anyone there?" ), {} };

		subtitles::line_view_t views[ 2 ]{ { 1, &timed, timed.at( 1.4f ) }, { 2, &plain, {} } };
		m_client.get< subtitles::SubtitleHud >( ).show( views, state == "subtitles-two" ? 2 : 1 );
	}

	// the badge and its mode. --hud practice and takeover: practice mode, which the badge says too.
	void SampleHud::set_mode( const std::string& badge, const std::string& layout ) {
		const bool practice = layout == "practice" || layout.rfind( "takeover", 0 ) == 0 ||
		                      layout.rfind( "subtitles", 0 ) == 0;
		const std::string       badge_state = badge.empty( ) && practice ? "practice" : badge;
		const run_mode_t        mode        = sample_mode( badge_state );
		const run_mode::badge_t shown       = sample_badge( badge_state, mode );
		m_client.get< hud::StatusElement >( ).set_badge( shown.m_text, shown.m_level );

		if( mode == run_mode_t::practice )
			m_events.dispatch( mode_changed_event_t{ mode, run_mode_t::run } );
	}

	void SampleHud::set_up_game( bool coop ) {
		m_state.m_interval_per_tick = default_interval_per_tick;
		m_state.m_demo_recording    = !m_grow;
		m_state.m_player.m_known    = true;

		if( coop )
			m_state.m_coop_role = coop_role_t::host;
	}

	// --hud fullgame: a run 2.32 behind after Portal Carousel, now in Portal Gun.
	bool SampleHud::start_fullgame_run( ) {
		play_map( m_events, m_state, m_frame, "sp_a1_intro1", 100, 100 + 21150 );
		play_map( m_events, m_state, m_frame, "sp_a1_intro2", 0, 1657 );
		std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "sp_a1_intro3" );
		m_events.dispatch( map_loaded_event_t{ m_state.m_map } );
		m_events.dispatch( level_start_event_t{ m_state.m_map, 0 } );
		m_state.m_tick = 0;
		m_fullgame_run = true;

		return true;
	}

	// loads a challenge mode map and starts its timer at tick 1000, against --compare's comparison.
	void SampleHud::start_chamber_run( const char* map, const std::string& compare ) {
		std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
		m_state.m_challenge_mode = true;
		m_events.dispatch( map_loaded_event_t{ map } );

		timer::comparison_t comparison{ };

		if( timer::comparison_named( compare.c_str( ), comparison ) )
			m_timer.set_comparison( comparison );

		m_events.dispatch( level_start_event_t{ map, 1000 } );
		m_events.dispatch( cm_timer_start_event_t{ 1000 } );
	}

	// --hud coop-splits: a Doors run 5.75 in, Blue ahead at the ground
	// with a gold, End Trigger reached by Orange only, the flags by
	// neither; coop-done: the same run finished in 6.28.
	bool SampleHud::start_coop_splits( const std::string& compare, bool done ) {
		start_chamber_run( "mp_coop_doors", compare );

		// the live splits, then how far the run has got.
		const split_t live[]{
		    { "Ground Blue", 138 },
		    { "Ground Orange", 152 },
		    { "Portal", 236 },
		    { "Button Orange", 296 },
		    { "End Trigger Orange", 309 },
		    { "End Trigger Blue", 333 },
		    { "Flags Orange", 368 },
		    { "Flags Blue", 377 },
		};

		for( std::size_t index = 0; index < ( done ? 8u : 5u ); ++index )
			m_timer.split( live[ index ].m_name, 1000 + live[ index ].m_ticks );

		// the HUD sees the run going before it ends, as in the game.
		m_state.m_tick = 1370;
		m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );

		if( done )
			m_events.dispatch( cm_timer_stop_event_t{ 1377, 377, true } );

		m_state.m_tick = done ? 1377 : 1345;

		return true;
	}

	// --hud coop-long: Polarity 12.33 in. both players past Catapult Landing, Orange's button pressed, Blue at Button
	// Stick (a split the PB never reached, so its row shows only now) and Orange out of the second funnel; End
	// Trigger, which the PB never reached either, has no row.
	bool SampleHud::start_coop_long( ) {
		// the set names the splits, so their rows are ordered as a runner's would be.
		triggers::trigger_set_t set;
		set.m_name           = "Polarity";
		set.m_maps           = { "mp_coop_tbeam_polarity" };
		set.m_default_action = triggers::action_t::split;

		for( const char* name :
		     { "Catapult Landing Blue", "Catapult Landing Orange", "Excursion Funnel Reversal Button Orange",
		       "Button Stick Blue", "Button Stick Orange", "Second Funnel Exit Blue", "Second Funnel Exit Orange",
		       "End Trigger Blue", "End Trigger Orange" } )
			set.m_rules.push_back( sample_zone( name ) );

		// the set must be in before the map loads.
		if( !m_matcher.set( set, true, "cm" ) )
			return false;

		// the run reaches them.
		start_chamber_run( "mp_coop_tbeam_polarity", "" );
		const split_t live[]{ { "Catapult Landing Blue", 205 },
		                      { "Catapult Landing Orange", 226 },
		                      { "Excursion Funnel Reversal Button Orange", 398 },
		                      { "Button Stick Blue", 520 },
		                      { "Second Funnel Exit Orange", 681 } };

		for( const split_t& split : live )
			m_timer.split( split.m_name, 1000 + split.m_ticks );

		m_state.m_tick = 1740;

		return true;
	}

	// a run of Portal Carousel 18.00 in, two splits done, ahead of the PB.
	bool SampleHud::start_carousel_run( const std::string& compare, const std::string& layout ) {
		start_chamber_run( "sp_a1_intro2", compare );

		// the splits so far, and the tick the run stands at.
		if( m_grow ) {
			// --hud long: hour-long splits.
			m_timer.split( "A very long split name that must not overlap anything", 1000 + 216000 );
			m_timer.split( "Button", 1000 + 252000 );
		}

		else {
			m_timer.split( "Entry", 1264 );
			m_timer.split( "Button", 1781 );
		}

		m_state.m_tick = 1000 + ( m_grow ? 288000 : 1080 );

		// which demo state the layout asks for.
		m_clean   = layout == "clean" || layout == "leave-clean";
		m_no_bar  = layout == "nobar";
		m_leave   = layout == "leave" || layout == "leave-clean";
		m_maps    = layout == "maps";
		m_demo    = m_clean || m_no_bar || m_leave || m_maps || layout == "demo";
		m_present = layout == "present";

		return !m_demo || play_demo( );
	}

	// the run as a demo playing back, with the playback bar.
	bool SampleHud::play_demo( ) {
		if( m_maps && !play_run( ) )
			return false;

		// named as the demo the bar says is playing.
		m_playback.set_demo( "sample.dem", m_maps ? "Run 4/12" : "Portal Carousel" );
		m_state.m_demo_playback  = true;
		m_state.m_demo_recording = false;

		// the menus that it needs aren't in this client, so it goes in by itself.
		m_playback.install( );

		if( !m_playback.problem( ).empty( ) )
			return false;

		// the demo loads, and the HUD makes room for the bar once it shows.
		m_state.m_loading = true;
		m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );
		m_state.m_loading = false;

		return true;
	}

	// --hud maps: the demo is one of a full-game run's.
	bool SampleHud::play_run( ) {
		// the run's demos, each from where the one before ended.
		fullgame::watch_bounds_t   bounds;
		std::vector< std::string > paths;
		std::int32_t               ticks = 0;

		bounds.m_start_ticks = 19686;

		for( const run_demo_t& demo : run_demos ) {
			bounds.m_times.push_back( { ticks, 0, demo.m_ticks, demo.m_map } );
			paths.push_back( std::to_string( paths.size( ) ) );
			ticks += demo.m_ticks;
		}

		bounds.m_end_demo = static_cast< std::int32_t >( std::size( run_demos ) ) - 1;
		bounds.m_end_tick = run_demos[ bounds.m_end_demo ].m_ticks;

		// the full-game timer follows them.
		if( !m_fullgame.watch( follow_run, nullptr, bounds ) )
			return false;

		// a list starts with its first demo that plays.
		boards::DemoWatch::sources_t sources{ };
		sources.m_events = &m_events;
		sources.m_back   = []( void* ) {};
		sources.m_play   = []( void*, const char* path, const char* ) {
            return path == std::to_string( run_demo_playing );
		};

		boards::DemoWatch& watch = m_client.get< fullgame::FullgameScreen >( ).watch( );
		watch.install( sources );

		return watch.play_list( paths, "Run" );
	}

	void SampleHud::tick( ) {
		++m_frame;
		move_player( );

		// --hud long: the run jumps ten minutes on and a demo starts.
		if( m_grow && m_frame == 240 ) {
			m_state.m_tick += 600 * 60;
			m_state.m_demo_recording = true;
		}

		drive_demo( );

		if( m_fullgame_run )
			++m_state.m_tick;

		// frames around 60 FPS with some jitter and a hitch every two seconds,
		// for the performance overlay's numbers and graphs.
		const double frame = static_cast< double >( m_frame );
		const float  jitter =
		    static_cast< float >( std::sin( frame * 0.9 ) * 0.0008 + std::sin( frame * 0.11 ) * 0.0025 );
		const float frame_time = 1.0f / 60.0f + jitter + ( m_frame % 120 == 60 ? 0.018f : 0.0f );
		add_latencies( );
		m_events.dispatch( frame_event_t{ m_frame, frame_time, &m_state } );

		drive_editor( );
	}

	// moving forward and to the right, firing; a slow wobble so the speed changes.
	void SampleHud::move_player( ) {
		const float wobble          = static_cast< float >( std::sin( static_cast< double >( m_frame ) * 0.05 ) ) * 10.0f;
		m_state.m_player.m_velocity = { 290.0f + wobble, 87.0f, 96.0f };

		// in Portal Carousel's first room, looking a little down and left (the readouts).
		m_state.m_player.m_position = { -1243.52f + wobble * 0.1f, 418.06f, -127.97f };
		m_state.m_player.m_angles   = { 12.48f, -97.31f + wobble * 0.05f, 0.0f };
		m_state.m_player.m_buttons  = sdk::IN_FORWARD | sdk::IN_MOVERIGHT | sdk::IN_ATTACK;

		// a scroll-wheel jump every one and a half seconds: one command,
		// one frame, which the HUD keeps lit for hud_inputs_hold.
		m_state.m_player.m_buttons_seen = m_state.m_player.m_buttons | ( m_frame % 90 == 0 ? sdk::IN_JUMP : 0u );

		if( !m_demo )
			return;

		// a demo's player does the same.
		demos::demo_moment_t moment{ };
		moment.m_position                    = m_state.m_player.m_position;
		moment.m_velocity                    = m_state.m_player.m_velocity;
		moment.m_angles                      = m_state.m_player.m_angles;
		moment.m_buttons                     = m_state.m_player.m_buttons;
		moment.m_buttons_seen                = m_state.m_player.m_buttons_seen;
		m_playback.*g_demo_values.*g_moments = { moment };
	}

	// latencies that waver with the frames; --hud present: to the present alone, and no render time.
	void SampleHud::add_latencies( ) {
		hud::Performance& performance = m_client.get< hud::PerformanceElement >( ).*g_performance;
		const double      frame       = static_cast< double >( m_frame );

		// under two frames from the input to the screen (one to the
		// present), wavering, and late after the hitch every two seconds.
		const float delay = ( m_present ? 0.9f : 1.6f ) * 1000.0f / 60.0f + 2.0f +
		                    static_cast< float >( std::sin( frame * 0.37 ) * 0.9 ) +
		                    ( m_frame % 120 == 61 ? 14.0f : 0.0f );
		performance.add_latency( { delay, m_present ? latency_kind_t::to_present : latency_kind_t::to_screen } );

		// the driver's times come 16 frames at once.
		if( m_present || m_frame % 16 != 0 )
			return;

		for( std::int32_t back = 0; back < 16; ++back ) {
			const float render = 5.8f + static_cast< float >( std::sin( ( frame - back ) * 0.21 ) * 0.6 );
			performance.add_latency( { render, latency_kind_t::render } );
		}
	}

	// what happens to a demo's layout as its frames go by.
	void SampleHud::drive_demo( ) {
		if( m_clean && m_frame == 25 )
			m_ui.toast( "A notice over the demo" );

		if( m_clean && m_frame == 30 )
			m_playback.set_clean( true );

		// the speed and the inputs at the bottom edge, which the HUD lifts
		// clear of the bar while it shows.
		if( m_demo && m_frame == 2 )
			show_bottom_elements( );

		if( m_no_bar && m_frame == 30 )
			m_playback.set_bar_hidden( true );

		if( m_leave && m_frame == 32 )
			m_playback.key( ui_key::escape );

		if( m_maps && m_frame == 20 )
			m_playback.key( ui_key::m );
	}

	void SampleHud::show_bottom_elements( ) {
		for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index ) {
			const std::string& id = m_hud.registry( ).element( index )->m_id;

			if( id == "speed" || id == "inputs" )
				m_hud.registry( ).set_visible( index, true );
		}
	}

	bool SampleHud::add_elements( const std::vector< std::string >& documents ) {
		for( std::size_t index = 0; index < documents.size( ); ++index ) {
			hud::hud_element_t element{ "sandbox_element_" + std::to_string( index ),
			                            documents[ index ],
			                            "Sandbox element " + std::to_string( index + 1 ),
			                            0.4f,
			                            0.25f + 0.25f * static_cast< float >( index ),
			                            true };
			element.m_source = "Sandbox";

			if( !m_hud.registry( ).add( element ) )
				return false;
		}

		return true;
	}

	bool SampleHud::set_options( const std::vector< std::string >& words ) {
		hud::HudRegistry& registry = m_hud.registry( );

		for( std::size_t word = 0; word + 2 < words.size( ); word += 3 ) {
			std::size_t index = 0;

			while( index < registry.count( ) && registry.element( index )->m_id != words[ word ] )
				++index;

			// "visible 1" shows it in every layout (an element off by
			// default, the readouts), "visible 0" hides it.
			if( words[ word + 1 ] == "visible" && index < registry.count( ) )
				set_shown( index, words[ word + 2 ] == "1" );

			else if( !set_option( index, words[ word + 1 ], words[ word + 2 ] ) )
				return false;

			m_select = words[ word ];
		}

		return true;
	}

	void SampleHud::set_shown( std::size_t index, bool shown ) {
		hud::HudRegistry& registry = m_hud.registry( );

		for( std::size_t layout = 0; layout < hud::layout_count; ++layout ) {
			hud::placement_t placement = registry.placement( index, static_cast< hud::layout_id_t >( layout ) );
			placement.m_visible        = shown;
			registry.set_placement( index, static_cast< hud::layout_id_t >( layout ), placement );
		}
	}

	// read as the layout's setting would read it; a value the option
	// doesn't take leaves it at its default.
	bool SampleHud::set_option( std::size_t index, const std::string& name, const std::string& value ) {
		// what the option's setting would parse to.
		hud::HudRegistry&          registry = m_hud.registry( );
		const hud::option_table_t  table    = registry.options( index );
		const std::size_t          option   = table.find( name.c_str( ) );
		const std::string          text     = name + "=" + value;
		const hud::option_values_t parsed   = hud::parse_options( table, text.c_str( ) );

		if( index == registry.count( ) || option == table.count( ) )
			return false;

		// in every layout: the run picks its own a few frames in.
		for( std::size_t layout = 0; layout < hud::layout_count; ++layout ) {
			hud::option_values_t values = registry.values( index, static_cast< hud::layout_id_t >( layout ) );
			values[ option ]            = parsed[ option ];
			registry.set_values( index, static_cast< hud::layout_id_t >( layout ), values );
		}

		return true;
	}
}

namespace p2sr {
	template struct tests::private_member_t< sandbox::g_runs, &boards::Boards::m_runs >;
	template struct tests::private_member_t< sandbox::g_performance, &hud::PerformanceElement::m_performance >;
	template struct tests::private_member_t< sandbox::g_demo_values, &boards::PlaybackControls::m_values >;
	template struct tests::private_member_t< sandbox::g_moments, &demos::DemoValues::m_moments >;
}
