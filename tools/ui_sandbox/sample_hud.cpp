#include "sample_hud.h"

#include "hud/hud_share.h"
#include "sandbox_common.h"
#include "screen_input.h"
#include "text.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <filesystem>
#include <system_error>

namespace p2sr::sandbox {
	SampleHud::SampleHud( Ui& ui, Config& config )
	    : m_ui( ui ), m_config( config ) {
	}

	SampleHud::~SampleHud( ) {
		m_playback.remove( );
		m_editor.remove( );
		m_fullgame_hud.remove( );
		m_viewsnap_hud.remove( );
		m_partner_sync_hud.remove( );
		m_hud.remove( );
		m_fullgame.remove( );
		m_link.remove( );
		m_timer.remove( );
		m_attempts.remove( );
		m_store.close( );
		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	std::size_t SampleHud::sample_latency( bool delay, bool render, latency_reading_t* out, std::size_t max ) const noexcept {
		// under two frames from the input to the screen (one to the
		// present), wavering, and late after the hitch every two seconds.
		std::size_t  count{ };
		const double frame = static_cast< double >( m_frame );
		if( delay && count < max ) {
			const float ms = ( m_present ? 0.9f : 1.6f ) * 1000.0f / 60.0f + 2.0f + static_cast< float >( std::sin( frame * 0.37 ) * 0.9 ) + ( m_frame % 120 == 61 ? 14.0f : 0.0f );
			out[ count++ ] = { ms, m_present ? latency_kind_t::to_present : latency_kind_t::to_screen };
		}
		// the driver's times come 16 frames at once.
		for( std::size_t index = 0; render && !m_present && m_frame % 16 == 0 && index < 16 && count < max; ++index )
			out[ count++ ] = { 5.8f + static_cast< float >( std::sin( ( frame - static_cast< double >( index ) ) * 0.21 ) * 0.6 ), latency_kind_t::render };
		return count;
	}

	bool SampleHud::start( const std::string& badge, bool coop, bool grow, const std::string& compare, const std::string& layout ) {
		m_grow = grow;
		std::error_code error;
		const auto      path = std::filesystem::temp_directory_path( error ) / ( "p2sr_ui_sandbox_hud_" + std::to_string( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// a Portal Carousel PB of 25.45 (1527 ticks) with Entry at 4.50 and
		// Button at 13.20.
		// --hud long uses an hour-long PB with a long name, so the captures
		// show how the split columns handle their longest values (#651).
		attempt_t pb{ };
		std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_a1_intro2" );
		std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
		pb.m_result     = attempt_result_t::finished;
		pb.m_ticks      = m_grow ? 288000 : 1527;
		pb.m_started_at = 1;
		const split_t short_splits[]{ { "Entry", 270 }, { "Button", 792 }, { "Exit", 1527 } };
		const split_t long_splits[]{ { "A very long split name that must not overlap anything", 216000 }, { "Button", 252000 }, { "Exit", 288000 } };
		m_store.record_attempt( pb, m_grow ? long_splits : short_splits, 3 );

		// --hud coop-splits and coop-done (#1101): a Doors PB of 6.33 whose
		// players reached Ground, End Trigger and the flags each at their own
		// time, and a button only Orange presses.
		attempt_t coop_pb{ pb };
		std::snprintf( coop_pb.m_map, sizeof( coop_pb.m_map ), "mp_coop_doors" );
		coop_pb.m_ticks = 380;
		const split_t coop_splits[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Portal", 241 }, { "Button Orange", 290 }, { "End Trigger Orange", 312 }, { "End Trigger Blue", 330 }, { "Flags Orange", 371 }, { "Flags Blue", 374 } };
		m_store.record_attempt( coop_pb, coop_splits, sizeof( coop_splits ) / sizeof( coop_splits[ 0 ] ) );

		// --hud coop-long (#1127): a Polarity PB of 16.33 with long split
		// names, which never reached Button Stick or End Trigger.
		attempt_t long_pb{ coop_pb };
		std::snprintf( long_pb.m_map, sizeof( long_pb.m_map ), "mp_coop_tbeam_polarity" );
		long_pb.m_ticks = 980;
		const split_t long_coop_splits[]{ { "Catapult Landing Blue", 210 },
		                                  { "Catapult Landing Orange", 222 },
		                                  { "Excursion Funnel Reversal Button Orange", 405 },
		                                  { "Second Funnel Exit Orange", 690 },
		                                  { "Second Funnel Exit Blue", 702 } };
		m_store.record_attempt( long_pb, long_coop_splits, std::size( long_coop_splits ) );

		// --hud fullgame: a Single Player PB of 58:58.00 whose first two maps
		// took 5:51.50 and 6:17.80, as a runner some way off the WR (54:54).
		attempt_t fullgame_pb{ };
		std::snprintf( fullgame_pb.m_map, sizeof( fullgame_pb.m_map ), "sp_a1_intro1" );
		std::snprintf( fullgame_pb.m_category, sizeof( fullgame_pb.m_category ), "fullgame:sp" );
		fullgame_pb.m_result     = attempt_result_t::finished;
		fullgame_pb.m_ticks      = 212280;
		fullgame_pb.m_started_at = 1;
		const split_t fullgame_splits[]{ { "Container Ride", 21090 }, { "Portal Carousel", 22668 } };
		m_store.record_attempt( fullgame_pb, fullgame_splits, 2 );

		// this session so far: resets on the way to Button (twice), Entry and
		// Exit, and finishes in 26.50 and 25.95. the session stats count them
		// before the timer ends each one, as in the client.
		// the boards' WR here is the real one, 23.63 (1418 ticks).
		timer::timer_sources_t timer_sources{ &m_events, &m_store, nullptr };
		timer_sources.m_config    = &m_config;
		timer_sources.m_triggers  = &m_matcher;
		timer_sources.m_board_run = []( void*, const char* map, timer::comparison_t comparison, timer::board_run_t& run ) {
			// the boards know the WR only: the player's PB is the local one.
			if( comparison != timer::comparison_t::world_record )
				return false;

			// Doors' WR as the boards' segments give it: each player's
			// splits (#1112), for --hud coop-splits --compare wr.
			if( std::strcmp( map, "mp_coop_doors" ) == 0 ) {
				constexpr split_t doors[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Portal", 241 }, { "Portal Entry", 262 }, { "End Trigger Blue", 293 }, { "End Trigger Orange", 312 }, { "Flags Orange", 371 }, { "Flags Blue", 374 } };
				run.m_ticks       = 374;
				run.m_split_count = std::min( run.m_split_capacity, std::size( doors ) );
				std::copy_n( doors, run.m_split_count, run.m_splits );
				copy_text( run.m_label, "Doors (WR)" );
				return true;
			}

			run.m_ticks = 1418;
			copy_text( run.m_label, "i spider (WR)" );
			return true;
		};
		if( !m_attempts.install( { &m_events, &m_timer } ) || !m_timer.install( timer_sources ) )
			return false;
		m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		const auto reset = [ & ]( std::int32_t start, std::size_t reached ) {
			const char* names[]{ "Entry", "Button" };
			m_events.dispatch( cm_timer_start_event_t{ start } );
			for( std::size_t index = 0; index < reached; ++index )
				m_timer.split( names[ index ], start + 280 + static_cast< std::int32_t >( index ) * 530 );
			m_events.dispatch( restart_event_t{ "sp_a1_intro2", start + 1000 } );
		};
		const auto finish = [ & ]( std::int32_t start, std::int32_t ticks ) {
			m_events.dispatch( cm_timer_start_event_t{ start } );
			m_events.dispatch( cm_timer_stop_event_t{ start + ticks, ticks, true } );
		};
		reset( 0, 1 );
		reset( 0, 2 );
		reset( 0, 0 );
		finish( 0, 1590 );
		reset( 0, 1 );
		finish( 0, 1557 );

		// the attempts land in the store on its worker; reopening waits for them.
		m_store.close( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// --hud coop: this player hosts, and the partner on the client has a
		// PB of 26.00 with Entry at 4.37 and Button at 13.50.
		if( coop ) {
			const split_t partner[]{ { "Entry", 262 }, { "Button", 810 }, { "Exit", 1560 } };
			char          value[ coop::max_pb_setting + 1 ];
			if( !coop::format_pb_setting( "sp_a1_intro2", 1560, partner, 3, value, sizeof( value ) ) )
				return false;
			m_partner_pb = value;

			coop::link_sources_t link{ };
			link.m_events  = &m_events;
			link.m_timer   = &m_timer;
			link.m_context = this;
			link.m_role    = []( void* ) {
                return coop_role_t::host;
			};
			link.m_partner = []( void* ) {
				return coop_partner_t::p2sr;
			};
			link.m_send = []( void*, const char* ) {
				return true;
			};
			link.m_set_setting = []( void*, const char*, const char* ) {
				return true;
			};
			link.m_partner_setting = []( void* context, const char* ) {
				return static_cast< SampleHud* >( context )->m_partner_pb.c_str( );
			};
			if( !m_link.install( link ) )
				return false;
		}

		hud::hud_sources_t sources{ };
		sources.m_ui                  = &m_ui;
		sources.m_config              = &m_config;
		sources.m_events              = &m_events;
		sources.m_store               = &m_store;
		sources.m_timer               = &m_timer;
		sources.m_triggers            = &m_matcher;
		sources.m_attempts            = &m_attempts;
		sources.m_link                = coop ? &m_link : nullptr;
		sources.m_demo_player_context = this;
		sources.m_demo_player         = []( void* context ) {
            return static_cast< SampleHud* >( context )->m_state.m_player;
		};
		sources.m_latency_context = this;
		sources.m_latency         = []( void* context, bool delay, bool render, latency_reading_t* out, std::size_t max ) {
            return static_cast< const SampleHud* >( context )->sample_latency( delay, render, out, max );
		};
		// the position's eye (#1405): a standing player's view offset.
		sources.m_view_offset = []( void*, vector_t& offset ) {
			offset = { 0.0f, 0.0f, 64.0f };
			return true;
		};
		// the fullgame timer's element joins the HUD as in the client; the
		// layouts decide where it shows.
		if( !m_hud.install( sources ) || !m_fullgame.install( { &m_events, &m_store, &m_config, nullptr } ) ||
		    !m_fullgame_hud.install( m_ui, m_events, m_hud.registry( ), m_fullgame ) || !m_viewsnap_hud.install( m_ui, m_hud.registry( ) ) ||
		    !m_partner_sync_hud.install( m_ui, m_events, m_hud.registry( ) ) )
			return false;
		// --hud viewsnap: Crazy Box's hard route, its first snap armed (#1286),
		// its yaw locked and mouse smoothing on (#1309).
		if( layout == "viewsnap" ) {
			viewsnaps::hint_view_t view;
			view.m_shown = true;
			view.m_title = "Snap";
			view.m_step  = 1;
			view.m_steps = 2;
			view.m_label = "Move";
			view.m_move  = "1 up 1 right";
			view.m_lock  = "Yaw locked";
			view.m_note  = "Mouse smoothing is on: the snap may land a little off";
			m_viewsnap_hud.show( view );
		}

		// --hud practice: practice mode, which the badge says too.
		const bool              partner     = layout.rfind( "partner-", 0 ) == 0;
		const std::string       badge_state = badge.empty( ) && ( layout == "practice" || partner ) ? "practice" : badge;
		const run_mode_t        mode        = sample_mode( badge_state );
		const run_mode::badge_t shown       = sample_badge( badge_state, mode );
		m_hud.set_badge( shown.m_text, shown.m_level );
		if( mode == run_mode_t::practice )
			m_events.dispatch( mode_changed_event_t{ mode, run_mode_t::run } );

		// --hud partner-*: a recorded partner (orange) in practice (#1429).
		// early: the runner at the airlock 0.40 ahead of the recording's,
		// the partner 2.00 away and counting down; wait, door, join, hold:
		// the partner waits for the runner's portal, the door, the runner or
		// the runner to come through; missed: it didn't wait for the
		// portal; late: the runner 0.40 behind at the
		// airlock after the partner waited 0.50 for their portal; caught:
		// the partner waited, then caught up at the airlock. each timed row
		// fades after show_seconds.
		if( partner ) {
			using partner_sync::kind_t;
			using partner_sync::wait_t;
			m_partner_sync_hud.show( { kind_t::level, 0, nullptr, 0, 0, { }, true } );
			if( layout == "partner-early" ) {
				m_partner_sync_hud.show( { kind_t::meeting, 0, "Airlock", 236, 260 } );
				m_partner_countdown = 120;
				m_partner_sync_hud.show( { kind_t::arriving, 0, nullptr, m_partner_countdown } );
			} else if( layout == "partner-wait" ) {
				m_partner_sync_hud.show( { kind_t::waiting, 0, nullptr, 0, 0, wait_t::portal } );
			} else if( layout == "partner-door" ) {
				m_partner_sync_hud.show( { kind_t::waiting, 0, nullptr, 0, 0, wait_t::door } );
			} else if( layout == "partner-stand" ) {
				partner_sync::event_t event{ kind_t::waiting, 0, nullptr, 0, 0, wait_t::way };
				event.m_stand = true;
				m_partner_sync_hud.show( event );
			} else if( layout == "partner-join" ) {
				m_partner_sync_hud.show( { kind_t::waiting, 0, nullptr, 0, 0, wait_t::join } );
			} else if( layout == "partner-hold" ) {
				m_partner_sync_hud.show( { kind_t::waiting, 0, nullptr, 0, 0, wait_t::come_through } );
			} else if( layout == "partner-missed" ) {
				m_partner_sync_hud.show( { kind_t::missed, 0, nullptr, 0, 0, wait_t::portal } );
			} else if( layout == "partner-late" ) {
				m_partner_sync_hud.show( { kind_t::waited, 0, nullptr, 30, 150, wait_t::portal } );
				m_partner_sync_hud.show( { kind_t::meeting, 0, "Airlock", 260, 236 } );
			} else if( layout == "partner-caught" ) {
				m_partner_sync_hud.show( { kind_t::waited, 0, nullptr, 660, 900, wait_t::fizzler } );
				m_partner_sync_hud.show( { kind_t::caught_up } );
			}
		}

		m_state.m_interval_per_tick = 1.0f / 60.0f;
		m_state.m_demo_recording    = !grow;
		m_state.m_player.m_known    = true;
		if( coop )
			m_state.m_coop_role = coop_role_t::host;

		// --hud fullgame: a run 2.32 behind after Portal Carousel, now in Portal Gun.
		if( layout == "fullgame" ) {
			const auto play = [ & ]( const char* map, std::int32_t from, std::int32_t to ) {
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
				m_events.dispatch( map_loaded_event_t{ map } );
				m_events.dispatch( level_start_event_t{ map, from } );
				if( from > 0 )
					m_events.dispatch( entity_input_event_t{ "camera_intro", "point_viewcontrol", "TeleportToView", "", from } );
				m_state.m_tick = to;
				m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );
				m_events.dispatch( level_end_event_t{ map, to } );
			};
			play( "sp_a1_intro1", 100, 100 + 21150 );
			play( "sp_a1_intro2", 0, 1657 );
			std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "sp_a1_intro3" );
			m_events.dispatch( map_loaded_event_t{ m_state.m_map } );
			m_events.dispatch( level_start_event_t{ m_state.m_map, 0 } );
			m_state.m_tick = 0;
			m_fullgame_run = true;
			return true;
		}

		// --hud coop-splits: a Doors run 5.75 in, Blue ahead at the ground
		// with a gold, End Trigger reached by Orange only, the flags by
		// neither; coop-done: the same run finished in 6.28.
		if( layout == "coop-splits" || layout == "coop-done" ) {
			std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "mp_coop_doors" );
			m_state.m_challenge_mode = true;
			m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			timer::comparison_t comparison{ };
			if( timer::comparison_named( compare.c_str( ), comparison ) )
				m_timer.set_comparison( comparison );
			m_events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
			m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			const split_t live[]{ { "Ground Blue", 138 }, { "Ground Orange", 152 }, { "Portal", 236 }, { "Button Orange", 296 }, { "End Trigger Orange", 309 }, { "End Trigger Blue", 333 }, { "Flags Orange", 368 }, { "Flags Blue", 377 } };
			const bool    done = layout == "coop-done";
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

		// --hud coop-long: Polarity 12.33 in. both players past Catapult
		// Landing, Orange's button pressed, Blue at Button Stick (a split the
		// PB never reached, so its row shows only now) and Orange out of the
		// second funnel; End Trigger, which the PB never reached either, has
		// no row.
		if( layout == "coop-long" ) {
			triggers::trigger_set_t set;
			set.m_name           = "Polarity";
			set.m_maps           = { "mp_coop_tbeam_polarity" };
			set.m_default_action = triggers::action_t::split;
			for( const char* name : { "Catapult Landing Blue", "Catapult Landing Orange", "Excursion Funnel Reversal Button Orange", "Button Stick Blue", "Button Stick Orange",
			                          "Second Funnel Exit Blue", "Second Funnel Exit Orange", "End Trigger Blue", "End Trigger Orange" } ) {
				triggers::rule_t rule;
				rule.m_name = name;
				rule.m_kind = triggers::rule_kind_t::zone;
				rule.m_zone = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
				set.m_rules.push_back( rule );
			}
			if( !m_matcher.set( set, true, "cm" ) )
				return false;

			std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "mp_coop_tbeam_polarity" );
			m_state.m_challenge_mode = true;
			m_events.dispatch( map_loaded_event_t{ "mp_coop_tbeam_polarity" } );
			m_events.dispatch( level_start_event_t{ "mp_coop_tbeam_polarity", 1000 } );
			m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			const split_t live[]{ { "Catapult Landing Blue", 205 }, { "Catapult Landing Orange", 226 }, { "Excursion Funnel Reversal Button Orange", 398 }, { "Button Stick Blue", 520 }, { "Second Funnel Exit Orange", 681 } };
			for( const split_t& split : live )
				m_timer.split( split.m_name, 1000 + split.m_ticks );
			m_state.m_tick = 1740;
			return true;
		}

		// a run of Portal Carousel 18.00 in, two splits done, ahead of the PB.
		std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "sp_a1_intro2" );
		m_state.m_challenge_mode = true;
		timer::comparison_t comparison{ };
		if( timer::comparison_named( compare.c_str( ), comparison ) )
			m_timer.set_comparison( comparison );
		m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
		m_events.dispatch( cm_timer_start_event_t{ 1000 } );
		if( m_grow ) {
			m_timer.split( "A very long split name that must not overlap anything", 1000 + 216000 );
			m_timer.split( "Button", 1000 + 252000 );
		} else {
			m_timer.split( "Entry", 1264 );
			m_timer.split( "Button", 1781 );
		}
		m_state.m_tick = 1000 + ( m_grow ? 288000 : 1080 );

		m_clean   = layout == "clean" || layout == "leave-clean";
		m_no_bar  = layout == "nobar";
		m_leave   = layout == "leave" || layout == "leave-clean";
		m_maps    = layout == "maps";
		m_demo    = m_clean || m_no_bar || m_leave || m_maps || layout == "demo";
		m_present = layout == "present";
		if( m_demo ) {
			boards::PlaybackControls::sources_t playback{ };
			playback.m_ui      = &m_ui;
			playback.m_events  = &m_events;
			playback.m_hud     = &m_hud.registry( );
			playback.m_command = []( void*, const char* ) {
				return true;
			};
			// a single player run's first maps, Portal Gun in three demos (two
			// reloads), its second playing.
			if( m_maps ) {
				playback.m_list = []( void*, boards::list_demo_t* demos, std::size_t capacity, std::size_t& current ) {
					static constexpr boards::list_demo_t run[]{
					    { "Container Ride", 1404, 21090 },
					    { "Portal Carousel", 1578, 22668 },
					    { "Portal Gun", 812, no_time },
					    { "Portal Gun", 240, no_time },
					    { "Portal Gun", 1131, 24851 },
					    { "Smooth Jazz", 1820, 26671 },
					    { "Cube Momentum", 1702, 28373 },
					    { "Future Starter", 2190, no_time },
					    { "Future Starter", 1514, 32077 },
					    { "Secret Panel", 1650, 33727 },
					    { "Wakeup", 3801, 37528 },
					    { "Incinerator", 2433, 39961 },
					};
					const std::size_t count = std::min( capacity, sizeof( run ) / sizeof( run[ 0 ] ) );
					std::copy( run, run + count, demos );
					current = 3;
					return count;
				};
				playback.m_list_play = []( void*, std::size_t ) {
					return true;
				};
			}
			m_playback.set_demo( nullptr, m_maps ? "Run 4/12" : "Portal Carousel" );
			m_state.m_demo_playback  = true;
			m_state.m_demo_recording = false;
			if( !m_playback.install( playback ) )
				return false;

			// the demo loads, and the HUD makes room for the bar once it shows.
			m_state.m_loading = true;
			m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );
			m_state.m_loading = false;
		}
		return true;
	}

	void SampleHud::tick( ) {
		// moving forward and to the right, firing; a slow wobble so the speed changes.
		++m_frame;
		const float wobble          = static_cast< float >( std::sin( static_cast< double >( m_frame ) * 0.05 ) ) * 10.0f;
		m_state.m_player.m_velocity = { 290.0f + wobble, 87.0f, 96.0f };
		// in Portal Carousel's first room, looking a little down and left (the readouts, #501).
		m_state.m_player.m_position = { -1243.52f + wobble * 0.1f, 418.06f, -127.97f };
		m_state.m_player.m_angles   = { 12.48f, -97.31f + wobble * 0.05f, 0.0f };
		m_state.m_player.m_buttons  = button_forward | button_move_right | button_attack;

		// a scroll-wheel jump every one and a half seconds: one command,
		// one frame, which the HUD keeps lit for hud_inputs_hold.
		m_state.m_player.m_buttons_seen = m_state.m_player.m_buttons | ( m_frame % 90 == 0 ? button_jump : 0u );
		// --hud long: the run jumps ten minutes on and a demo starts.
		if( m_grow && m_frame == 240 ) {
			m_state.m_tick += 600 * 60;
			m_state.m_demo_recording = true;
		}
		if( m_clean && m_frame == 25 )
			m_ui.toast( "A notice over the demo" );
		if( m_clean && m_frame == 30 )
			m_playback.set_clean( true );
		// the speed and the inputs at the bottom edge, which the HUD lifts
		// clear of the bar while it shows (#948).
		if( m_demo && m_frame == 2 ) {
			for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index ) {
				const std::string& id = m_hud.registry( ).element( index )->m_id;
				if( id == "speed" || id == "inputs" )
					m_hud.registry( ).set_visible( index, true );
			}
		}
		if( m_no_bar && m_frame == 30 )
			m_playback.set_bar_hidden( true );
		if( m_leave && m_frame == 32 )
			m_playback.key( ui_key::escape );
		if( m_maps && m_frame == 20 )
			m_playback.key( ui_key::m );
		if( m_fullgame_run )
			++m_state.m_tick;
		// --hud partner-early: the countdown goes on a tick a frame, then the partner is there.
		if( m_partner_countdown >= 0 ) {
			--m_partner_countdown;
			m_partner_sync_hud.show( { partner_sync::kind_t::arriving, m_partner_countdown >= 0 ? 0 : -1, nullptr, m_partner_countdown } );
		}
		// frames around 60 FPS with some jitter and a hitch every two seconds,
		// for the performance overlay's numbers and graphs (#502).
		const double frame      = static_cast< double >( m_frame );
		const float  jitter     = static_cast< float >( std::sin( frame * 0.9 ) * 0.0008 + std::sin( frame * 0.11 ) * 0.0025 );
		const float  frame_time = 1.0f / 60.0f + jitter + ( m_frame % 120 == 60 ? 0.018f : 0.0f );
		m_events.dispatch( frame_event_t{ m_frame, frame_time, &m_state } );

		// the editor opens once the HUD shows the run's values.
		if( m_edit && m_frame == 5 )
			m_editor.open( );

		if( m_edit_state == "nobar" && m_frame == 6 )
			m_editor.toggle_bar( );

		// --hud-editor picker, search, picker-edit or picker-edit-right: the picker open, searched.
		const bool picker_edit = m_edit_state == "picker-edit" || m_edit_state == "picker-edit-right";
		if( ( m_edit_state == "picker" || m_edit_state == "search" || picker_edit ) && m_frame == 10 ) {
			m_editor.open_picker( );
			if( m_edit_state == "search" )
				m_editor.search( "speed" );
		}

		// --hud-editor share or import (#616): the Share panel exporting, or
		// previewing a layout that puts the timer at the bottom.
		if( ( m_edit_state == "share" || m_edit_state == "import" ) && m_frame == 20 ) {
			share::SharePanel& panel = m_editor.share_panel( );
			if( m_edit_state == "share" )
				panel.open( share::panel_mode_t::exporting );
			else {
				hud::shared_layout_t theirs = hud::share_layout( m_hud.registry( ), m_editor.layout( ), "Centred timer" );
				for( hud::shared_element_t& element : theirs.m_elements ) {
					if( element.m_id == "timer" )
						element.m_setting = "1 top 0 0.1";
				}
				panel.open( share::panel_mode_t::importing );
				panel.load( share::encode( share::kind_t::hud_layout, hud::share_version, hud::write_shared( theirs ) ) );
			}
		}

		// --hud-editor options: the element selected once it has a size; with
		// the picker open (#1213), the timer, or for picker-edit-right a mod's
		// element in the right half, so the options panel goes past the picker.
		// options-end: its last option focused too, which a panel taller than
		// the screen allows scrolls into view (#1221).
		const bool options_end = m_edit_state == "options-end";
		if( options_end && m_frame == 30 && m_editor.option_count( ) > 0 )
			m_editor.focus_option( m_editor.option_count( ) - 1 );
		if( ( m_edit_state == "options" || options_end || picker_edit ) && m_frame == 20 ) {
			const std::string selected = m_edit_state == "picker-edit-right" ? "mod1_element_2" : m_select;
			for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index ) {
				if( m_hud.registry( ).element( index )->m_id == selected )
					m_editor.select( static_cast< std::int32_t >( index ) );
			}
		}

