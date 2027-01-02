#include "run/restart.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/robot_switch.h"
#include "find_or_add.h"
#include "fullgame/fullgame.h"
#include "map_start.h"
#include "report.h"
#include "run/instant_restart.h"
#include "takeover/takeover.h"
#include "ui.h"
#include "workshop_map.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

// restarting the chamber or the fullgame run, by key or once the attempt is too far behind.
namespace p2sr::restart {
	namespace {
		constexpr const char* restart_waits{ "The run restarts once your partner has loaded" };

		// -- what it asks of the client, which is their context --

		// a run save is in the client folder's saves/.
		bool load_run_save( void* client, const char* save ) {
			const std::filesystem::path folder = std::filesystem::u8path( Client::run_saves_folder( ) );
			const std::filesystem::path file   = folder / ( std::string{ save } + ".sav" );

			std::error_code error;

			// is it there?
			if( !std::filesystem::is_regular_file( file, error ) )
				return false;

			char command[ 96 ];

			// load it out of challenge mode.
			if( !fullgame::load_line( save, command, sizeof( command ) ) )
				return false;

			return static_cast< Client* >( client )->run_command( command );
		}

		// a Solo Co-op run starts in splitscreen, as from Play.
		bool start_run_map( void* context, const char* map ) {
			Client&    client = *static_cast< Client* >( context );
			const bool solo   = client.get< coop::RobotSwitch >( ).solo_category_chosen( );

			return solo ? client.get< map_start::MapStart >( ).start_solo_coop( map ) : client.get< map_start::MapStart >( ).start_map( map, false );
		}

		// a takeover goes back to its lead-in, anything else to the level's start. false when the level has to load.
		bool restart_at_once( void* context ) {
			const Client&       client   = *static_cast< Client* >( context );
			takeover::Takeover& takeover = client.get< takeover::Takeover >( );

			return takeover.running( ) ? takeover.retry( ) : client.get< instant_restart::InstantRestart >( ).restart( );
		}

		std::uint64_t session_partner( void* context ) {
			const Client& client = *static_cast< Client* >( context );
			return partner_id( client.get< coop_lobby::CoopLobbyScreen >( ).game_session( ) );
		}

		// out of challenge mode, Restart starts the fullgame category again, in the mode the player is in: from a run
		// save or on the first map.
		reset_actions_t reset_actions( Client& client ) {
			reset_actions_t actions{ };
			actions.m_context = &client;

			// where the run starts again.
			actions.m_load       = &load_run_save;
			actions.m_start      = &start_run_map;
			actions.m_partner    = engine_callback< &EngineBridge::coop_partner >;
			actions.m_partner_id = &session_partner;

			// a coop run resets the players' progress, as the coop lobby does.
			actions.m_coop.m_context    = &client;
			actions.m_coop.m_command    = member_callback< &Client::run_command >;
			actions.m_coop.m_set_global = engine_callback< &EngineBridge::set_server_global >;

			// the course starts once that reset has arrived.
			actions.m_coop_wait.m_context   = &client;
			actions.m_coop_wait.m_progress  = component_callback< &coop_lobby::CoopLobbyScreen::saved_progress >;
			actions.m_coop_wait.m_send      = component_callback< &coop::Link::send_reset >;
			actions.m_coop_wait.m_confirmed = component_callback< &coop::Link::reset_confirmed >;

			return actions;
		}
	}

	bool behind_pace( std::int32_t ticks, std::int32_t pb_ticks, const timer::live_split_t* splits,
	                  std::size_t split_count, std::int32_t margin_ticks ) noexcept {
		if( pb_ticks == no_time || pb_ticks < 0 )
			return false;

		// the attempt already took longer than the PB.
		if( ticks > pb_ticks + margin_ticks )
			return true;

		// or one of its splits came too late.
		for( std::size_t index = 0; splits && index < split_count; ++index ) {
			const std::int32_t delta = splits[ index ].m_pb_delta;
			if( delta != no_time && delta > margin_ticks )
				return true;
		}

		return false;
	}

