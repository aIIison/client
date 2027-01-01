#include "fullgame.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "clock.h"
#include "console.h"
#include "report.h"
#include "run/map_start.h"
#include "run/run_mode.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// the fullgame timer: the game's events, and a run from its start rule to its end rule.
namespace p2sr::fullgame {
	namespace {
		// the end rule a map has in this category; the category's m_end_count without one.
		std::size_t end_rule_on( const category_t& category, const char* map ) noexcept {
			std::size_t index = 0;
			while( index < category.m_end_count && std::strcmp( category.m_ends[ index ].m_map, map ) != 0 )
				++index;

			return index;
		}

		// between two maps with none loading.
		bool at_menu( const game_state_t& state ) noexcept {
			return !state.m_map[ 0 ] && !state.m_loading;
		}

		// what a chapter run starts with goes to the server's player.
		bool give_chapter_setup( void* game, const chapter_setup_t& setup, const char*& why ) {
			return static_cast< EngineBridge* >( game )->give_chapter_setup( setup.m_betsrighter, setup.m_fly, why );
		}
	}

	Timer::Timer( ) : Feature{ "autosplitter", "split fullgame runs automatically on map changes" } {
		goes_in( stage_t::fullgame );
		after< map_start::MapStart >( );
	}

	Timer::~Timer( ) {
		remove( );
	}

	void Timer::install( ) {
		fullgame_sources_t sources{ };

		// what it follows, and where it records runs.
		sources.m_events = &events( );
		sources.m_store  = &store( );
		sources.m_config = &config( );
		sources.m_state  = &client( ).game_state( );

		sources.m_give_setup   = &give_chapter_setup;
		sources.m_give_context = &game( );

		// a run counts the same way as an attempt.
		sources.m_not_legal         = component_callback< &run_mode::RunMode::fullgame_not_legal >;
		sources.m_not_legal_context = &client( );

		sources.m_level_began   = engine_callback< &EngineBridge::level_began >;
		sources.m_level_context = &client( );

		if( !install( sources ) )
			fail( "there is no room for its listeners" );
	}

	// the run saves are the approved ones bundled in the client folder, whatever the mode. a build without them still gets
	// the redirect; the Fullgame screen says they are missing.
	void Timer::first_frame( ) {
		// the bridge lists what it couldn't find among its own problems.
		client( ).require( game( ).redirect_saves( Client::run_saves_folder( ).c_str( ) ),
		                   "run saves (Vault, Container Ride) unavailable: the game's saves couldn't be kept out of its "
		                   "folder (see the engine bridge above)" );
	}

	bool Timer::install( const fullgame_sources_t& sources ) {
		if( !sources.m_events )
			return false;

		// start over.
		remove( );

		m_sources = sources;
		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		if( !listen( ) ) {
			remove( );
			return false;
		}

		// the player's choices.
		if( m_sources.m_config )
			add_settings( *m_sources.m_config );

		read_settings( );

		return true;
	}

	bool Timer::listen( ) {
		Events& events = *m_sources.m_events;

		// the levels.
		const bool levels =
		    events.add_listener< map_loaded_event_t >( member_callback< &Timer::map_loaded_event >, this ) &&
		    events.add_listener< level_start_event_t >( member_callback< &Timer::level_start_event >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &Timer::level_end_event >, this );

		// coop.
		const bool coop =
		    events.add_listener< coop_level_resume_event_t >( member_callback< &Timer::coop_resume_event >, this ) &&
		    events.add_listener< coop_level_transition_event_t >( member_callback< &Timer::coop_transition_event >,
		                                                          this );

		// the player, demos and the mode.
		const bool player =
		    events.add_listener< player_spawn_event_t >( member_callback< &Timer::player_spawn_event >, this ) &&
		    events.add_listener< demo_start_event_t >( member_callback< &Timer::demo_start_event >, this ) &&
		    events.add_listener< mode_changed_event_t >( member_callback< &Timer::mode_changed_event >, this );

		// and every frame.
		const bool frames = events.add_listener< frame_event_t >( member_callback< &Timer::frame_event >, this );

		const bool listening = levels && coop && player;
		if( !listening || !frames )
			return false;

		// the matchers come after the timer's own listeners, so a rule fires on a timer that is up to date.
		m_start_matcher.m_timer = this;
		m_start_matcher.m_start = true;

		triggers::listener_t start_listener{ };
		start_listener.m_start   = member_callback< &rule_matcher_t::on_rule >;
		start_listener.m_context = &m_start_matcher;

		if( !m_start_matcher.m_matcher.install( events, start_listener ) )
			return false;

		// the end's matcher, the same way.
		m_end_matcher.m_timer = this;

		triggers::listener_t end_listener{ };
		end_listener.m_start   = member_callback< &rule_matcher_t::on_rule >;
		end_listener.m_context = &m_end_matcher;

		return m_end_matcher.m_matcher.install( events, end_listener );
	}