		// once the editor has sizes: the speed element taken by its middle
		// and held 200 px up, 5 px right of the centre line, which it snaps
		// to; or, for top, dropped at the top edge on the centre line; or,
		// for resize (#875), the timer selected and its handle held, grown
		// until its bottom edge is 4 px short of the screen's middle line,
		// which it snaps to.
		const bool drag = m_edit_state == "drag";
		if( m_edit_state == "resize" && m_frame == 20 ) {
			for( std::size_t at = 0; at < m_editor.item_count( ); ++at ) {
				const hud::editor_item_t& item = m_editor.items( )[ at ];
				if( m_hud.registry( ).element( static_cast< std::size_t >( item.m_index ) )->m_id != "timer" || !item.m_measured )
					continue;

				m_editor.select( item.m_index );
				m_editor.press( item.m_left + item.m_width, item.m_top + item.m_height );
				m_editor.move( item.m_left + item.m_width, m_editor.screen_height( ) * 0.5f - 4.0f, false );
			}
			return;
		}
		if( ( !drag && m_edit_state != "top" ) || m_editor.selected( ) >= 0 || m_frame < 20 )
			return;
		for( std::size_t at = 0; at < m_editor.item_count( ); ++at ) {
			const hud::editor_item_t& item = m_editor.items( )[ at ];
			if( std::strcmp( m_hud.registry( ).element( static_cast< std::size_t >( item.m_index ) )->m_id.c_str( ), "speed" ) != 0 || !item.m_measured )
				continue;

			const float x = item.m_left + item.m_width * 0.5f;
			const float y = item.m_top + item.m_height * 0.5f;
			m_editor.press( x, y );
			if( drag ) {
				m_editor.move( m_editor.screen_width( ) * 0.5f + 5.0f, y - 200.0f, false );
				continue;
			}

			m_editor.move( m_editor.screen_width( ) * 0.5f, item.m_height * 0.5f, true );
			m_editor.release( m_editor.screen_width( ) * 0.5f, item.m_height * 0.5f, true );
		}
	}

	bool SampleHud::element_centre( const std::string& id, float& x, float& y ) {
		for( std::size_t at = 0; m_edit && at < m_editor.item_count( ); ++at ) {
			const hud::editor_item_t& item = m_editor.items( )[ at ];
			if( m_hud.registry( ).element( static_cast< std::size_t >( item.m_index ) )->m_id != id || !item.m_measured || !item.m_shown )
				continue;

			x = item.m_left + item.m_width * 0.5f;
			y = item.m_top + item.m_height * 0.5f;
			return true;
		}

		return false;
	}

	bool SampleHud::add_elements( const std::vector< std::string >& documents ) {
		for( std::size_t index = 0; index < documents.size( ); ++index ) {
			const std::string id = "sandbox_element_" + std::to_string( index );
			if( !m_hud.registry( ).add( { id, documents[ index ], "Sandbox element " + std::to_string( index + 1 ), 0.4f, 0.25f + 0.25f * static_cast< float >( index ), true } ) )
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
			// default, the readouts, #501), "visible 0" hides it.
			if( words[ word + 1 ] == "visible" && index < registry.count( ) ) {
				for( std::size_t layout = 0; layout < hud::layout_count; ++layout ) {
					hud::placement_t placement = registry.placement( index, static_cast< hud::layout_id_t >( layout ) );
					placement.m_visible        = words[ word + 2 ] == "1";
					registry.set_placement( index, static_cast< hud::layout_id_t >( layout ), placement );
				}
				m_select = words[ word ];
				continue;
			}

			// read as the layout's setting would read it; a value the option
			// doesn't take leaves it at its default.
			const hud::option_table_t  table  = registry.options( index );
			const std::size_t          option = table.find( words[ word + 1 ].c_str( ) );
			const std::string          text   = words[ word + 1 ] + "=" + words[ word + 2 ];
			const hud::option_values_t parsed = hud::parse_options( table, text.c_str( ) );
			if( index == registry.count( ) || option == table.count( ) )
				return false;

			// in every layout: the run picks its own a few frames in.
			for( std::size_t layout = 0; layout < hud::layout_count; ++layout ) {
				hud::option_values_t values = registry.values( index, static_cast< hud::layout_id_t >( layout ) );
				values[ option ]            = parsed[ option ];
				registry.set_values( index, static_cast< hud::layout_id_t >( layout ), values );
			}

			m_select = words[ word ];
		}

		return true;
	}

	bool SampleHud::edit( const std::string& state ) {
		m_edit_state = state;
		if( !m_editor.install( { &m_ui, &m_events, &m_hud, nullptr } ) )
			return false;
		m_state.m_demo_recording = true;
		if( state == "hidden" ) {
			for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index ) {
				if( m_hud.registry( ).element( index )->m_id == "attempt" )
					m_hud.registry( ).set_visible( index, false );
			}
		}

		// six made-up mods with twenty elements each; two shown, in the middle of the screen.
		if( state == "picker" || state == "search" || state == "picker-edit" || state == "picker-edit-right" ) {
			const char* const mods[]{ "Route notes", "Speed tools", "Coop helpers", "Input display", "Practice aids", "Stream overlay" };
			const char* const stems[]{ "Route marker", "Speed graph", "Partner panel", "Key overlay", "Practice note", "Stream label" };
			for( std::size_t mod = 0; mod < 6; ++mod ) {
				for( std::size_t number = 1; number <= 20; ++number ) {
					char label[ 48 ];
					std::snprintf( label, sizeof( label ), "%s %02u", stems[ mod ], static_cast< unsigned >( number ) );
					const bool         shown = mod == 1 && number <= 2;
					hud::hud_element_t element{ "mod" + std::to_string( mod ) + "_element_" + std::to_string( number ), "test/hud_element.rml", label, 0.45f + 0.12f * static_cast< float >( number - 1 ), 0.45f, shown };
					element.m_source = mods[ mod ];
					if( !m_hud.registry( ).add( element ) )
						return false;
				}
			}
		}

		m_edit = true;
		return true;
	}
}
