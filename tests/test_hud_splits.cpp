#include "tests.h"

#include "coop/coop_link.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_layout.h"
#include "store.h"
#include "test_support.h"
#include "run/timer.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a coop host with its own PB (9.41) and a guest whose PB setting says 10.00, both on the HUD.
		// partner is what the guest runs; with_link false is a coop link that couldn't start.
		struct partner_rig_t {
			TempFolder     m_folder{ "hud_partner" };
			Events         m_events;
			Store          m_store;
			Ui             m_ui;
			timer::Timer   m_timer;
			coop::Link     m_link;
			hud::Hud       m_hud;
			game_state_t   m_state{ };
			std::uint64_t  m_frame{ };
			coop_partner_t m_partner{ coop_partner_t::p2sr };
			std::string    m_setting;

			~partner_rig_t( ) {
				m_hud.remove( );
				m_link.remove( );
				m_timer.remove( );
				m_store.close( );
			}

			static const char* partner_setting( void* context, const char* ) {
				const auto& rig = *static_cast< const partner_rig_t* >( context );

				return rig.m_partner == coop_partner_t::p2sr ? rig.m_setting.c_str( ) : "";
			}

			bool start( bool with_link ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				attempt_t pb{ };
				std::snprintf( pb.m_map, sizeof( pb.m_map ), "mp_coop_doors" );
				std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
				pb.m_result = attempt_result_t::finished;
				pb.m_ticks  = 565;
				const split_t own[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
				m_store.record_attempt( pb, own, 3 );
				m_store.close( );

				if( !m_store.open( m_folder.path( ) ) )
					return false;

				const split_t partner[]{ { "Entry", 110 }, { "Button", 320 }, { "Exit", 600 } };
				char          value[ coop::max_pb_setting + 1 ];

				if( !coop::format_pb_setting( "mp_coop_doors", 600, partner, 3, value, sizeof( value ) ) )
					return false;

				m_setting = value;

				coop::link_sources_t link{ };
				link.m_events          = &m_events;
				link.m_timer           = &m_timer;
				link.m_context         = this;
				link.m_session         = 7;
				link.m_role            = []( void* ) { return coop_role_t::host; };
				link.m_partner         = []( void* context ) { return static_cast< partner_rig_t* >( context )->m_partner; };
				link.m_send            = []( void*, const char* ) { return true; };
				link.m_set_setting     = []( void*, const char*, const char* ) { return true; };
				link.m_partner_setting = partner_setting;

				hud::hud_sources_t sources{ };
				sources.m_ui     = &m_ui;
				sources.m_events = &m_events;
				sources.m_timer  = &m_timer;

				sources.m_link = with_link ? &m_link : nullptr;
				if( !m_timer.install( { &m_events, &m_store, nullptr } ) || !m_link.install( link ) ||
				    !m_hud.install( sources ) )
					return false;

				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;
				m_state.m_coop_role         = coop_role_t::host;
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "mp_coop_doors" );
				m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
				m_events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
				frame( 1000 );

				return true;
			}

			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// a run to Button: Entry at 1.92, Button at 4.87, a frame after each.
			void run( ) {
				m_events.dispatch( cm_timer_start_event_t{ 1000 } );
				frame( 1001 );
				m_timer.split( "Entry", 1115 );
				frame( 1115 );
				m_timer.split( "Button", 1292 );
				frame( 1292 );
			}
		};

		// a linked partner's delta under each reached split and under the
		// pace, formatted and coloured like this player's own; splits not
		// reached yet show none.
		bool test_partner_delta( ) {
			partner_rig_t rig;

			if( !rig.start( true ) )
				return false;

			rig.run( );

			const hud::split_row_t* rows   = rig.m_hud.splits( );
			const bool              splits = rig.m_hud.split_count( ) == 3 && std::strcmp( rows[ 0 ].m_delta, "-0.05" ) == 0 &&
			                    rows[ 0 ].m_partner && std::strcmp( rows[ 0 ].m_partner_delta, "+0.08" ) == 0 &&
			                    rows[ 0 ].m_partner_behind && !rows[ 0 ].m_partner_ahead && rows[ 1 ].m_partner &&
			                    std::strcmp( rows[ 1 ].m_partner_delta, "-0.47" ) == 0 && rows[ 1 ].m_partner_ahead &&
			                    !rows[ 2 ].m_partner && rows[ 2 ].m_partner_delta[ 0 ] == '\0';
			const bool pace = std::strcmp( rig.m_hud.delta_text( ), "-0.15" ) == 0 &&
			                  std::strcmp( rig.m_hud.partner_delta_text( ), "-0.47" ) == 0;

			// an unchanged frame pushes only the time.
			const std::uint64_t before = rig.m_hud.pushes( );
			rig.frame( 1293 );

			const bool idle = rig.m_hud.pushes( ) == before + 1;
			if( !( splits && pace && idle ) )
				std::printf( "  splits=%d pace=%d idle=%d partner=%s/%s pace=%s\n", splits, pace, idle,
				             rows[ 0 ].m_partner_delta, rows[ 1 ].m_partner_delta, rig.m_hud.partner_delta_text( ) );

			return splits && pace && idle;
		}

		// without a linked partner (a stock partner, or no link at all) no
		// row shows one, and the HUD does exactly the work it does without
		// the coop link.
		bool test_partner_delta_hidden( ) {
			partner_rig_t stock;
			stock.m_partner = coop_partner_t::stock;
			partner_rig_t alone;

			if( !stock.start( true ) || !alone.start( false ) )
				return false;

			stock.run( );
			alone.run( );

			bool none = stock.m_hud.partner_delta_text( )[ 0 ] == '\0' &&
			            alone.m_hud.partner_delta_text( )[ 0 ] == '\0';

			for( std::size_t index = 0; index < stock.m_hud.split_count( ); ++index )
				none = none && !stock.m_hud.splits( )[ index ].m_partner;

			return none && stock.m_hud.split_count( ) == 3 && stock.m_hud.pushes( ) == alone.m_hud.pushes( );
		}

		// a challenge mode demo shows that HUD although playback doesn't report the mode: time, splits
		// against the PB and the finish, and a seek back takes the splits back.
		bool test_watched_demo( ) {
			partner_rig_t rig;

			if( !rig.start( false ) )
				return false;

			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_coop_role      = coop_role_t::none;
			rig.m_state.m_demo_playback  = true;
			const split_t splits[]{ { "Entry", 110 }, { "Button", 300 }, { "Exit", 560 } };
			const bool    armed = rig.m_timer.watch( "mp_coop_doors" ) &&
			                   rig.m_timer.set_watched_run( { 0, 560, splits, 3 } );
			rig.frame( 2000 );
			char       line[ 128 ];
			const bool layout = rig.m_hud.layout( ) == hud::layout_id_t::challenge_mode &&
			                    std::strcmp( rig.m_hud.time_text( ), "0.00" ) == 0;

			rig.frame( 2110 );
			rig.m_hud.format_splits( line, sizeof( line ) );
			const bool entry = std::strcmp( rig.m_hud.time_text( ), "1.83" ) == 0 &&
			                   std::strcmp( rig.m_hud.delta_text( ), "-0.13" ) == 0 &&
			                   std::strcmp( line, "Entry x, Button -*, Exit -" ) == 0 &&
			                   std::strcmp( rig.m_hud.splits( )[ 0 ].m_delta, "-0.13" ) == 0;

			rig.frame( 2600 );
			rig.m_hud.format_splits( line, sizeof( line ) );
			const bool finished = std::strcmp( rig.m_hud.time_text( ), "9.33" ) == 0 &&
			                      std::strcmp( rig.m_hud.delta_text( ), "-0.08" ) == 0 &&
			                      std::strcmp( rig.m_hud.comparison_text( ), "vs PB 9.41" ) == 0 &&
			                      std::strcmp( line, "Entry x, Button x, Exit x" ) == 0;

			// a seek back loads the map again; its level start keeps the run.
			rig.m_events.dispatch( level_start_event_t{ "mp_coop_doors", 2050 } );
			rig.frame( 2050 );
			rig.m_hud.format_splits( line, sizeof( line ) );

			const bool rewound = std::strcmp( rig.m_hud.time_text( ), "0.83" ) == 0 &&
			                     std::strcmp( line, "Entry -*, Button -, Exit -" ) == 0;
			if( !( armed && layout && entry && finished && rewound ) )
				std::printf(
				    "  armed=%d layout=%d entry=%d finished=%d rewound=%d time=%s delta=%s comparison=%s splits=%s\n",
				    armed, layout, entry, finished, rewound, rig.m_hud.time_text( ), rig.m_hud.delta_text( ),
				    rig.m_hud.comparison_text( ), line );

			return armed && layout && entry && finished && rewound;
		}

		// a chamber's split triggers on the HUD, with no PB: the timer,
		// the matcher holding the loaded map's set, and the HUD.
		struct route_rig_t {
			Events            m_events;
			Ui                m_ui;
			timer::Timer      m_timer;
			triggers::Matcher m_matcher;
			hud::Hud          m_hud;
			game_state_t      m_state{ };
			std::uint64_t     m_frame{ };
			std::int32_t      m_tick{ 1000 };

			~route_rig_t( ) {
				m_hud.remove( );
				m_timer.remove( );
			}

			// store: where the PB comes from; none, no comparison.
			bool start( Store* store = nullptr ) {
				hud::hud_sources_t sources{ };
				sources.m_ui                = &m_ui;
				sources.m_events            = &m_events;
				sources.m_timer             = &m_timer;
				sources.m_triggers          = &m_matcher;
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				timer::timer_sources_t timer{ &m_events, store, nullptr };
				timer.m_triggers = &m_matcher;

				return m_timer.install( timer ) && m_hud.install( sources );
			}

			// a map loads with this set (none: nullptr) and its level starts.
			bool load( const char* map, const triggers::trigger_set_t* set ) {
				const bool matched = set ? m_matcher.set( *set, false, "cm" ) : ( m_matcher.clear( ), true );
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
				m_events.dispatch( level_end_event_t{ map, m_tick } );
				m_events.dispatch( map_loaded_event_t{ map } );
				m_events.dispatch( level_start_event_t{ map, m_tick } );
				frame( );

				return matched;
			}

			void frame( ) {
				m_state.m_tick = ++m_tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// the panel as "Entry x, Button -*, Exit -" (Hud::format_splits).
			std::string rows( ) const {
				char line[ 256 ];
				m_hud.format_splits( line, sizeof( line ) );

				return line;
			}
		};

		triggers::trigger_set_t route_set( std::initializer_list< const char* > names ) {
			triggers::trigger_set_t set;
			set.m_name           = "Route";
			set.m_maps           = { "sp_route" };
			set.m_default_action = triggers::action_t::split;
			triggers::rule_t begin;
			begin.m_name   = "Begin";
			begin.m_kind   = triggers::rule_kind_t::load;
			begin.m_action = triggers::action_t::start;
			set.m_rules.push_back( begin );

			for( const char* name : names ) {
				triggers::rule_t rule;
				rule.m_name = name;
				rule.m_kind = triggers::rule_kind_t::zone;
				rule.m_zone = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
				set.m_rules.push_back( rule );
			}

			return set;
		}

		// the splits panel lists the map's split triggers from the level's start; hits mark them, a restart
		// clears the marks, and another map shows only its own.
		bool test_route_splits( ) {
			route_rig_t rig;

			if( !rig.start( ) )
				return false;

			const triggers::trigger_set_t chamber = route_set( { "Entry", "Button", "Exit" } );
			const bool                    loaded  = rig.load( "sp_route", &chamber ) && rig.rows( ) == "Entry -, Button -, Exit -";

			rig.m_events.dispatch( cm_timer_start_event_t{ rig.m_tick } );
			rig.frame( );
			const bool started = rig.rows( ) == "Entry -*, Button -, Exit -";
			rig.m_timer.split( "Entry", rig.m_tick + 100 );
			rig.frame( );
			const bool hit = rig.rows( ) == "Entry x, Button -*, Exit -";

			// a restart: the timer keeps the attempt's splits, the panel doesn't mark them.
			rig.m_events.dispatch( cm_timer_stop_event_t{ rig.m_tick, 200, false } );
			const bool restarted = rig.load( "sp_route", &chamber ) && rig.m_timer.split_count( ) == 1 &&
			                       rig.rows( ) == "Entry -, Button -, Exit -";

			const triggers::trigger_set_t next  = route_set( { "Gate" } );
			const bool                    moved = rig.load( "sp_next", &next ) && rig.rows( ) == "Gate -";

			const bool bare = rig.load( "sp_bare", nullptr ) && rig.m_hud.split_count( ) == 0;
			if( !( loaded && started && hit && restarted && moved && bare ) )
				std::printf( "  loaded=%d started=%d hit=%d restarted=%d moved=%d bare=%d rows=%s\n", loaded, started,
				             hit, restarted, moved, bare, rig.rows( ).c_str( ) );

			return loaded && started && hit && restarted && moved && bare;
		}

		// a coop chamber's pair of splits is one row, reached once both
		// players are there.
		bool test_coop_checkpoints( ) {
			route_rig_t rig;

			if( !rig.start( ) )
				return false;

			const triggers::trigger_set_t chamber = route_set( { "Ground Blue", "Ground Orange", "Portal" } );
			const bool                    loaded  = rig.load( "mp_route", &chamber ) && rig.rows( ) == "Ground -, Portal -";
			rig.m_events.dispatch( cm_timer_start_event_t{ rig.m_tick } );
			rig.m_timer.split( "Ground Orange", rig.m_tick + 100 );
			rig.frame( );

			// a pill per player: Blue's muted; without a PB no delta,
			// so a dash, never the player's time.
			const auto pill = []( const pill_view_t& view, bool reached, const char* text ) {
				return view.m_shown && view.m_reached == reached && std::strcmp( view.m_text, text ) == 0;
			};

			const hud::split_row_t& ground = rig.m_hud.splits( )[ 0 ];
			const bool              first  = rig.rows( ) == "Ground -*, Portal -" && pill( ground.m_blue, false, "\xE2\x80\x94" ) &&
			                   pill( ground.m_orange, true, "\xE2\x80\x94" );
			rig.m_timer.split( "Ground Blue", rig.m_tick + 119 );
			rig.frame( );

			const bool both = rig.rows( ) == "Ground x, Portal -*" && pill( ground.m_blue, true, "\xE2\x80\x94" ) &&
			                  pill( ground.m_orange, true, "\xE2\x80\x94" ) &&
			                  !rig.m_hud.splits( )[ 1 ].m_blue.m_shown && !rig.m_hud.splits( )[ 1 ].m_orange.m_shown;
			if( !( loaded && first && both ) )
				std::printf( "  loaded=%d first=%d both=%d rows=%s blue=%s orange=%s\n", loaded, first, both,
				             rig.rows( ).c_str( ), ground.m_blue.m_text, ground.m_orange.m_text );

			return loaded && first && both;
		}

		// which split rows show: one the comparison has no time for
		// shows only once the attempt reaches it; a comparison without split
		// times hides none.
		bool test_split_row_shown( ) {
			return hud::split_row_shown( false, true, true ) && hud::split_row_shown( true, false, true ) &&
			       !hud::split_row_shown( false, false, true ) && hud::split_row_shown( false, false, false );
		}

		// the pill for a player at those ticks against that comparison, at 60 ticks a second.
		pill_view_t pill_for( std::int32_t ticks, std::int32_t compare, bool gold ) {
			timer::player_pill_t pill{ "Ground Blue", ticks, compare, gold };
			pill_view_t          out{ };
			pill_view( pill, out, 1.0f / 60.0f );

			return out;
		}

		bool pill_is( const pill_view_t& pill, bool reached, bool compared, bool gold, const char* text ) {
			return pill.m_shown && pill.m_reached == reached && pill.m_compared == compared && pill.m_gold == gold &&
			       std::strcmp( pill.m_text, text ) == 0;
		}

		// a pill holds only its player's delta: a dash before they
		// get there or without their split in the comparison, never their
		// time or the comparison's, and gold only with a delta.
		bool test_pill_delta( ) {
			const char*          dash = "\xE2\x80\x94";
			timer::player_pill_t none{ };
			none.m_ticks   = no_time;
			none.m_compare = no_time;
			pill_view_t absent{ };
			pill_view( none, absent );

			return pill_is( pill_for( no_time, 120, false ), false, true, false, dash ) &&
			       pill_is( pill_for( 130, no_time, true ), true, false, false, dash ) &&
			       pill_is( pill_for( 110, 120, true ), true, true, true, "-0.17" ) &&
			       pill_is( pill_for( 130, 120, false ), true, true, false, "+0.16" ) && !absent.m_shown;
		}

		// a coop run past where its PB reached: those rows hide until a player gets there; a row ahead shows
		// the PB's time as the target, a reached one the team's delta and each player's own.
		bool test_coop_rows_compared( ) {
			TempFolder folder{ "hud_coop_rows" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			attempt_t pb{ };
			std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_route" );
			std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
			pb.m_result     = attempt_result_t::finished;
			pb.m_ticks      = 600;
			pb.m_started_at = 1;
			const split_t splits[]{
			    { "Ground Blue", 100 }, { "Ground Orange", 120 }, { "Exit Blue", 500 }, { "Exit Orange", 520 } };
			store.record_attempt( pb, splits, 4 );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			bool passed = false;
			{
				route_rig_t rig;

				if( !rig.start( &store ) )
					return false;

				const triggers::trigger_set_t chamber =
				    route_set( { "Ground Blue", "Ground Orange", "Button Stick Blue", "Button Stick Orange",
				                 "Exit Blue", "Exit Orange", "End Trigger Blue", "End Trigger Orange" } );
				const bool              loaded = rig.load( "sp_route", &chamber );
				const std::string       before = rig.rows( );
				const hud::split_row_t& first  = rig.m_hud.splits( )[ 0 ];
				const bool              ahead  = loaded && before == "Ground -, Exit -" && first.m_target &&
				                   std::strcmp( first.m_time, "2.00" ) == 0 && first.m_delta[ 0 ] == '\0' &&
				                   rig.m_hud.splits( )[ 1 ].m_target &&
				                   std::strcmp( rig.m_hud.splits( )[ 1 ].m_time, "8.66" ) == 0;

				const std::int32_t start = rig.m_tick;
				rig.m_events.dispatch( cm_timer_start_event_t{ start } );
				rig.m_timer.split( "Ground Blue", start + 95 );
				rig.m_timer.split( "Ground Orange", start + 130 );
				rig.m_timer.split( "Button Stick Blue", start + 200 );
				rig.frame( );
				const hud::split_row_t& stick   = rig.m_hud.splits( )[ 1 ];
				const bool              reached = rig.rows( ) == "Ground x, Button Stick -*, Exit -" && !first.m_target &&
				                     std::strcmp( first.m_time, "2.16" ) == 0 &&
				                     std::strcmp( first.m_delta, "+0.16" ) == 0 && first.m_behind &&
				                     std::strcmp( first.m_blue.m_text, "-0.08" ) == 0 &&
				                     std::strcmp( first.m_orange.m_text, "+0.16" ) == 0 && !stick.m_target &&
				                     std::strcmp( stick.m_time, "\xE2\x80\x94" ) == 0 && stick.m_delta[ 0 ] == '\0' &&
				                     stick.m_blue.m_reached && !stick.m_orange.m_reached &&
				                     rig.m_hud.splits( )[ 2 ].m_target;

				passed = ahead && reached;
				if( !passed )
					std::printf( "  ahead=%d reached=%d before=%s rows=%s first=%s/%s/%s/%s\n", ahead, reached,
					             before.c_str( ), rig.rows( ).c_str( ), first.m_time, first.m_delta,
					             first.m_blue.m_text, first.m_orange.m_text );
			}

			store.close( );
			return passed;
		}

		// a finished 9.41 with its two splits, stored and read back.
		bool record_guest_pb( Store& store, const TempFolder& folder ) {
			attempt_t pb{ };
			std::snprintf( pb.m_map, sizeof( pb.m_map ), "mp_coop_doors" );
			std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
			pb.m_result = attempt_result_t::finished;
			pb.m_ticks  = 565;
			const split_t own[]{ { "Entry", 118 }, { "Exit", 565 } };
			store.record_attempt( pb, own, 2 );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			return true;
		}

		// a start on load and a split zone, Entry.
		triggers::trigger_set_t guest_trigger_set( ) {
			triggers::trigger_set_t set;
			set.m_name           = "Doors";
			set.m_maps           = { "mp_coop_doors" };
			set.m_default_action = triggers::action_t::split;
			triggers::rule_t begin;
			begin.m_name   = "Begin";
			begin.m_kind   = triggers::rule_kind_t::load;
			begin.m_action = triggers::action_t::start;
			set.m_rules.push_back( begin );
			triggers::rule_t entry;
			entry.m_name = "Entry";
			entry.m_kind = triggers::rule_kind_t::zone;
			entry.m_zone = { { 100.0f, 0.0f, 0.0f }, { 20.0f, 20.0f, 20.0f }, 0.0f };
			set.m_rules.push_back( entry );

			return set;
		}

		// one frame at that tick, the player as CoopGuest::players hands it over.
		void guest_frame( Events& events, ClientButtons& buttons, game_state_t& state, std::int32_t tick ) {
			state.m_tick                  = tick;
			state.m_player.m_known        = true;
			state.m_player.m_buttons      = buttons.held( 0 );
			state.m_player.m_buttons_seen = buttons.take_seen( 0 );

			// every frame has its own number, taken from the tick.
			events.dispatch( frame_event_t{ static_cast< std::uint64_t >( tick ), 1.0f / 60.0f, &state } );
		}

		// ScoreboardTempUpdate's finish: the guest's timer stops on it and no key stays lit.
		bool guest_finishes( Events& events, ClientButtons& buttons, game_state_t& state, const hud::Hud& hud,
		                     const timer::Timer& timer ) {
			std::size_t forward{ };
			bool        down{ };
			parse_button_command( "+forward", forward, down );

			buttons.command( 0, forward, false, "87" );
			events.dispatch( cm_timer_stop_event_t{ 1540, 540, true } );

			// past the inputs element's shortest press (100 ms).
			for( std::int32_t tick = 1541; tick < 1551; ++tick )
				guest_frame( events, buttons, state, tick );

			return timer.state( ) == timer::timer_state_t::finished && std::strcmp( hud.time_text( ), "9.00" ) == 0 &&
			       std::strcmp( hud.delta_text( ), "-0.41" ) == 0 && !hud.key( 0 );
		}

		// a coop guest has no server players: the HUD runs on the client's entity, its button commands and
		// its own timer events, and still shows splits, the PB comparison, speed and inputs.
		bool test_guest_hud( ) {
			TempFolder        folder{ "hud_guest" };
			Events            events;
			Store             store;
			Ui                ui;
			timer::Timer      timer;
			triggers::Matcher matcher;
			hud::Hud          hud;
			ClientButtons     buttons;

			if( !store.open( folder.path( ) ) )
				return false;

			if( !record_guest_pb( store, folder ) )
				return false;

			const triggers::trigger_set_t set = guest_trigger_set( );

			hud::hud_sources_t sources{ };
			sources.m_ui       = &ui;
			sources.m_events   = &events;
			sources.m_timer    = &timer;
			sources.m_store    = &store;
			sources.m_triggers = &matcher;

			if( !timer.install( { &events, &store, nullptr } ) ||
			    !matcher.install( events, triggers::timer_listener( timer ) ) || !matcher.set( set, true, "cm" ) ||
			    !hud.install( sources ) )
				return false;

			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			state.m_challenge_mode    = true;
			state.m_coop_role         = coop_role_t::guest;
			state.m_server_visible    = false;
			std::snprintf( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			std::size_t jump{ }, forward{ };
			bool        down{ };
			parse_button_command( "+jump", jump, down );
			parse_button_command( "+forward", forward, down );
			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
			guest_frame( events, buttons, state, 1000 );
			const bool shown = hud.visible( ) && std::strcmp( hud.comparison_text( ), "vs PB 9.41" ) == 0;

			// running at 300 forward and 400 sideways, W held, a scroll-wheel
			// jump between two frames: the guest's own button commands.
			state.m_player.m_velocity = { 300.0f, 400.0f, 0.0f };
			buttons.command( 0, forward, true, "87" );
			buttons.command( 0, jump, true, "112" );
			buttons.command( 0, jump, false, "112" );
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			guest_frame( events, buttons, state, 1001 );
			const bool moving = hud.speed( ) == 500 && hud.key( 0 ) && hud.key( hud::Hud::key_jump ) &&
			                    timer.state( ) == timer::timer_state_t::running;

			// the networked position reaches the Entry zone at 1.92.
			guest_frame( events, buttons, state, 1114 );
			const bool before         = std::strcmp( hud.time_text( ), "1.90" ) == 0 && timer.split_count( ) == 0;
			state.m_player.m_position = { 100.0f, 0.0f, 5.0f };
			guest_frame( events, buttons, state, 1115 );
			const bool split = timer.split_count( ) == 1 && hud.split_count( ) >= 1 &&
			                   std::strcmp( hud.splits( )[ 0 ].m_name, "Entry" ) == 0 &&
			                   std::strcmp( hud.splits( )[ 0 ].m_delta, "-0.05" ) == 0 && hud.splits( )[ 0 ].m_ahead &&
			                   std::strcmp( hud.delta_text( ), "-0.05" ) == 0;

			const bool finished = guest_finishes( events, buttons, state, hud, timer );

			if( !( shown && moving && before && split && finished ) )
				std::printf(
				    "  shown=%d moving=%d before=%d split=%d finished=%d time=%s delta=%s comparison=%s speed=%d\n",
				    shown, moving, before, split, finished, hud.time_text( ), hud.delta_text( ), hud.comparison_text( ),
				    hud.speed( ) );

			hud.remove( );
			timer.remove( );
			store.close( );

			return shown && moving && before && split && finished;
		}

		constexpr test_t tests[]{
		    { "watched_demo", test_watched_demo },
		    { "partner_delta", test_partner_delta },
		    { "partner_delta_hidden", test_partner_delta_hidden },
		    { "route_splits", test_route_splits },
		    { "hud coop checkpoints", test_coop_checkpoints },
		    { "hud split row shown", test_split_row_shown },
		    { "hud pill delta", test_pill_delta },
		    { "hud coop rows compared", test_coop_rows_compared },
		    { "guest_hud", test_guest_hud },
		};
	}

	test_table_t hud_splits_tests( ) noexcept {
		return make_table( tests );
	}
}
