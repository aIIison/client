#include "callback.h"
#include "config.h"
#include "events.h"
#include "game_maps.h"
#include "practice/practice_screen.h"
#include "screen_input.h"
#include "takeover/takeover.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <string>

// the Practice screen: its rows, its starts, and the cards of its recorded partner and its takeover.
namespace p2sr::tests {
	namespace {
		// the map as the screen selects it; -1 for one it doesn't have.
		std::int32_t map_index( const char* file ) {
			std::size_t  chapter{ };
			std::int32_t index{ };

			return practice::find_map( file, chapter, index ) ? index : -1;
		}

		// rows per chapter, numbered; a map's chapter and index.
		bool test_practice_rows( ) {
			practice::map_row_t rows[ practice::max_rows ]{ };

			// the chapters hold every map but the two coop hubs, Tube Ride and Long Fall. a search doesn't find those.
			const std::size_t total = practice::build_rows( 0, cm::chapter_count, "", rows, practice::max_rows );
			bool              left  = total == game_map_count - 4;

			for( const char* file : { "mp_coop_lobby_2", "mp_coop_lobby_3", "sp_a2_bts6", "sp_a3_00" } )
				left = left && map_index( file ) == -1;

			for( const char* name : { "hub", "tube ride", "long fall" } )
				left = left && practice::build_rows( 0, cm::chapter_count, name, rows, practice::max_rows ) == 0;

			// so the calibration course is followed by the first chamber.
			practice::build_rows( 9, 10, "", rows, practice::max_rows );
			const bool course = text_is( rows[ 0 ].m_file, "mp_coop_start" ) && text_is( rows[ 1 ].m_number, "02" ) &&
			                    text_is( rows[ 1 ].m_file, "mp_coop_doors" );

			// chapter 5 ends with the core; chapter 1 is numbered.
			const std::size_t five = practice::build_rows( 4, 5, "", rows, practice::max_rows );
			const bool        core = five > 1 && text_is( rows[ five - 2 ].m_file, "sp_a2_bts5" ) &&
			                  text_is( rows[ five - 1 ].m_file, "sp_a2_core" );
			const std::size_t first    = practice::build_rows( 0, 1, "", rows, practice::max_rows );
			const bool        numbered = first > 1 && text_is( rows[ 0 ].m_number, "01" ) &&
			                      text_is( rows[ 1 ].m_number, "02" ) && text_is( rows[ 0 ].m_file, "sp_a1_intro1" );

			// a map is found by name.
			std::size_t  chapter{ };
			std::int32_t index{ };
			const bool   found = practice::find_map( "mp_coop_doors", chapter, index ) && chapter == 9 &&
			                   game_maps( )[ index ].m_file == std::string{ "mp_coop_doors" } &&
			                   !practice::find_map( "nope", chapter, index ) &&
			                   !practice::find_map( nullptr, chapter, index );

			return left && course && core && numbered && found;
		}

		// what the practice action was asked: the map, " cm" in challenge mode.
		bool practice_start( void* context, const char* map, bool challenge ) {
			auto& log = *static_cast< std::string* >( context );
			log += map;
			log += challenge ? " cm;" : ";";

			return true;
		}

		// the Challenge mode switch starts maps in challenge mode, and is kept: a screen installed again starts with it
		// on. the log goes on from the starts before.
		bool challenge_switch_is_kept( Config& config, const services_t& services,
		                               const practice::PracticeScreen::sources_t& sources,
		                               practice::PracticeScreen& screen, const std::string& log ) {
			const setting_id_t challenge = config.find( practice::PracticeScreen::challenge_setting );
			screen.set_challenge( true );
			const bool cm = challenge != invalid_setting && config.toggle( challenge ) &&
			                screen.start_map( "sp_a1_intro3" ) && log == "sp_a3_03;mp_coop_doors;sp_a1_intro3 cm;";
			screen.remove( );
			practice::PracticeScreen again;
			again.use( services );
			const bool kept = again.install( sources ) && again.challenge( );
			again.set_challenge( false );
			const bool off = !config.toggle( challenge ) && again.start_map( "sp_a1_intro4" ) &&
			                 log == "sp_a3_03;mp_coop_doors;sp_a1_intro3 cm;sp_a1_intro4;";
			again.remove( );

			return cm && kept && off;
		}