	std::int32_t margin_ticks( float seconds, float interval_per_tick ) noexcept {
		const bool has_margin   = std::isfinite( seconds ) && seconds > 0.0f;
		const bool has_interval = std::isfinite( interval_per_tick ) && interval_per_tick > 0.0f;
		if( !has_margin || !has_interval )
			return 0;

		return static_cast< std::int32_t >( std::lround( seconds / interval_per_tick ) );
	}

	const char* level_command( const game_state_t& state ) noexcept {
		return state.m_coop_role == coop_role_t::host ? "mp_restart_level" : "restart_level";
	}

	reset_plan_t plan_reset( const game_state_t& state, const fullgame::category_t* category,
	                         const fullgame::start_choice_t* choice, bool practice ) noexcept {
		const bool guest = state.m_coop_role == coop_role_t::guest;

		// in practice the level restarts as a chamber does, whatever the map, and so does a workshop map.
		// the same commands restart a level out of challenge mode (docs/re/restart.md).
		const bool in_workshop = workshop_map( state.m_map );
		const bool level       = state.m_map[ 0 ] && ( state.m_challenge_mode || practice || in_workshop );
		if( level || !category || !choice ) {
			if( !level )
				return { reset_kind_t::unavailable, nullptr,
				         "[p2sr] restart: only in challenge mode, a workshop map, or any map in practice" };

			return plan_level( state );
		}

		// a run is reset by the host's client for both.
		if( guest )
			return { reset_kind_t::host_run, nullptr, nullptr };

		// an online host whose category isn't a coop one restarts the level for both, as the game's own Restart
		// does: any other run would end the session.
		const bool online_host = state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
		if( online_host && category->m_session != fullgame::session_t::coop )
			return plan_level( state );

		// the category starts again from its run save or its first map.
		const fullgame::start_plan_t plan = fullgame::start_plan( *category, *choice );
		if( plan.m_save )
			return { reset_kind_t::load_save, plan.m_save, nullptr };

		if( plan.m_session == fullgame::session_t::coop ) {
			if( state.m_coop_role != coop_role_t::host )
				return { reset_kind_t::unavailable, nullptr,
				         "[p2sr] restart: a coop run restarts as the host, with your partner in the map" };

			return { reset_kind_t::coop_map, plan.m_map, nullptr };
		}

		return { reset_kind_t::start_map, plan.m_map, nullptr };
	}

	reset_plan_t plan_level( const game_state_t& state ) noexcept {
		// the host's restart restarts both players, as the stock one does. its server takes the same command from
		// the guest, as from the stock pause menu's Restart (docs/re/restart.md).
		if( state.m_coop_role == coop_role_t::guest )
			return { reset_kind_t::host_level, "mp_restart_level", nullptr };

		return { reset_kind_t::chamber, level_command( state ), nullptr };
	}

	bool resets_run( reset_kind_t kind ) noexcept {
		switch( kind ) {
		case reset_kind_t::load_save:
		case reset_kind_t::start_map:
		case reset_kind_t::coop_map:
		case reset_kind_t::host_run:
			return true;
		default:
			return false;
		}
	}

	Restart::Restart( ) : Feature{ "auto_restart", "restart the chamber once you fall behind PB pace" } {
		row( "Challenge mode", "Restart when behind your PB",
		     "Restarts the chamber once you fall behind it, whatever you compare against." );
		off_by_default( );

		// the timer has loaded the PB by then.
		after< timer::Timer >( );
	}

	Restart::~Restart( ) {
		remove( );
	}