	void Timer::remove( ) {
		// nothing calls the timer any more.
		m_start_matcher.m_matcher.remove( );
		m_end_matcher.m_matcher.remove( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		// nor the settings.
		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( member_callback< &Timer::on_setting >, this );

		m_listening = false;
		m_sources   = { };

		// no run is going, followed or watched.
		m_state         = timer::timer_state_t::idle;
		m_ticks         = 0;
		m_end_pending   = false;
		m_resumed       = false;
		m_transitioned  = false;
		m_following     = false;
		m_host_category = false;
		m_follow_set    = false;
		m_counting      = false;
		m_watching      = false;
		m_watch_poll    = nullptr;
	}

	void Timer::report( Report& report ) const {
		report_run( report );
		report_setups( report );
	}

	void Timer::report_run( Report& report ) const {
		const char* word = state_word( );

		// switched on, but a session with a recorded partner turns it off meanwhile.
		if( on( ) && !enabled( ) )
			word = "suspended";
		else if( on( ) && running( ) )
			word = waiting( ) ? "waiting" : "timing";
		else if( on( ) )
			word = "ready";

		report.state( "autosplitter", word );
		report.value( "category", m_category->m_id );
		report.value( "start", m_start_choice->m_id );
		report.value( "began", running( ) ? m_run_began : "none" );
		report.value( "splits", m_chapter_splits ? "chapters" : "maps" );
		report.value( "host_run", m_following );
		report.value( "reconnected", m_reconnected );
	}

	// what the player is given at the start of a chapter's run.
	void Timer::report_setups( Report& report ) const {
		const chapter_setup_t wanted = setup( );

		report.state( "fullgame_chapter_betsrighter", setup_word( wanted.m_betsrighter, m_given.m_betsrighter ) );
		report.value( "chosen", wanted.m_betsrighter );

		report.state( "fullgame_chapter_fly", setup_word( wanted.m_fly, m_given.m_fly ) );
		report.value( "chosen", wanted.m_fly );
	}

	const char* Timer::setup_word( bool wanted, bool given ) const noexcept {
		if( given )
			return m_setup_failed ? "failed" : "applied";

		if( !wanted )
			return "off";

		return m_setup_pending ? "requested" : "not_given";
	}

	// -- the rules --

	void Timer::judge_map( ) {
		m_own_map = plays_run( ) && run_map( *m_category, m_map );
	}

	// loading a set may allocate, which is fine once per map.
	void Timer::apply_rules( ) {
		// no rule holds on a map that isn't the run's.
		if( !m_own_map ) {
			m_start_matcher.m_matcher.clear( );
			m_end_matcher.m_matcher.clear( );
			return;
		}

		const category_t& category = *m_category;

		// does the run start on this map?
		const rule_t& start = start_rule( category, *m_start_choice );
		if( std::strcmp( start.m_map, m_map ) == 0 )
			m_start_matcher.m_matcher.set( rule_set( start ), m_coop, nullptr );
		else
			m_start_matcher.m_matcher.clear( );

		// does it end here? a map end rule is the timer's own (on_level_end): the matcher can't tell a map
		// change from a death's reload.
		const std::size_t end = end_rule_on( category, m_map );
		if( end < category.m_end_count && category.m_ends[ end ].m_kind != rule_kind_t::end ) {
			m_end_matcher.m_end = end;
			m_end_matcher.m_matcher.set( rule_set( category.m_ends[ end ] ), m_coop, nullptr );
		}
		else
			m_end_matcher.m_matcher.clear( );
	}

	void Timer::rule_matcher_t::on_rule( std::int32_t tick ) {
		// a coop guest's rules don't run (as in SAR): its run is the host's.
		if( m_timer->m_guest )
			return;

		if( !m_start ) {
			m_timer->end_rule( m_end, tick );
			return;
		}

		// a coop course's load rule fires at the level's resume instead (on_coop_resume).
		if( !m_timer->start_at_resume( ) )
			m_timer->start( tick );
	}

	const char* Timer::rules_problem( ) const noexcept {
		if( m_following )
			return nullptr;

		if( m_guest )
			return "a coop guest's rules don't run, so runs start and end only when a host on the client sends its run "
			       "(coop link)";

		if( m_sources.m_events && !m_sources.m_events->available( event_t::entity_input ) )
			return "entity inputs unavailable, so runs can't start or end (a coop guest doesn't see them) unless a "
			       "host on the client sends its run (coop link)";

		return nullptr;
	}

	// -- the events --

	void Timer::map_loaded_event( const map_loaded_event_t& event ) {
		on_map_loaded( event.m_map );
	}

	void Timer::level_start_event( const level_start_event_t& event ) {
		on_level_start( event.m_tick );
	}

	void Timer::player_spawn_event( const player_spawn_event_t& event ) {
		on_player_spawn( event.m_player );
	}

	void Timer::level_end_event( const level_end_event_t& event ) {
		on_level_end( event.m_tick );
	}

	void Timer::expect_level_demo( const char* name ) {
		m_level_demo = name;
	}

	void Timer::demo_start_event( const demo_start_event_t& event ) {
		// the recorder waits for a full update. only its first file requested at level start
		// can move the base; a later recording leaves all the play before it on the clock.
		if( m_level_demo.empty( ) || !event.m_name || m_level_demo != event.m_name )
			return;

		m_level_demo.clear( );
		if( own_run( ) && m_in_level && !m_category->m_coop && event.m_tick > m_level_base )
			m_level_base = event.m_tick;
	}

	void Timer::coop_resume_event( const coop_level_resume_event_t& event ) {
		on_coop_resume( event.m_tick );
	}

	void Timer::coop_transition_event( const coop_level_transition_event_t& event ) {
		on_coop_transition( event.m_tick );
	}

	void Timer::mode_changed_event( const mode_changed_event_t& event ) {
		on_mode( event.m_mode );
	}

	void Timer::frame_event( const frame_event_t& event ) {
		on_frame( *event.m_state, event.m_frame_time );
	}

	void Timer::on_map_loaded( const char* map ) {
		m_level_demo.clear( );

		// a followed finish was on the screen until here.
		back_to_own_category( );

		copy_text( m_map, map );
		judge_map( );
		apply_rules( );

		// a chapter's first map with no run going: the run that starts here gets its setups once the player
		// spawns in it. never mid-run, and an attempt at that chamber gets none.
		const bool first_map  = std::strcmp( m_map, m_category->m_first_map ) == 0;
		const bool run_begins = !running( ) && !m_following && first_map;
		m_setup_pending       = run_begins && m_own_map && setup( ).any( );

		// what the run before was given went with its player.
		if( !running( ) )
			m_given = { };

		// did the map an end rule waited on lead on to this one?
		const bool ended = m_end_pending && m_own_map && leads_to( *m_category, m_run_map, m_map );
		m_end_pending    = false;

		if( ended )
			end_fired( m_end_pending_index, m_end_pending_ticks );

		// Any% allows glitch skips on a game transition. a direct load is still checked.
		const bool allow_skip = m_from_transition && m_category->m_allow_skips;
		m_from_transition     = false;

		// a followed run is checked by the maps the guest sees.
		if( running( ) && m_own_map ) {
			reach_map( allow_skip );
			note_reconnect( );
		}

		if( !own_run( ) || !m_own_map )
			return;

		// coming back to the run's last map (a death, a save load, a chamber played in between) is no map change.
		if( std::strcmp( m_run_map, m_map ) == 0 )
			return;

		copy_text( m_run_map, m_map );

		// a run never comes back to its first map from another one: that is a new game, so the run ends as a
		// reset and the start rule begins the next one.
		const std::int32_t ticks = m_level_ticks + extra_ticks( );

		if( first_map ) {
			end( attempt_result_t::reset, ticks, "a new game" );
			m_given = { };
		}
		else
			map_split( m_map, ticks );
	}

	void Timer::on_player_spawn( std::int32_t player ) {
		if( !m_setup_pending || player != 0 )
			return;

		// the spawn comes a tick after the level starts and sets the player's damage mode afresh, so the
		// setups go after it.
		m_setup_pending = false;
		give_setup( );
	}

	void Timer::on_level_start( std::int32_t tick ) {
		if( running( ) && m_own_map )
			visit_level( );

		// a followed run counts from the host's count for this level when it came during the load, else on one of
		// the run's maps from here on the guest's own until it does.
		if( m_following && running( ) ) {
			if( host_counted( ) )
				follow_count( m_follow_ticks, m_follow_tick );
			else if( m_own_map )
				follow_count( m_ticks, tick );
		}

		// a run that a rule started before the level did counts from its rule. a coop level by the rules
		// counts from its resume instead, which can come before or after this.
		if( !m_in_level && !coop_rules( ) ) {
			m_level_base = tick;
			m_in_level   = true;
		}

		m_load_tail = true;
	}

	void Timer::on_level_end( std::int32_t tick ) {
		m_level_demo.clear( );

		// the next level gets its own resume and transition. a coop level left without its transition (a
		// restart, a disconnect) stops counting here, as any level does, and doesn't lead on.
		m_from_transition = m_transitioned && running( ) && m_own_map;
		const bool led_on = m_transitioned || !coop_rules( );
		m_from_menu       = false;
		m_resumed         = false;
		m_transitioned    = false;

		// a followed run stops counting until the next level; the host's count for the level that ended is
		// done with.
		if( m_following && running( ) ) {
			if( m_in_level && m_counting ) {
				m_ticks = followed_ticks( tick );
				end_visit( followed_visit( m_ticks ), m_ticks, visit_end_t::level_over );
			}

			m_counting = false;

			if( std::strcmp( m_follow_map, m_map ) == 0 )
				m_follow_set = false;

			m_in_level = false;
			return;
		}

		if( running( ) && m_in_level && m_own_map ) {
			if( m_sources.m_state )
				check_setup( *m_sources.m_state );

			finish_level( tick, visit_end_t::level_over );

			// what the run counted paused on Wakeup, for verifiers.
			if( m_wakeup_paused_seconds > 0.0 && std::strcmp( m_map, wakeup_map ) == 0 )
				console_print( "[p2sr] fullgame: %d paused ticks on sp_a1_wakeup are timed (the run's time %d ticks)\n",
				               static_cast< int >( wakeup_paused_ticks( ) ), static_cast< int >( m_ticks ) );
		}

		m_in_level = false;

		if( !running( ) || !m_own_map || !led_on || m_guest )
			return;

		// a map end rule's map ended: the run ends here once the next map turns out to be the one it leads to
		// (on_map_loaded).
		const std::size_t end = end_rule_on( *m_category, m_map );
		if( end < m_category->m_end_count && m_category->m_ends[ end ].m_kind == rule_kind_t::end ) {
			m_end_pending       = true;
			m_end_pending_index = end;
			m_end_pending_ticks = m_ticks;
		}
	}

	void Timer::on_mode( run_mode_t mode ) {
		m_practice_mode = mode == run_mode_t::practice;

		// a run that touched practice mode is never a PB.
		if( running( ) && m_practice_mode )
			m_practice = true;
	}

	void Timer::on_frame( const game_state_t& state, float frame_time ) {
		if( state.m_interval_per_tick > 0.0f )
			m_interval = state.m_interval_per_tick;

		m_challenge_mode = state.m_challenge_mode;
		m_coop           = state.m_coop_role != coop_role_t::none;
		m_guest          = state.m_coop_role == coop_role_t::guest;
		m_from_menu      = m_from_menu || at_menu( state );

		if( m_watching ) {
			follow_watch( state );
			return;
		}

		// some starts turn challenge mode on only once the level runs.
		const bool chamber = m_challenge_mode && !state.m_loading && !plays_run( );
		const bool playing = state.m_map[ 0 ] && !m_transitioned;
		if( chamber && playing && m_own_map )
			leave_to_chamber( state.m_tick );

		if( !running( ) ) {
			// in the menu the player picks its next run.
			if( at_menu( state ) )
				back_to_own_category( );

			return;
		}

		// the badge while a map is played; loads are left out, as run mode leaves them out of what a run had
		// (Solo Co-op's sv_cheats can't be told apart between maps).
		check_setup( state );

		// a followed run is the host's time: only in-level ticks from its count, whatever the guest's own
		// loads and settings.
		if( m_following ) {
			if( m_in_level && m_counting )
				m_ticks = followed_ticks( state.m_tick );

			return;
		}

		// on a map that isn't the run's its time stands still.
		if( !m_own_map )
			return;

		// a map left to the menu didn't lead on.
		if( at_menu( state ) ) {
			m_end_pending     = false;
			m_from_transition = false;
		}

		add_frame_time( state, frame_time );
		m_load_tail = false;

		// the live time holds still rather than step back when a level's count moves to its demo's first
		// tick (demo_start_event).
		m_ticks = std::max( m_ticks, run_ticks( state.m_tick ) );
	}

	// -- coop levels by the rules --

	bool Timer::coop_events( ) const noexcept {
		const Events* events = m_sources.m_events;

		return events && events->available( event_t::coop_level_resume ) &&
		       events->available( event_t::coop_level_transition );
	}

	bool Timer::coop_rules( ) const noexcept {
		// a coop guest's run is the host's.
		if( m_guest || m_following )
			return false;

		return m_category->m_coop && !m_challenge_mode && coop_events( );
	}

	bool Timer::start_at_resume( ) const noexcept {
		return coop_rules( ) && start_rule( *m_category, *m_start_choice ).m_kind == rule_kind_t::load;
	}

	void Timer::on_coop_resume( std::int32_t tick ) {
		// only the level's first resume says where it counts from.
		const bool first = !m_resumed;
		m_resumed        = true;

		if( first )
			m_resume_tick = tick;

		// a followed level held for its resume counts from here on, unless the host's resume came first.
		if( m_following ) {
			const bool held    = running( ) && m_in_level;
			const bool counted = m_own_map || host_counted( );
			if( held && counted && first && !m_transitioned )
				follow_count( m_count_ticks, m_count_tick );

			return;
		}

		if( m_transitioned || !m_own_map || !coop_rules( ) )
			return;

		// a course's load rule starts the run here (start counts from its tick).
		if( !running( ) ) {
			if( start_at_resume( ) && std::strcmp( start_rule( *m_category, *m_start_choice ).m_map, m_map ) == 0 )
				start( tick );

			return;
		}

		if( !m_in_level ) {
			m_level_base = tick;
			m_in_level   = true;
		}
	}

	void Timer::on_coop_transition( std::int32_t tick ) {
		m_transitioned = true;

		// a followed run holds the time until the host's split.
		if( m_following ) {
			if( running( ) && m_in_level && m_counting ) {
				m_ticks = followed_ticks( tick );
				end_visit( followed_visit( m_ticks ), m_ticks, visit_end_t::transition );
			}

			m_counting = false;
			return;
		}

		// else the level ends here.
		if( !coop_rules( ) )
			return;

		if( running( ) && m_in_level && m_own_map )
			finish_level( tick, visit_end_t::transition );

		m_in_level = false;
	}

	// -- the run's time --

	std::int32_t Timer::elapsed( std::int32_t tick ) const noexcept {
		return tick > m_level_base ? tick - m_level_base : 0;
	}

	std::int32_t Timer::run_ticks( std::int32_t tick ) const noexcept {
		const std::int32_t this_level = m_in_level ? elapsed( tick ) : 0;

		return m_level_ticks + this_level + extra_ticks( );
	}

	void Timer::finish_level( std::int32_t tick, visit_end_t how ) {
		m_level_ticks += elapsed( tick );
		m_ticks = m_level_ticks + extra_ticks( );
		end_visit( elapsed( tick ), m_ticks, how );
	}

	std::int32_t Timer::seconds_ticks( double seconds ) const noexcept {
		if( !( m_interval > 0.0f ) )
			return 0;

		return static_cast< std::int32_t >( std::llround( seconds / static_cast< double >( m_interval ) ) );
	}

	std::int32_t Timer::extra_ticks( ) const noexcept {
		return seconds_ticks( m_extra_seconds );
	}

	std::int32_t Timer::wakeup_paused_ticks( ) const noexcept {
		return seconds_ticks( m_wakeup_paused_seconds );
	}

	bool Timer::counts_pauses( ) const noexcept {
		if( !running( ) || m_following || !m_own_map || !m_in_level )
			return false;

		return !m_category->m_coop && std::strcmp( m_map, wakeup_map ) == 0;
	}

	void Timer::add_frame_time( const game_state_t& state, float frame_time ) {
		if( !( frame_time > 0.0f ) )
			return;

		// between levels nothing counts, unless loads do (load_removal off) or the category times the menu.
		// the frame after a level start still spans the end of the load.
		if( !m_in_level || m_load_tail ) {
			if( !m_load_removal || ( at_menu( state ) && m_category->m_menu_timed ) )
				m_extra_seconds += frame_time;

			return;
		}

		// paused ticks don't move the game's tick, so the frame time counts, as for a load.
		if( !state.m_paused || state.m_loading || !counts_pauses( ) )
			return;

		m_extra_seconds += frame_time;
		m_wakeup_paused_seconds += frame_time;
	}

	// -- the run's start and end --

	bool Timer::plays_run( ) const noexcept {
		const game_state_t* state = m_sources.m_state;

		return !state || ( !state->m_challenge_mode && !state->m_demo_playback );
	}

	void Timer::leave_to_chamber( std::int32_t tick ) {
		// what was played of the level before that is the run's time.
		if( own_run( ) && m_in_level )
			finish_level( tick, visit_end_t::chamber );

		// from here on the map isn't the run's.
		judge_map( );
		apply_rules( );

		// a run still on its first map can't be told from one this chamber began.
		if( own_run( ) && std::strcmp( m_run_map, m_category->m_first_map ) == 0 )
			end( attempt_result_t::reset, m_ticks, "challenge mode on its first map" );
	}

	// a start or finish input can arrive between two frame events.
	void Timer::check_setup( const game_state_t& state ) {
		if( m_sources.m_not_legal && state.m_map[ 0 ] && !state.m_loading )
			m_not_legal |= m_sources.m_not_legal( m_sources.m_not_legal_context );
	}

	void Timer::start( std::int32_t tick ) {
		// a death or a save reload on the first map fires the start rule again; starting over is the reset
		// key's.
		if( running( ) || m_watching || !enabled( ) )
			return;

		// nothing of the last run stays.
		m_following             = m_host_starts;
		m_follow_set            = false;
		m_counting              = false;
		m_end_pending           = false;
		m_extra_seconds         = 0.0;
		m_wakeup_paused_seconds = 0.0;
		m_load_tail             = false;
		m_split_count           = 0;
		m_ends_fired            = 0;
		m_from_transition       = false;

		// which run it is.
		const run_id_t before = m_run_id;
		m_host_id             = m_host_run_id != run_id_t{ };
		m_run_id              = m_host_id ? m_host_run_id : new_run_id( );
		m_earlier_id          = { };

		// a guest that comes back to the host's run keeps the maps it saw and the marks against it.
		const bool goes_on = m_host_id && m_run_id == before;
		if( goes_on )
			note_reconnect( );
		else
			forget_marks( );

		if( m_sources.m_state )
			check_setup( *m_sources.m_state );

		// an explicit start input takes precedence even if the recorder is still waiting.
		if( start_rule( *m_category, *m_start_choice ).m_kind == rule_kind_t::entity )
			m_level_demo.clear( );

		// the rules time a save start, and chapter 6, from a fixed time.
		m_state       = timer::timer_state_t::running;
		m_level_ticks = start_ticks( *m_category, *m_start_choice );
		m_ticks       = m_level_ticks;
		m_level_base  = tick;

		// a coop level before its resume counts from it.
		m_in_level = !coop_rules( ) || ( m_resumed && !m_transitioned );

		// what the run is stored as: the setups chosen now are its variant.
		m_run_setup  = setup( );
		m_run_start  = m_start_choice;
		m_run_began  = m_sources.m_level_began ? m_sources.m_level_began( m_sources.m_level_context ) : "unknown";
		m_run_coop   = m_coop;
		m_practice   = m_practice || m_practice_mode;
		m_started_at = m_sources.m_unix_time ? m_sources.m_unix_time( ) : 0;

		// the first split begins here.
		copy_text( m_run_map, m_map );
		copy_text( m_segment_map, m_map );
		m_segment_chapter = map_chapter( m_map );

		// a guest may still be loading (follow_start).
		if( !m_following )
			visit_level( );

		load_comparison( m_run_setup );
		start_history( goes_on );

		if( !m_sources.m_events )
			return;

		// tell the others.
		char key[ max_store_category ];
		store_category( *m_category, key, sizeof( key ), m_run_setup );

		timer_start_event_t started{ };
		started.m_timer    = timer_kind_t::fullgame;
		started.m_map      = m_category->m_first_map;
		started.m_category = key;
		started.m_tick     = tick;
		m_sources.m_events->dispatch( started );
	}

	bool Timer::reset_run( ) {
		if( !own_run( ) )
			return false;

		end( attempt_result_t::reset, m_ticks, "a reset in the client" );

		return true;
	}

	// as a reset, as the Restart key ends it. the new run may start on the map the old one is on, which is no map change
	// for the timer, so it would carry on.
	bool Timer::end_run_after( bool started ) {
		if( started )
			reset_run( );

		return started;
	}

	bool Timer::solo_coop_run( ) const {
		const game_state_t& state = client( ).game_state( );

		// is a coop map loaded out of challenge mode?
		if( !state.m_map[ 0 ] || state.m_challenge_mode || !cm::coop_map( state.m_map ) )
			return false;

		return game( ).coop_partner( ) == coop_partner_t::splitscreen &&
		       category( ).m_session == session_t::splitscreen;
	}

	void Timer::end_rule( std::size_t index, std::int32_t tick ) {
		end_fired( index, run_ticks( tick ) );
	}

	void Timer::end_fired( std::size_t index, std::int32_t ticks ) {
		if( !own_run( ) || index >= m_category->m_end_count )
			return;

		// a category that needs every end rule waits for the last of them.
		m_ends_fired |= 1u << index;

		const std::uint32_t every = ( 1u << m_category->m_end_count ) - 1;
		if( m_category->m_every_end && m_ends_fired != every )
			return;

		segment_split( ticks );
		end( attempt_result_t::finished, ticks, "its end rule" );
	}

	bool Timer::missing_chambers( ) const noexcept {
		if( !m_category->m_required_courses )
			return false;

		for( std::size_t i = 0; i < cm_map_count; ++i ) {
			const cm_map_t& map = cm_maps[ i ];
			if( map.m_mode == cm_mode_t::coop && map.m_chapter <= m_category->m_required_courses && !m_visited[ i ] )
				return true;
		}

		return false;
	}

	void Timer::end( attempt_result_t result, std::int32_t ticks, const char* why ) {
		const bool finished = result == attempt_result_t::finished;

		if( m_in_level && m_sources.m_state )
			check_setup( *m_sources.m_state );

		if( finished && missing_chambers( ) )
			m_skipped_map = true;

		m_state = finished ? timer::timer_state_t::finished : timer::timer_state_t::idle;
		end_last_visit( ticks );
		m_history.m_over = why;
		m_ticks          = ticks;

		// a run that the setup or a skipped map kept from counting is never stored: not as a PB, a gold or an attempt,
		// the same as a cm attempt.
		if( m_not_legal == 0 && !m_skipped_map )
			store_run( result, ticks );

		// the other features hear of it.
		if( Events* events = m_sources.m_events ) {
			if( finished ) {
				timer_finish_event_t finish{ };
				finish.m_timer             = timer_kind_t::fullgame;
				finish.m_ticks             = ticks;
				finish.m_interval_per_tick = m_interval;
				finish.m_seconds           = static_cast< double >( ticks ) * static_cast< double >( m_interval );
				events->dispatch( finish );
			}
			else
				events->dispatch( timer_reset_event_t{ timer_kind_t::fullgame, ticks } );
		}

		// a reset timer shows zero.
		if( result == attempt_result_t::reset )
			m_ticks = 0;
	}

	// -- p2sr_status --

	std::string Timer::status( ) const {
		// what the run is doing.
		const char* const states[]{ "idle", "running", "finished" };
		const char*       state = states[ static_cast< std::size_t >( m_state ) ];

		if( m_watching )
			state = "watching a run's demos";
		else if( waiting( ) )
			state = "waiting for one of its maps";

		char time[ 16 ];
		timer::format_time( m_ticks, time, sizeof( time ), m_interval );

		// its last split.
		char last[ 112 ]{ };

		if( m_split_count > 0 ) {
			const split_t& split = m_splits[ m_split_count - 1 ].m_split;
			char           at[ 16 ];
			timer::format_time( split.m_ticks, at, sizeof( at ), m_interval );

			std::snprintf( last, sizeof( last ), ", last %s at %s (%d ticks)", split.m_name, at,
			               static_cast< int >( split.m_ticks ) );
		}

		// how it starts: single player's choice, or a chapter run's setups (the run's while one goes, else
		// the next one's).
		char starts[ 80 ]{ };

		if( m_category->m_start_choice )
			std::snprintf( starts, sizeof( starts ), ", start %s", m_start_choice->m_name );

		const chapter_setup_t shown = running( ) ? m_run_setup : setup( );
		if( shown.any( ) )
			std::snprintf( starts, sizeof( starts ), ", setups%s%s", shown.m_betsrighter ? " betsrighter" : "",
			               shown.m_fly ? " crouch fly" : "" );

		// the paused time it counts.
		char paused[ 48 ]{ };

		if( m_wakeup_paused_seconds > 0.0 )
			std::snprintf( paused, sizeof( paused ), ", %d paused ticks on Wakeup",
			               static_cast< int >( wakeup_paused_ticks( ) ) );

		const char* const skipped     = m_skipped_map ? ", skipped a map" : "";
		const char* const reconnected = m_reconnected ? ", reconnected" : "";

		char line[ 480 ];
		std::snprintf( line, sizeof( line ),
		               "fullgame: %s (%s)%s, %s, %s (%d ticks), %u splits%s, split per %s, loads %s%s%s%s",
		               m_category->m_name, m_category->m_id, starts, state, time, static_cast< int >( m_ticks ),
		               static_cast< unsigned >( m_split_count ), last, m_chapter_splits ? "chapter" : "map",
		               m_load_removal ? "removed" : "counted", paused, skipped, reconnected );

		// what keeps it from working, or from being exact.
		std::string lines = line;

		if( const char* why = rules_problem( ) )
			lines += std::string{ "\nfullgame: " } + why;

		// a followed run's counts are the host's.
		if( m_category->m_coop && !m_following && !coop_events( ) )
			lines += "\nfullgame: coop times aren't exact to the rules: the coop level resume and transition events are "
			         "unavailable, so each level counts from its start to its end, transition videos included";

		return lines;
	}

	// -- the load_removal row --

	LoadRemoval::LoadRemoval( ) : Feature{ "load_removal", "pause the fullgame timer while the game loads" } {
		row( "Fullgame", "Load removal", "Pauses the timer while the game loads." );
		goes_in( stage_t::fullgame );
		needs< Timer >( );
	}

	void LoadRemoval::report( Report& report ) const {
		// a coop host's client counts its run by its own setting, which doesn't come over the link.
		const bool follows = get< Timer >( ).following( );

		report.state( "load_removal", follows ? "unknown" : state_word( ) );
		report.value( "clock_owner", follows ? "host" : "own" );
	}

	// the timer removes them until it is told not to, so it hears a row that was never on too.
	void LoadRemoval::follow( ) {
		get< Timer >( ).set_load_removal( on( ) );
	}
}