		// it opens at the last map, keys move through it, Enter starts it in
		// practice, in challenge mode by default, and remembers it; no frame while closed.
		bool test_practice_screen( ) {
			// the screen with a log of its starts.
			Ui          ui;
			Config      config;
			Events      events;
			std::string log;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_config  = &config;
			sources.m_actions = { &practice_start, &log };
			const services_t services{ &events, &config, nullptr, &ui };
			screen.use( services );

			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			// the Challenge mode switch is on until the player turns it off.
			const bool fresh = screen.challenge( );
			screen.set_challenge( false );

			// it opens at the last map.
			const setting_id_t last = config.find( practice::PracticeScreen::last_map_setting );
			config.set_text( last, "sp_a2_bts5" );
			const bool opened = screen.open( ) && ui.showing( practice::PracticeScreen::screen_id ) &&
			                    screen.chapter( ) == 4 &&
			                    screen.selected( ) == map_index( "sp_a2_bts5" ) &&
			                    events.listener_count( event_t::frame ) == 1;
			screen.close( );
			const bool closed = !ui.showing( practice::PracticeScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == 0;

			// Right: the next chapter's first map; Down and Up; Enter starts it.
			screen.open( );
			screen.key( 92 );
			const bool next = screen.chapter( ) == 5 &&
			                  screen.selected( ) == map_index( "sp_a3_01" );
			screen.key( 93 );
			screen.key( 93 );
			screen.key( 91 );
			screen.key( 72 );
			const bool started = log == "sp_a3_03;" && text_is( config.text( last ), "sp_a3_03" );

			// coop courses are there too; Escape closes it.
			screen.select_chapter( 9 );
			const bool coop = screen.row_count( ) > 0 && text_is( screen.rows( )[ 0 ].m_file, "mp_coop_start" );
			screen.key( 81 );
			const bool escaped = !screen.showing( ) && events.listener_count( event_t::frame ) == 0;

			// the console's start selects the map, open or not.
			const bool console = screen.start_map( "mp_coop_doors" ) && screen.chapter( ) == 9 &&
			                     !screen.start_map( "nope" ) && log == "sp_a3_03;mp_coop_doors;";

			return fresh && opened && closed && next && started && coop && escaped && console &&
			       challenge_switch_is_kept( config, services, sources, screen, log );
		}

		// a session started here comes back at its chamber: open_at selects the map, an unknown one keeps the last.
		bool test_practice_return( ) {
			// the screen with a log of its starts.
			Ui          ui;
			Config      config;
			Events      events;
			std::string log;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_config  = &config;
			sources.m_actions = { &practice_start, &log };
			screen.use( { &events, &config, nullptr, &ui } );

			if( !screen.install( sources ) )
				return false;

			config.set_text( config.find( practice::PracticeScreen::last_map_setting ), "sp_a1_intro3" );

			// open at once.
			const bool at = screen.open_at( "sp_a2_bts5" ) && screen.chapter( ) == 4 &&
			                screen.selected( ) == map_index( "sp_a2_bts5" );
			screen.close( );

			// closing remembered the map it showed, so an unknown map opens there.
			const bool unknown = screen.open_at( "my_workshop_map" ) && screen.chapter( ) == 4 &&
			                     screen.selected( ) == map_index( "sp_a2_bts5" ) &&
			                     std::strcmp( config.text( config.find( practice::PracticeScreen::last_map_setting ) ),
			                                  "sp_a2_bts5" ) == 0;
			screen.close( );

			screen.remove( );
			return at && unknown && log.empty( );
		}

		// a search lists every chapter's maps, over a paused map only its own kind's, and ends with a chapter or as the
		// screen opens again.
		bool test_practice_search( ) {
			// the screen with a log of its starts.
			Ui          ui;
			Config      config;
			Events      events;
			std::string log;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_config  = &config;
			sources.m_actions = { &practice_start, &log };
			screen.use( { &events, &config, nullptr, &ui } );

			if( !screen.install( sources ) || !screen.open_at( "sp_a1_intro3" ) )
				return false;

			// one of chapter 5, picked at once, with its place in that chapter.
			screen.search( "neurotoxin SAB" );
			const bool one = screen.row_count( ) == 1 && screen.selected( ) == map_index( "sp_a2_bts5" ) &&
			                 text_is( screen.rows( )[ 0 ].m_number, "03" );

			// ten single player chambers and three of coop's. Down goes through them, Enter starts one.
			screen.search( "laser" );
			const bool both = screen.row_count( ) == 13 && screen.selected( ) == map_index( "sp_a2_laser_intro" ) &&
			                  text_is( screen.rows( )[ 12 ].m_file, "mp_coop_tbeam_laser_1" );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool started = log == "sp_a2_laser_stairs cm;";

			// nothing found: no chamber, and no start.
			screen.search( "no such chamber" );
			screen.key( ui_key::enter );
			const bool none = screen.row_count( ) == 0 && screen.selected( ) == -1 && log == "sp_a2_laser_stairs cm;";

			// the chapter it was at ends it.
			screen.select_chapter( 0 );
			const bool chapter = screen.row_count( ) > 1 && screen.selected( ) == map_index( "sp_a1_intro1" );

			// so does opening again.
			screen.search( "laser" );
			screen.close( );
			const bool again = screen.open_at( "sp_a1_intro3" ) && screen.selected( ) == map_index( "sp_a1_intro3" );
			screen.close( );

			// over a coop map, coop's three.
			screen.open_over_map( "mp_coop_doors", true, false );
			screen.search( "laser" );
			const bool coop = screen.row_count( ) == 3 && screen.selected( ) == map_index( "mp_coop_laser_2" );

			screen.remove( );
			std::printf( "    practice search: one %d both %d started %d none %d chapter %d again %d coop %d\n", one, both,
			             started, none, chapter, again, coop );

			return one && both && started && none && chapter && again && coop;
		}

		// what the partner card asked: the maps, the robot set, a revision.
		struct partner_card_t {
			std::string                    m_log;
			robot_t                        m_player{ robot_t::blue };
			recorded_partner::demo_state_t m_demo{ recorded_partner::demo_state_t::downloading };
			std::uint32_t                  m_revision{ };
			int                            m_retries{ };
			int                            m_partner_starts{ };
		};

		bool practice_nothing( void*, const char*, bool ) {
			return true;
		}

		const char* start_card_partner( void* context, const char*, bool ) {
			++static_cast< partner_card_t* >( context )->m_partner_starts;
			return nullptr;
		}

		void retry_card_partner( void* context, bool ) {
			auto& card = *static_cast< partner_card_t* >( context );
			++card.m_retries;
			card.m_demo = recorded_partner::demo_state_t::downloading;
		}

		bool partner_offered( void* ) {
			return true;
		}

		void card_partner_run( void* context, const char* map, bool, practice::partner_run_t& run ) {
			auto& card = *static_cast< partner_card_t* >( context );
			card.m_log += std::string( map ) + ( run.m_player == robot_t::orange ? " orange;" : ";" );
			run.m_demo  = card.m_demo;
			run.m_ticks = 1054;
			copy_text( run.m_runners, "a & b (WR)" );
		}

		robot_t card_robot( void* context ) {
			return static_cast< partner_card_t* >( context )->m_player;
		}

		void set_card_robot( void* context, robot_t robot ) {
			static_cast< partner_card_t* >( context )->m_player = robot;
		}

		std::uint32_t card_revision( void* context ) {
			return static_cast< partner_card_t* >( context )->m_revision;
		}

		// the demo's states as the card words them.
		bool demo_states_worded( ) {
			using recorded_partner::demo_state_t;

			return text_is( practice::demo_text( demo_state_t::no_demo, robot_t::blue ),
			                "No demo of the blue robot" ) &&
			       text_is( practice::demo_text( demo_state_t::failed, robot_t::orange ), "Couldn't be downloaded" ) &&
			       text_is( practice::demo_text( demo_state_t::unknown, robot_t::orange ), "Waiting for the board" );
		}

		// the partner is picked by default and Enter starts with it; a failed demo takes the choice back until Retry
		// download asks again, and a new screen remembers it.
		bool start_choice_follows_demo( practice::PracticeScreen& screen, Events& events, partner_card_t& card,
		                                const services_t&                          services,
		                                const practice::PracticeScreen::sources_t& sources ) {
			game_state_t state{ };
			const int    starts = card.m_partner_starts;
			screen.key( ui_key::enter );
			const bool with_partner = screen.start_with_partner( ) && card.m_partner_starts == starts + 1;
			card.m_demo             = recorded_partner::demo_state_t::failed;
			++card.m_revision;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool failed = !screen.start_with_partner( ) && !screen.set_start_partner( true );
			screen.download_partner( );
			const bool retried = card.m_retries == 1 &&
			                     screen.partner_run( ).m_demo == recorded_partner::demo_state_t::downloading &&
			                     screen.set_start_partner( true );

			// the start choice is remembered: a new screen starts with the partner too.
			screen.remove( );
			practice::PracticeScreen again;
			again.use( services );
			const bool kept = again.install( sources ) && again.open_at( "mp_coop_doors" ) && again.start_with_partner( );
			again.remove( );

			std::printf( "    practice partner choice: with %d failed %d retried %d kept %d\n", with_partner, failed,
			             retried, kept );

			return with_partner && failed && retried && kept;
		}

		// on a coop map with a recorded partner offered, the card shows
		// the partner's run, its time and its demo, You play sets the robot,
		// and the demo is shown again as its download goes.
		bool test_practice_partner_card( ) {
			// the screen, with a card that answers for the partner.
			Ui             ui;
			Config         config;
			Events         events;
			partner_card_t card;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_config                     = &config;
			sources.m_actions                    = { &practice_nothing, &card };
			sources.m_actions.m_start_partner    = &start_card_partner;
			sources.m_actions.m_download_partner = &retry_card_partner;
			sources.m_actions.m_partner_offered  = &partner_offered;
			sources.m_actions.m_partner_run      = &card_partner_run;
			sources.m_actions.m_player_robot     = &card_robot;
			sources.m_actions.m_set_player_robot = &set_card_robot;
			sources.m_actions.m_partner_revision = &card_revision;
			const services_t services{ &events, &config, nullptr, &ui };
			screen.use( services );

			if( !screen.install( sources ) )
				return false;

			// a single-player map asks nothing.
			config.set_text( config.find( practice::PracticeScreen::last_map_setting ), "sp_a1_intro3" );
			const bool single = screen.open( ) && card.m_log.empty( );

			// Doors: the WR's partner, downloading.
			const bool doors = screen.start_map( "mp_coop_doors", true ) && card.m_log == "mp_coop_doors;" &&
			                   text_is( screen.partner_run( ).m_runners, "a & b (WR)" ) &&
			                   screen.partner_run( ).m_ticks == 1054 &&
			                   screen.partner_run( ).m_demo == recorded_partner::demo_state_t::downloading;

			// You play Orange: asked again, for the other robot.
			screen.set_player_robot( robot_t::orange );
			const bool orange = card.m_player == robot_t::orange && screen.partner_run( ).m_player == robot_t::orange &&
			                    card.m_log == "mp_coop_doors;mp_coop_doors orange;";

			// frames ask again only once the revision moves.
			game_state_t state{ };
			screen.open( );
			card.m_log.clear( );
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool idle = card.m_log.empty( );
			card.m_demo     = recorded_partner::demo_state_t::ready;
			++card.m_revision;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool ready = card.m_log == "mp_coop_doors orange;" &&
			                   screen.partner_run( ).m_demo == recorded_partner::demo_state_t::ready;

			const bool choice = start_choice_follows_demo( screen, events, card, services, sources );
			const bool words  = demo_states_worded( );
			std::printf(
			    "    practice partner card: single %d doors %d orange %d idle %d ready %d choice %d words %d\n", single,
			    doors, orange, idle, ready, choice, words );

			return single && doors && orange && idle && ready && choice && words;
		}

		// what the screen started and asked for, and what the full run says of its demos.
		struct starts_t {
			std::string                    m_log;
			std::uint32_t                  m_revision{ };
			const char*                    m_problem{ };
			recorded_partner::demo_state_t m_full_run{ recorded_partner::demo_state_t::ready };
		};

		bool log_start( void* context, const char*, bool challenge ) {
			static_cast< starts_t* >( context )->m_log += challenge ? "cm;" : "story;";
			return true;
		}

		const char* log_partner_start( void* context, const char*, bool challenge ) {
			static_cast< starts_t* >( context )->m_log += challenge ? "partner;" : "full run;";
			return nullptr;
		}

		void log_download( void* context, bool challenge ) {
			static_cast< starts_t* >( context )->m_log += challenge ? "download WR;" : "download run;";
		}

		// the WR's demo is there.
		void answer_partner_run( void* context, const char*, bool challenge, practice::partner_run_t& run ) {
			const starts_t& starts = *static_cast< starts_t* >( context );
			copy_text( run.m_runners, challenge ? "the WR's" : "the full run's" );
			run.m_demo = recorded_partner::demo_state_t::ready;

			if( challenge )
				return;

			run.m_demo        = starts.m_full_run;
			run.m_problem     = starts.m_problem;
			run.m_to_download = starts.m_full_run == recorded_partner::demo_state_t::unknown;
		}

		std::uint32_t starts_revision( void* context ) {
			return static_cast< starts_t* >( context )->m_revision;
		}

		// what the Takeover block answers and was asked.
		struct takeover_answers_t {
			std::string   m_log;
			const char*   m_problem{ };
			std::uint32_t m_revision{ };
			bool          m_partner{ };

			// a run of ten seconds, and the moment picked in it.
			takeover::run_timeline_t m_run{ 600, 570, { }, { }, {} };
			std::int32_t             m_point{ 285 };
		};

		takeover_answers_t& answers_of( void* context ) {
			return *static_cast< takeover_answers_t* >( context );
		}

		void answer_takeover_run( void* context, const char*, robot_t, bool partner, practice::takeover_run_t& run ) {
			takeover_answers_t& answers = answers_of( context );
			answers.m_partner           = partner;
			run.m_problem               = answers.m_problem;
			run.m_demo                  = answers.m_problem ? ghost::demo_state_t::failed : ghost::demo_state_t::ready;
			run.m_timeline              = &answers.m_run;
			run.m_point                 = answers.m_point;
		}

		bool log_takeover_start( void* context ) {
			answers_of( context ).m_log += "takeover;";
			return true;
		}

		bool log_map_start( void* context, const char*, bool ) {
			answers_of( context ).m_log += "map;";
			return true;
		}

		practice::practice_actions_t takeover_actions( takeover_answers_t& answers ) {
			practice::practice_actions_t actions{ };
			actions.m_context = &answers;
			actions.m_start   = &log_map_start;

			practice::takeover_actions_t& takeover = actions.m_takeover;
			takeover.m_offered                     = []( void* ) { return true; };
			takeover.m_look_away                   = []( void* ) {};
			takeover.m_run                         = &answer_takeover_run;
			takeover.m_start                       = &log_takeover_start;
			takeover.m_revision                    = []( void* context ) { return answers_of( context ).m_revision; };
			takeover.m_retry                       = []( void* context ) { answers_of( context ).m_log += "retry;"; };
			takeover.m_pick                        = []( void* context, std::int32_t ticks ) {
                answers_of( context ).m_point = ticks;
			};

			return actions;
		}

		// the Takeover block by its keys: the start with it and remembered, the point and the lead-in, all in the
		// shared settings. Start takes over as the map loads, and starts nothing while the run can't be played.
		bool test_practice_takeover( ) {
			Ui                 ui;
			Config             config;
			Events             events;
			takeover_answers_t answers;

			answers.m_run.m_points.push_back( { 126, 126, takeover::point_kind_t::pickup, "Cube" } );
			const setting_id_t lead_in = config.add( { takeover::lead_in_setting, "client", "Practice", "Lead-in", "",
			                                           setting_type_t::decimal, 5.0, 0.0, 5.0, nullptr } );

			practice::PracticeScreen screen;

			screen.use( { &events, &config, nullptr, &ui } );

			if( !screen.install( { &config, takeover_actions( answers ) } ) || !screen.open( ) )
				return false;

			// from the beginning first; T takes over, but not without challenge mode.
			screen.set_challenge( false );
			screen.key( ui_key::t );
			const bool needs_challenge = !screen.takeover( ).chosen( );
			screen.set_challenge( true );
			const bool off = !screen.takeover( ).chosen( ) && screen.start( ) && answers.m_log == "map;";
			screen.key( ui_key::t );
			const bool on = screen.takeover( ).chosen( ) &&
			                config.toggle( config.find( practice::TakeoverCard::start_setting ) );

			// back to what happened before, on by a tick, and the last thing stays the last. the lead-in goes around.
			screen.key( ui_key::page_up );
			const bool cube = answers.m_point == 126 && text_is( screen.takeover( ).timeline( ).since( ), "Cube" );
			screen.key( ui_key::period );
			screen.key( ui_key::page_down );
			const bool picked = cube && answers.m_point == 127 &&
			                    text_is( screen.takeover( ).timeline( ).since( ), "0.01 s after Cube" );
			screen.key( ui_key::l );
			const bool shortest = config.decimal( lead_in ) == 0.0f;
			screen.key( ui_key::l );
			const bool longer = config.decimal( lead_in ) == 0.1f &&
			                    screen.takeover( ).lead_in( ).row( ).m_number == 0.1f;

			answers.m_log.clear( );
			const bool started = screen.start( ) && answers.m_log == "map;takeover;";

			// its download failed: nothing starts, and D tries again.
			answers.m_problem = "The run's demo couldn't be downloaded.";
			++answers.m_revision;
			game_state_t state{ };
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			answers.m_log.clear( );
			const bool refused = !screen.start( );
			screen.key( ui_key::d );
			const bool retried = answers.m_log == "retry;";

			std::printf( "    practice takeover: challenge %d off %d on %d point %d lead-in %d %d start %d %d %d\n",
			             needs_challenge, off, on, picked, shortest, longer, started, refused, retried );

			return needs_challenge && off && on && picked && shortest && longer && started && refused && retried &&
			       !answers.m_partner;
		}

		// the timeline's numbers: what its controls do with the point, and what it says of one.
		bool test_takeover_timeline( ) {
			practice::TakeoverTimeline timeline;
			takeover::run_timeline_t   run{ 600, 570, { }, { }, {} };
			run.m_points.push_back( { 126, 126, takeover::point_kind_t::pickup, "Cube" } );

			// 4.75 into it: - and + go to the next tenth, Alt by one tick, and nothing goes past the ends.
			timeline.show( run, 285, 60 );
			const bool steps = timeline.stepped( 1.0 ) == 288 && timeline.stepped( -1.0 ) == 282 && timeline.stepped( 0.1 ) == 286 &&
			                   timeline.stepped( 100.0 ) == 570 && timeline.stepped( -100.0 ) == 0;

			const bool places = timeline.at( 0.5f ) == 300 && timeline.at( 1.0f ) == 570 && timeline.at( 0.0f ) == 0;
			const bool typed  = timeline.typed( "3.5" ) == 210 && timeline.typed( "0:03.50" ) == 210 && timeline.typed( "99" ) == 570 &&
			                   timeline.typed( "-4" ) == 0 && timeline.typed( "soon" ) == 285;
			const bool says = text_is( timeline.row( ).m_value, "4.75" ) && text_is( timeline.since( ), "2.65 s after Cube" );

			// back to the cube, from there to the start, and on to it again.
			const bool back = timeline.jumped( -1 ) == 126 && timeline.jumped( 1 ) == 285;
			timeline.show( run, 126, 60 );
			const bool start = timeline.jumped( -1 ) == 0;
			timeline.show( run, 60, 60 );
			const bool before = text_is( timeline.since( ), "1.00 s after the start" );
			timeline.show( run, 0, 60 );
			const bool whole = text_is( timeline.since( ), "The whole run plays" ) && timeline.jumped( 1 ) == 126;

			if( !steps || !places || !typed || !says || !back || !start || !before || !whole )
				std::printf( "    takeover timeline: steps %d places %d typed %d says %d back %d start %d before %d whole %d\n",
				             steps, places, typed, says, back, start, before, whole );

			return steps && places && typed && says && back && start && before && whole;
		}

		// with the Challenge mode switch off the partner is the full run's. while that can't start the map starts alone,
		// and the remembered choice comes back with the partner.
		bool test_practice_full_run_partner( ) {
			using recorded_partner::demo_state_t;

			// the screen with a partner offered and ready.
			Ui       ui;
			Config   config;
			Events   events;
			starts_t starts;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_config                     = &config;
			sources.m_actions                    = { &log_start, &starts };
			sources.m_actions.m_start_partner    = &log_partner_start;
			sources.m_actions.m_partner_offered  = &partner_offered;
			sources.m_actions.m_partner_run      = &answer_partner_run;
			sources.m_actions.m_partner_revision = &starts_revision;
			sources.m_actions.m_download_partner = &log_download;
			screen.use( { &events, &config, nullptr, &ui } );

			if( !screen.install( sources ) )
				return false;

			// on, as it is at first: with the WR's partner, then alone or with them, as chosen.
			const bool on = screen.open_at( "mp_coop_doors" ) && screen.start( ) && screen.set_start_partner( false ) &&
			                screen.start( ) && screen.set_start_partner( true ) && screen.start( ) &&
			                starts.m_log == "partner;cm;partner;";

			// off: the same choice, out of challenge mode.
			starts.m_log.clear( );
			screen.set_challenge( false );
			const bool off = screen.start_with_partner( ) && screen.start( ) && screen.set_start_partner( false ) &&
			                 screen.start( ) && screen.set_start_partner( true ) && !screen.challenge( ) &&
			                 text_is( screen.partner_run( ).m_runners, "the full run's" ) &&
			                 starts.m_log == "full run;story;";

			// its demos aren't here: alone, until D has them downloaded.
			starts.m_log.clear( );
			starts.m_full_run = demo_state_t::unknown;
			starts.m_problem  = "not all here";
			++starts.m_revision;
			game_state_t state{ };
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool missing = !screen.start_with_partner( ) && !screen.set_start_partner( true ) && screen.start( );
			screen.key( ui_key::d );
			starts.m_full_run = demo_state_t::ready;
			starts.m_problem  = nullptr;
			++starts.m_revision;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			screen.key( ui_key::d );
			const bool here = missing && screen.start_with_partner( ) && starts.m_log == "story;download run;";

			// a chamber it can't start in: alone there, and the partner again in the next.
			starts.m_log.clear( );
			starts.m_full_run = demo_state_t::no_demo;
			screen.select_map( map_index( "mp_coop_race_2" ) );
			screen.key( ui_key::p );
			const bool elsewhere = !screen.start_with_partner( ) && screen.start( ) && starts.m_log == "story;" &&
			                       screen.partner_run( ).m_player != robot_t::orange;
			starts.m_full_run = demo_state_t::ready;
			screen.select_map( map_index( "mp_coop_doors" ) );
			const bool back = screen.start_with_partner( );
			screen.remove( );

			if( !on || !off || !here || !elsewhere || !back )
				std::printf( "    practice full run partner: on %d off %d here %d elsewhere %d back %d (%s)\n", on, off,
				             here, elsewhere, back, starts.m_log.c_str( ) );

			return on && off && here && elsewhere && back;
		}

		// a client that notes what the Practice screen starts.
		struct first_start_t {
			std::string                    m_log;
			recorded_partner::demo_state_t m_demo;
			bool                           m_offered;

			bool start( const char*, bool challenge ) {
				m_log += challenge ? "alone cm;" : "alone;";
				return true;
			}

			const char* start_partner( const char*, bool ) {
				m_log += "partner;";
				return nullptr;
			}

			bool partner_offered( ) {
				return m_offered;
			}

			void partner_run( const char*, bool, practice::partner_run_t& run ) {
				run.m_demo = m_demo;
			}
		};

		// what Enter starts on Doors in a new player's Practice screen, with the partner's demo in this state.
		std::string first_start( recorded_partner::demo_state_t demo, bool offered ) {
			// a screen with nothing chosen yet.
			Ui            ui;
			Config        config;
			Events        events;
			first_start_t starts{ { }, demo, offered };

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_config                    = &config;
			sources.m_actions.m_context         = &starts;
			sources.m_actions.m_start           = member_callback< &first_start_t::start >;
			sources.m_actions.m_start_partner   = member_callback< &first_start_t::start_partner >;
			sources.m_actions.m_partner_offered = member_callback< &first_start_t::partner_offered >;
			sources.m_actions.m_partner_run     = member_callback< &first_start_t::partner_run >;
			screen.use( { &events, &config, nullptr, &ui } );

			if( !screen.install( sources ) || !screen.open_at( "mp_coop_doors" ) )
				return "not open";

			screen.key( ui_key::enter );
			screen.remove( );

			return starts.m_log;
		}

		// a coop chamber starts with the recorded partner by default, also while its demo is on its way; without a
		// demo, or with a partner online, it starts without one.
		bool test_practice_partner_default( ) {
			using recorded_partner::demo_state_t;

			const bool with_partner = first_start( demo_state_t::unknown, true ) == "partner;" &&
			                          first_start( demo_state_t::downloading, true ) == "partner;" &&
			                          first_start( demo_state_t::ready, true ) == "partner;";
			const bool alone = first_start( demo_state_t::no_demo, true ) == "alone cm;" &&
			                   first_start( demo_state_t::failed, true ) == "alone cm;";
			const bool online = first_start( demo_state_t::ready, false ) == "alone cm;";

			return with_partner && alone && online;
		}

		// a session with a recorded partner, in which the player is Orange: what its settings are, and what the screen
		// over its pause menu starts.
		struct partner_session_t {
			std::string m_log;
			robot_t     m_player{ robot_t::orange };
			robot_t     m_takes_over{ robot_t::none };  // the robot the takeover's run was asked for with
			bool        m_paused{ true };

			takeover::run_timeline_t m_run{ 600, 570, { }, { }, {} };

			bool start( const char* map, bool challenge ) {
				m_log += std::string( map ) + ( challenge ? " alone cm;" : " alone;" );
				return true;
			}

			const char* start_partner( const char* map, bool challenge ) {
				m_log += std::string( map ) + ( m_player == robot_t::orange ? " as orange" : " as blue" );
				m_log += challenge ? ";" : " in the full run;";
				return nullptr;
			}

			bool partner_offered( ) {
				return true;
			}

			void partner_run( const char*, bool, practice::partner_run_t& run ) {
				run.m_demo = recorded_partner::demo_state_t::ready;
			}

			robot_t player_robot( ) {
				return m_player;
			}

			void set_player_robot( robot_t robot ) {
				m_player = robot;
			}

			bool paused( ) {
				return m_paused;
			}

			void takeover_run( const char*, robot_t player, bool, practice::takeover_run_t& run ) {
				m_takes_over   = player;
				run.m_demo     = ghost::demo_state_t::ready;
				run.m_timeline = &m_run;
			}

			bool take_over( ) {
				m_log += "takeover;";
				return true;
			}
		};

		practice::practice_actions_t session_actions( partner_session_t& session ) {
			practice::practice_actions_t actions{ };
			actions.m_context          = &session;
			actions.m_start            = member_callback< &partner_session_t::start >;
			actions.m_start_partner    = member_callback< &partner_session_t::start_partner >;
			actions.m_partner_offered  = member_callback< &partner_session_t::partner_offered >;
			actions.m_partner_run      = member_callback< &partner_session_t::partner_run >;
			actions.m_player_robot     = member_callback< &partner_session_t::player_robot >;
			actions.m_set_player_robot = member_callback< &partner_session_t::set_player_robot >;
			actions.m_paused           = member_callback< &partner_session_t::paused >;

			actions.m_takeover.m_offered   = []( void* ) { return true; };
			actions.m_takeover.m_look_away = []( void* ) {};
			actions.m_takeover.m_run       = member_callback< &partner_session_t::takeover_run >;
			actions.m_takeover.m_start     = member_callback< &partner_session_t::take_over >;
			actions.m_takeover.m_revision  = []( void* ) { return 0u; };

			return actions;
		}

		// over the pause menu it shows the session's chamber and choices. what is changed there touches the partner in
		// play only once a chamber starts.
		bool test_practice_over_map( ) {
			// the player left the Practice screen's switches off, and its last map elsewhere.
			Ui                ui;
			Config            config;
			Events            events;
			partner_session_t session;
			const auto        timing = config.add( recorded_partner::timing_setting_info( ) );

			practice::PracticeScreen screen;

			screen.use( { &events, &config, nullptr, &ui } );

			if( !screen.install( { &config, session_actions( session ) } ) )
				return false;

			const auto last         = config.find( practice::PracticeScreen::last_map_setting );
			const auto with_partner = config.find( practice::PracticeScreen::with_partner_setting );
			config.set_text( last, "sp_a1_intro3" );
			config.set_text( timing, "strict" );
			config.set_toggle( with_partner, false );

			// it opens at the chamber, as it is played.
			const std::int32_t doors  = map_index( "mp_coop_doors" );
			const bool         opened = screen.open_over_map( "mp_coop_doors", true, true ) && screen.selected( ) == doors &&
			                    screen.start_with_partner( ) && screen.partner_run( ).m_player == robot_t::orange &&
			                    !screen.takeover( ).chosen( );

			// other choices, and Escape: nothing changed.
			screen.key( ui_key::p );
			screen.key( ui_key::e );
			screen.key( ui_key::tab );
			screen.key( ui_key::down );
			screen.key( ui_key::escape );
			const bool left = !screen.showing( ) && session.m_player == robot_t::orange && session.m_log.empty( ) &&
			                  text_is( config.text( timing ), "strict" ) &&
			                  text_is( config.text( last ), "sp_a1_intro3" ) && !config.toggle( with_partner );

			// it starts the next chamber as chosen, and then without the partner.
			screen.open_over_map( "mp_coop_doors", true, true );
			screen.key( ui_key::p );
			screen.key( ui_key::e );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool started = session.m_log == "mp_coop_race_2 as blue;" &&
			                     text_is( config.text( timing ), "adaptive" ) &&
			                     text_is( config.text( last ), "mp_coop_race_2" );
			session.m_log.clear( );
			screen.key( ui_key::tab );
			screen.key( ui_key::enter );
			const bool alone = session.m_log == "mp_coop_race_2 alone cm;";
			session.m_log.clear( );

			// single player chapters aren't offered there, by the arrow keys either.
			const std::size_t course = screen.chapter( );
			screen.select_chapter( 0 );
			screen.key( ui_key::left );
			const bool coop_only = screen.chapter( ) == course;

			// nor the courses over a single player map, whose next one starts out of challenge mode as it is played.
			screen.key( ui_key::escape );
			screen.open_over_map( "sp_a1_intro3", false, false );
			screen.select_chapter( course );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool single = coop_only && screen.chapter( ) == 0 && session.m_log == "sp_a1_intro4 alone;";

			// a map without a chamber opens at the first of its kind, wherever the player was last.
			screen.key( ui_key::escape );
			screen.open_over_map( "mp_coop_lobby_3", false, false );
			const bool hub = screen.chapter( ) == course;

			// the main menu has them all.
			screen.key( ui_key::escape );
			screen.open( );
			screen.select_chapter( 0 );
			const bool both = screen.chapter( ) == 0;

			// a full run goes on from the next chamber, with its partner.
			session.m_log.clear( );
			screen.key( ui_key::escape );
			screen.open_over_map( "mp_coop_doors", false, true );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool full_run = session.m_log == "mp_coop_race_2 as blue in the full run;";

			// the next chamber can start with a takeover, for the robot chosen here.
			session.m_log.clear( );
			session.m_player = robot_t::orange;
			screen.open_over_map( "mp_coop_doors", true, true );
			screen.key( ui_key::t );
			screen.key( ui_key::p );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool takes_over = session.m_log == "mp_coop_race_2 as blue;takeover;" && session.m_takes_over == robot_t::blue;
			screen.open_over_map( "mp_coop_doors", true, true );

			// it stays while the map is paused, and goes with the pause.
			game_state_t state{ };
			copy_text( state.m_map, "mp_coop_doors" );
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool stays = screen.showing( );
			session.m_paused = false;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool goes = !screen.showing( );

			std::printf( "    practice over a map: opened %d left %d started %d alone %d single %d hub %d "
			             "both %d full run %d takes over %d stays %d goes %d (%s)\n",
			             opened, left, started, alone, single, hub, both, full_run, takes_over, stays, goes,
			             session.m_log.c_str( ) );

			return opened && left && started && alone && single && hub && both && full_run && takes_over && stays && goes;
		}

		constexpr test_t tests[]{
		    { "practice rows", test_practice_rows },
		    { "practice screen", test_practice_screen },
		    { "practice screen return to its chamber", test_practice_return },
		    { "practice screen search", test_practice_search },
		    { "practice screen partner card", test_practice_partner_card },
		    { "practice screen takeover", test_practice_takeover },
		    { "practice screen takeover timeline", test_takeover_timeline },
		    { "practice partner of the full run", test_practice_full_run_partner },
		    { "practice partner by default", test_practice_partner_default },
		    { "practice screen over a map", test_practice_over_map },
		};
	}

	const add_tests_t add{ tests };
}