	void Restart::install( ) {
		restart_sources_t sources{ };

		// what it reads, and the two timers it restarts.
		sources.m_events   = &events( );
		sources.m_config   = &config( );
		sources.m_state    = &client( ).game_state( );
		sources.m_timer    = &get< timer::Timer >( );
		sources.m_fullgame = &get< fullgame::Timer >( );
		sources.m_reset    = reset_actions( client( ) );

		// it restarts through the console.
		sources.m_run         = member_callback< &Client::run_command >;
		sources.m_run_context = &client( );

		// in practice any level restarts.
		sources.m_mode         = member_callback< &Client::mode >;
		sources.m_mode_context = &client( );

		// a coop guest's reset is asked of the host's client.
		sources.m_ask_host    = component_callback< &coop::Link::request_restart >;
		sources.m_ask_context = &client( );

		// an attempt a takeover started doesn't restart by itself.
		sources.m_taken_over         = component_callback< &takeover::Takeover::running >;
		sources.m_taken_over_context = &client( );

		// where it says why it can't.
		sources.m_print         = &console_print_line;
		sources.m_toast         = &show_toast< toast_t::info >;
		sources.m_toast_context = &client( );

		// in practice from a savestate.
		sources.m_instant         = &restart_at_once;
		sources.m_instant_context = &client( );

		if( !install( sources ) )
			fail( "its settings or listeners couldn't be added" );
	}

	bool Restart::install( const restart_sources_t& sources ) {
		const bool parts    = sources.m_events && sources.m_config && sources.m_timer;
		const bool complete = parts && sources.m_state && sources.m_run;
		if( m_installed || !complete )
			return false;

		m_sources = sources;

		// how far behind the PB auto-restart waits.
		setting_info_t margin{ };
		margin.m_name        = margin_setting;
		margin.m_owner       = "client";
		margin.m_section     = "Challenge mode";
		margin.m_label       = "Seconds behind your PB";
		margin.m_description = "The chamber restarts once you are this far behind.";
		margin.m_type        = setting_type_t::decimal;
		margin.m_default     = default_margin_seconds;
		margin.m_minimum     = 0.0;
		margin.m_maximum     = 60.0;
		m_margin_setting     = find_or_add( *sources.m_config, margin );

		// all of the listeners, or none.
		Events&    events = *sources.m_events;
		const bool added  = m_margin_setting != invalid_setting &&
		                   events.add_listener< cm_timer_start_event_t >( member_callback< &Restart::on_start >,
		                                                                  this ) &&
		                   events.add_listener< frame_event_t >( member_callback< &Restart::on_frame >, this ) &&
		                   events.add_listener< level_end_event_t >( member_callback< &Restart::on_level_end >, this ) &&
		                   events.add_listener< map_loaded_event_t >( member_callback< &Restart::on_map_loaded >, this );
		m_installed = true;

		if( !added )
			remove( );

		return added;
	}

	void Restart::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_events->remove_listeners( this );
		m_installed = false;
		m_armed     = false;
		drop( );
	}

	void Restart::report( Report& report ) const {
		const char* word = state_word( );

		// a takeover played the attempt's start; else there is no PB, or no attempt.
		const bool taken_over = m_sources.m_taken_over && m_sources.m_taken_over( m_sources.m_taken_over_context );

		if( on( ) && m_armed )
			word = "armed";
		else if( on( ) )
			word = taken_over ? "inhibited" : "waiting";

		report.state( "auto_restart", word );

		if( m_armed )
			report.value( "margin_ticks", m_margin );

		// a coop run's progress is reset before it starts again.
		const bool guest = m_sources.m_state && m_sources.m_state->m_coop_role == coop_role_t::guest;

		report.state( "coop_run_reset", m_reset_map ? "waiting" : "off" );
		m_last_reset.report_progress( report, guest );
		m_last_reset.report_dialogue( report, "coop_run_dialogue_reset", guest );
	}

	void Restart::say_once( const char* why ) {
		if( m_said == why )
			return;

		m_said = why;

		if( m_sources.m_print )
			m_sources.m_print( m_sources.m_print_context, why );
	}

	reset_plan_t Restart::plan( ) const noexcept {
		if( !m_installed )
			return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: not available" };

		const fullgame::Timer* fullgame = m_sources.m_fullgame;
		const bool             practice = m_sources.m_mode && m_sources.m_mode( m_sources.m_mode_context ) == run_mode_t::practice;

		return plan_reset( *m_sources.m_state, fullgame ? &fullgame->category( ) : nullptr,
		                   fullgame ? &fullgame->start_choice( ) : nullptr, practice );
	}

	bool Restart::request_quick( ) {
		return ( plan( ).m_kind == reset_kind_t::chamber && restart_quickly( ) ) || request( );
	}

	bool Restart::request( ) {
		return carry_out( plan( ) );
	}

	bool Restart::carry_out( const reset_plan_t& plan ) {
		switch( plan.m_kind ) {
		case reset_kind_t::chamber:
			return restart_chamber( plan.m_target );
		case reset_kind_t::unavailable:
			say_once( plan.m_why );
			return false;
		case reset_kind_t::host_level:
		case reset_kind_t::host_run:
			return ask_host( plan );
		default:
			return reset_run( plan );
		}
	}

	bool Restart::request_reload( ) {
		if( !resets_run( plan( ).m_kind ) )
			return request( );

		// the run is starting again already.
		if( resetting( ) )
			return true;

		// a coop run goes on in the level that restarts: the timer takes it as one more visit. no timer has to run, as a
		// guest of a host without the client has none.
		const game_state_t& state = *m_sources.m_state;
		if( state.m_coop_role != coop_role_t::none )
			return carry_out( plan_level( state ) );

		tell( "Reload level works in challenge mode, workshop maps, Practice and coop. Restart starts your run again." );
		return false;
	}

	// -- a coop guest's restart --

	// a guest's restart is the host's: a level through the host's server, which takes the command from either player, a run
	// through the host's client.
	bool Restart::ask_host( const reset_plan_t& plan ) {
		m_said = nullptr;

		if( plan.m_kind == reset_kind_t::host_level )
			return m_sources.m_run( m_sources.m_run_context, plan.m_target );

		m_asking = true;
		m_asked  = false;

		return ask_for_run( );
	}

	// false when the host has no client to ask. while the level loads, or the host's client hasn't said hello in it yet,
	// it is asked later.
	bool Restart::ask_for_run( ) {
		// nobody is left to ask.
		if( at_menu( *m_sources.m_state ) ) {
			m_asking = false;
			return false;
		}

		if( m_sources.m_state->m_loading )
			return true;

		m_asked = m_sources.m_ask_host && m_sources.m_ask_host( m_sources.m_ask_context );
		if( m_asked || partner( ) == coop_partner_t::unknown )
			return true;

		// a stock host has no way to hear it (docs/re/restart.md).
		m_asking = false;
		say_once( "[p2sr] restart: only the host can reset a coop run here: their game doesn't run P2SR Client" );
		tell( "Only the host can restart this run: their game doesn't run P2SR Client" );

		return false;
	}

	void Restart::tell( const char* text ) {
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_toast_context, text );
	}

	void Restart::host_answered( coop::restart_answer_t answer ) {
		if( !m_asking )
			return;

		m_asking = false;

		if( answer == coop::restart_answer_t::busy )
			tell( "The host is in a menu or loading, so the run didn't restart" );
		else if( answer == coop::restart_answer_t::refused )
			tell( "The host's game can't restart the run here" );
	}

	void Restart::on_level_end( const level_end_event_t& ) {
		// the host was loading and never read it.
		m_asked = false;

		// a coop run's reset didn't reach both players in time: they get it in the next level.
		if( m_reset_map ) {
			m_start_here    = false;
			m_partner_loads = true;
		}
	}

	void Restart::on_map_loaded( const map_loaded_event_t& ) {
		m_last_reset.level_loaded( partner_now( ) );

		// a Restart from the level before.
		if( m_reset_map && partner_loads( ) )
			tell( restart_waits );

		// both pressed Restart when the host's run is over by now: the new one isn't restarted again.
		const fullgame::Timer* run     = m_sources.m_fullgame;
		const bool             goes_on = run && run->following( ) && run->state( ) == timer::timer_state_t::running;
		m_asking                       = m_asking && goes_on;
	}

	// -- the chamber and the run --

	bool Restart::restart_quickly( ) {
		if( !m_sources.m_instant || !m_sources.m_instant( m_sources.m_instant_context ) )
			return false;

		m_said  = nullptr;
		m_armed = false;

		return true;
	}

	bool Restart::restart_chamber( const char* command ) {
		m_said  = nullptr;
		m_armed = false;

		return m_sources.m_run( m_sources.m_run_context, command );
	}

	// the run ends as a reset first (its demos are filed as one), then
	// the category starts again; its start rule begins the next run.
	bool Restart::reset_run( const reset_plan_t& plan ) {
		// the key again while the reset is on its way: the course starts anyway.
		if( plan.m_kind == reset_kind_t::coop_map && resetting( ) )
			return true;

		const reset_actions_t& actions = m_sources.m_reset;
		m_said                         = nullptr;
		m_sources.m_fullgame->reset_run( );

		// a run save loads.
		if( plan.m_kind == reset_kind_t::load_save ) {
			if( actions.m_load && actions.m_load( actions.m_context, plan.m_target ) )
				return true;

			say_once( "[p2sr] restart: the run save isn't in the client's folder" );
			return false;
		}

		return plan.m_kind == reset_kind_t::coop_map ? reset_coop( plan.m_target ) : start_run( plan.m_target );
	}

	void Restart::drop( ) noexcept {
		m_asking    = false;
		m_reset_map = nullptr;
	}

	bool Restart::start_run( const char* map ) {
		const reset_actions_t& actions = m_sources.m_reset;
		if( actions.m_start && actions.m_start( actions.m_context, map ) )
			return true;

		say_once( "[p2sr] restart: the run's first map couldn't start" );
		return false;
	}

	// the host's server resets both players and its dialogue flags, as the coop lobby does; the course starts
	// once that arrived, as the level change would drop it. no new session: its copy of the calibration
	// progress only picks the map of a menu start, and this start names its own (docs/re/coop.md).
	bool Restart::reset_coop( const char* map ) {
		m_reset_map     = map;
		m_start_here    = false;
		m_partner_loads = partner_loads( );

		// the server resets only who is in the level.
		if( m_partner_loads ) {
			tell( restart_waits );
			return true;
		}

		return send_reset( );
	}

	// a partner on another computer is on the way into this level.
	bool Restart::partner_loads( ) const {
		const game_state_t& state = *m_sources.m_state;
		return !state.m_splitscreen && !state.m_partner.m_known && partner_now( ) != no_partner;
	}

	bool Restart::send_reset( ) {
		m_last_reset.begin( partner_now( ) );

		const coop_lobby::reset_result_t result = coop_lobby::reset_progress( m_sources.m_reset.m_coop, m_last_reset );
		if( result == coop_lobby::reset_result_t::refused ) {
			say_once( "[p2sr] restart: the game refused the progress reset" );
			m_reset_map = nullptr;
			return false;
		}

		if( result == coop_lobby::reset_result_t::dialogue_kept )
			say_once( "[p2sr] restart: GLaDOS's dialogue flags couldn't be cleared (p2sr_status says why)" );

		m_reset_wait.begin( );
		return true;
	}

	bool Restart::reset_before_start( ) {
		const bool start_here = plan( ).m_kind == reset_kind_t::coop_map && run_can_start_here( );
		if( !request( ) )
			return false;

		m_start_here = start_here;
		return true;
	}

	// the full game run hasn't begun, and an input of this level will start it.
	bool Restart::run_can_start_here( ) const {
		const fullgame::Timer&  timer = *m_sources.m_fullgame;
		const fullgame::rule_t& start = fullgame::start_rule( timer.category( ), timer.start_choice( ) );

		const bool starts_later = start.m_kind == fullgame::rule_kind_t::entity &&
		                          std::strcmp( start.m_map, m_sources.m_state->m_map ) == 0;

		return starts_later && timer.state( ) != timer::timer_state_t::running;
	}

	void Restart::wait_for_reset( float frame_time ) {
		const game_state_t& state = *m_sources.m_state;

		// the host left the session, and the run with it.
		if( at_menu( state ) ) {
			m_reset_map = nullptr;
			return;
		}

		if( state.m_loading )
			return;

		// one who leaves meanwhile isn't waited for.
		if( m_partner_loads ) {
			m_partner_loads = partner_loads( );
			if( m_partner_loads || !send_reset( ) )
				return;
		}

		const coop_partner_t partner = this->partner( );
		if( !m_reset_wait.frame( m_sources.m_reset.m_coop_wait, partner, frame_time ) )
			return;

		m_last_reset.waited( m_reset_wait, partner );
		const char* map = m_reset_map;
		m_reset_map     = nullptr;

		// both are reset before the run began: it starts in this level, which is the one the reset was for.
		const bool both_reset = m_reset_wait.confirmed( ) && m_reset_wait.progress( ) == coop_lobby::coop_progress_t::cleared;
		if( m_start_here && both_reset && run_can_start_here( ) ) {
			m_last_reset.level_loaded( partner_now( ) );
			return;
		}

		// end a run that began on a level still loading when the key was pressed.
		m_sources.m_fullgame->reset_run( );

		if( m_reset_wait.progress( ) == coop_lobby::coop_progress_t::kept ) {
			tell( "Run didn't restart. Progress still shows completed maps. Reset progress and try again" );
			return;
		}

		if( m_reset_wait.progress( ) == coop_lobby::coop_progress_t::unknown )
			tell( "Couldn't confirm your progress reset. Check it before submitting a run" );
		else if( partner != coop_partner_t::none && partner != coop_partner_t::splitscreen && !m_reset_wait.confirmed( ) )
			tell( "Couldn't confirm your partner's reset. Ask them to check their progress" );

		start_run( map );
	}

	coop_partner_t Restart::partner( ) const {
		const reset_actions_t& actions = m_sources.m_reset;
		return actions.m_partner ? actions.m_partner( actions.m_context ) : coop_partner_t::none;
	}

	std::uint64_t Restart::partner_now( ) const {
		const reset_actions_t& actions = m_sources.m_reset;
		return actions.m_partner_id ? actions.m_partner_id( actions.m_context ) : no_partner;
	}

	// -- auto-restart --

	// an attempt starts: the comparison is read once, here.
	void Restart::on_start( const cm_timer_start_event_t& ) {
		arm( );
	}

	void Restart::arm( ) {
		// the timer's listener ran first and loaded the PB.
		const timer::Timer& timer = *m_sources.m_timer;
		m_seen_splits             = 0;
		m_armed                   = false;

		if( timer.state( ) != timer::timer_state_t::running || timer.pb_ticks( ) == no_time )
			return;

		if( m_sources.m_taken_over && m_sources.m_taken_over( m_sources.m_taken_over_context ) )
			return;

		m_margin   = margin_ticks( m_sources.m_config->decimal( m_margin_setting ), timer.interval_per_tick( ) );
		m_deadline = timer.pb_ticks( ) + m_margin;
		m_armed    = true;
	}

	// off and not waiting for anything: three branches. on: one comparison a
	// frame, plus the new split when one came.
	void Restart::on_frame( const frame_event_t& event ) {
		if( m_asking && !m_asked )
			ask_for_run( );

		if( m_reset_map )
			wait_for_reset( event.m_frame_time );

		if( !m_auto.load( std::memory_order_relaxed ) || !m_armed )
			return;

		const timer::Timer& timer = *m_sources.m_timer;
		if( timer.state( ) != timer::timer_state_t::running ) {
			m_armed = false;
			return;
		}

		// past the PB's time, or at a new split too late?
		bool behind = timer.ticks( ) > m_deadline;
		if( !behind && timer.split_count( ) != m_seen_splits ) {
			behind        = behind_pace( timer.ticks( ), timer.pb_ticks( ), timer.splits( ), timer.split_count( ), m_margin );
			m_seen_splits = timer.split_count( );
		}

		if( !behind )
			return;

		// at most once per attempt; the next start arms it again. only ever
		// the chamber, never a fullgame reset.
		m_armed                 = false;
		const reset_plan_t plan = plan_reset( *m_sources.m_state, nullptr, nullptr );
		if( plan.m_kind == reset_kind_t::chamber && ( restart_quickly( ) || restart_chamber( plan.m_target ) ) )
			++m_auto_restarts;
	}
}
