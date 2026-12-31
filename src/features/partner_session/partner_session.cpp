#include "partner_session.h"

#include "cm_maps.h"
#include "game_maps.h"
#include "callback.h"
#include "console.h"
#include "partner_sets/partner_sets.h"
#include "recorded_partner/test_drive.h"
#include "report.h"

#include <cstdio>
#include <cstring>

namespace p2sr::partner_session {
	namespace {
		// Art Therapy isn't part of the run.
		constexpr std::uint8_t last_course{ 5 };

		const char* course_name( std::uint8_t course ) noexcept {
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode == cm_mode_t::coop && chapter.m_number == course )
					return chapter.m_name;
			}

			return nullptr;
		}

		std::vector< start_point_t > list_start_points( ) {
			std::vector< start_point_t > points;

			const transition_map_t* const first = find_transition_map( "mp_coop_start" );
			if( first )
				points.push_back( { first->m_file, first->m_name, 0, nullptr, false } );

			std::uint8_t course{ };
			for( const cm_map_t& map : cm_maps ) {
				if( map.m_mode != cm_mode_t::coop || map.m_chapter > last_course )
					continue;

				const bool first_level = map.m_chapter != course;
				points.push_back( { map.m_file, map.m_name, map.m_chapter, course_name( map.m_chapter ), first_level } );
				course = map.m_chapter;
			}

			return points;
		}
	}

	const std::vector< start_point_t >& start_points( ) {
		static const std::vector< start_point_t > points = list_start_points( );
		return points;
	}

	const start_point_t* find_start_point( const char* map ) noexcept {
		if( !map )
			return nullptr;

		for( const start_point_t& point : start_points( ) ) {
			if( std::strcmp( point.m_map, map ) == 0 )
				return &point;
		}

		return nullptr;
	}

	std::string goes_on_text( const start_point_t& from ) {
		if( from.m_course == 0 )
			return "Goes through the hub and all five courses, to the end of the run.";

		return std::string{ "Goes on to the end of " } + from.m_course_name + ".";
	}

	namespace {
		// the lines GLaDOS has said, which the coop progress reset clears before a run. the hub's reveals are among them.
		constexpr const char* reveals_said{ "glados_spoken_flags2" };

		constexpr const char* not_started{ "The game couldn't start the level" };
	}

	// -- set up --

	PartnerSession::PartnerSession( ) : SelfAdding{ "partner_session", stage_t::run } {
		// without the partner there is nobody to play it with. the partner and a driven player hear each event first.
		needs< recorded_partner::RecordedPartner >( );
		after< recorded_partner::TestDrive >( );

		// they are asked until the session is gone.
		after< partner_sets::PartnerSets >( );
	}

	PartnerSession::~PartnerSession( ) {
		remove( );
	}

	bool PartnerSession::install( const sources_t& sources ) {
		remove( );

		if( !sources.m_events || !sources.m_sets || !sources.m_partner )
			return false;

		if( !sources.m_leave_lobby || !sources.m_partner_on || !sources.m_practise || !sources.m_start_map )
			return false;

		if( !sources.m_set_finished || !sources.m_set_global || !sources.m_changed )
			return false;

		if( !sources.m_match_session || !sources.m_marks_unsaved || !sources.m_leave_map || !sources.m_notice )
			return false;

		m_sources = sources;

		Events&    events = *sources.m_events;
		const bool added =
		    events.add_listener< map_loaded_event_t >( member_callback< &PartnerSession::on_map_loaded >, this ) &&
		    events.add_listener< level_start_event_t >( member_callback< &PartnerSession::on_level_start >, this ) &&
		    events.add_listener< frame_event_t >( member_callback< &PartnerSession::on_frame >, this );

		if( !added )
			remove( );

		return added;
	}

	void PartnerSession::remove( ) {
		stop( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_level_stays = false;
		m_leaving     = false;
		m_sources     = { };
	}

	// -- a session --

	const char* PartnerSession::missing( const start_point_t& from ) const {
		const partner_sets::PartnerSets& sets  = *m_sources.m_sets;
		const partner_sets::phase_t      phase = sets.state( ).m_phase;

		if( phase == partner_sets::phase_t::checking )
			return "The run's demos are still being checked. Try again in a moment";

		if( !m_sources.m_partner->installed( ) || !m_sources.m_partner_on( m_sources.m_context ) )
			return "The recorded partner is turned off in the settings";

		// every level it can come to by itself.
		RunPlan plan;
		plan.start( from );
		plan.loaded( from.m_map );

		for( run_level_t level = plan.level( ); level.m_map; level = plan.next( ) ) {
			if( !sets.level( level.m_map, level.m_visit ).m_downloaded )
				return "The run's demos aren't all downloaded yet";

			// it is in this one now.
			if( level.m_map != plan.level( ).m_map || level.m_visit != plan.level( ).m_visit )
				plan.loaded( level.m_map );
		}

		return nullptr;
	}

	const char* PartnerSession::blocked( const start_point_t& from ) const {
		const start_point_t* const point = find_start_point( from.m_map );

		if( !m_sources.m_partner )
			return "The recorded partner couldn't start with the client";

		return point ? missing( *point ) : "A full run can't start there";
	}

	const char* PartnerSession::start( robot_t robot, const start_point_t& from ) {
		if( const char* const why = blocked( from ) )
			return why;

		const start_point_t* const point = find_start_point( from.m_map );
		if( !point || robot == robot_t::none )
			return "A full run can't start there";

		if( !m_sources.m_marks_unsaved( m_sources.m_context ) )
			return "The game's level starts can't be watched, so your coop progress wouldn't be safe";

		if( !m_sources.m_practise( m_sources.m_context ) )
			return "The coop host picks Run or Practice mode, so leave their game first";

		if( const char* const why = m_sources.m_leave_lobby( m_sources.m_context ) )
			return why;

		// the session that goes takes the level as it loads.
		if( m_active && robot == m_robot )
			return m_sources.m_start_map( m_sources.m_context, point->m_map ) ? nullptr : not_started;

		stop( );

		if( !m_sources.m_partner->begin_full_run( robot == robot_t::blue ? robot_t::orange : robot_t::blue ) )
			return "The recorded partner is turned off in the settings";

		m_active       = true;
		m_level_stays  = true;
		m_leaving      = false;
		m_story_starts = true;
		m_robot        = robot;
		m_plan.start( *point );
		m_sources.m_changed( m_sources.m_context, true );
		m_sources.m_sets->read_ahead( point->m_map );

		if( !m_sources.m_start_map( m_sources.m_context, point->m_map ) ) {
			stop( );
			return not_started;
		}

		console_print( "[p2sr] partner_session: a full run from %s, the player is %s\n", point->m_map,
		               robot == robot_t::blue ? "blue" : "orange" );

		return nullptr;
	}

	void PartnerSession::stop( ) {
		if( !m_active )
			return;

		// a chamber's session can have taken the partner over.
		if( m_sources.m_partner->full_run( ) )
			m_sources.m_partner->stop( );

		finish( );
	}

	void PartnerSession::finish( ) {
		console_print( "[p2sr] partner_session: the full run is over\n" );

		m_active       = false;
		m_waits        = false;
		m_loaded       = false;
		m_story_starts = false;
		m_hub_told     = false;
		m_level_tick   = -1;
		m_plan         = { };

		m_sources.m_set_finished( m_sources.m_context, -1 );
		m_sources.m_changed( m_sources.m_context, false );
		m_sources.m_sets->forget( );
	}

	bool PartnerSession::active( ) const noexcept {
		return m_active;
	}

	// -- a match session --

	bool PartnerSession::leave_level( ) {
		stop( );
		m_leaving = true;

		return m_sources.m_leave_map && m_sources.m_leave_map( m_sources.m_context );
	}

	bool PartnerSession::make_way( const game_state_t& state ) {
		if( !holds_level( ) )
			return true;

		// the menu, or a game that isn't in split screen: nothing of the session is left.
		const bool left = !state.m_loading && ( !state.m_map[ 0 ] || !state.m_splitscreen );

		if( !m_active && left ) {
			m_level_stays = false;
			m_leaving     = false;
			return true;
		}

		if( m_leaving )
			return true;

		if( !m_sources.m_match_session( m_sources.m_context ) )
			return false;

		// one from the game's own invite, which nobody can hold back.
		leave_level( );
		m_sources.m_notice( m_sources.m_context, "A coop session opened, so the full run with your partner ended" );

		return true;
	}

	// -- a level's run --

	void PartnerSession::ask( ) {
		const run_level_t           level = m_plan.level( );
		const partner_sets::level_t known = m_sources.m_sets->level( level.m_map, level.m_visit );

		m_waits = true;
		m_sources.m_partner->expect_level( level.m_map );

		if( !known.m_downloaded ) {
			go_without( "This level's demos aren't downloaded, so there is no recorded partner in it" );
			read_next( );
			return;
		}

		if( known.m_ready && take( ) )
			return;

		m_sources.m_sets->read_ahead( level.m_map, level.m_visit );
	}

	bool PartnerSession::take( ) {
		const run_level_t               level = m_plan.level( );
		recorded_partner::replay_demo_t blue;
		recorded_partner::replay_demo_t orange;

		if( !m_sources.m_sets->take( level.m_map, level.m_visit, blue, orange ) )
			return false;

		const bool own_blue = m_robot == robot_t::blue;

		if( !m_sources.m_partner->play( own_blue ? orange : blue ) ) {
			go_without( "This level's demo has nothing to play, so there is no recorded partner in it" );
			read_next( );
			return true;
		}

		m_waits = false;
		console_detail( "[p2sr] partner_session: %s, visit %d, has its partner\n", level.m_map, level.m_visit );

		if( m_drives && m_sources.m_drive )
			m_sources.m_drive( m_sources.m_context, own_blue ? 0 : 1, own_blue ? blue : orange, m_level_tick );

		read_next( );

		return true;
	}

	// a slow read goes on, so a restart finds it done.
	void PartnerSession::go_without( const char* why ) {
		m_waits = false;
		m_sources.m_partner->play_without( why );
	}

	void PartnerSession::read_next( ) {
		const run_level_t next = m_plan.next( );

		if( next.m_map )
			m_sources.m_sets->read_ahead( next.m_map, next.m_visit );
	}

	// -- the events --

	void PartnerSession::on_map_loaded( const map_loaded_event_t& event ) {
		if( !m_active )
			return;

		if( !m_sources.m_partner->full_run( ) ) {
			finish( );
			return;
		}

		const loaded_t loaded = m_plan.loaded( event.m_map );

		if( loaded == loaded_t::over ) {
			console_print( "[p2sr] partner_session: %s isn't a level of this run\n", event.m_map );
			stop( );
			return;
		}

		m_loaded     = true;
		m_hub_told   = false;
		m_level_tick = -1;
		begin_story( );

		// before the hub's run starts, which is when it reads them.
		if( m_plan.level( ).hub( ) ) {
			const std::int32_t finished = m_plan.finished_courses( );
			const bool         set      = m_sources.m_set_finished( m_sources.m_context, finished );

			console_print( "[p2sr] partner_session: hub visit %d, %d courses finished%s\n", m_plan.level( ).m_visit,
			               finished, set ? "" : ": the game refused them, so it opens as in Solo Co-op" );
		}

		// a restart plays the same run again.
		if( loaded == loaded_t::again && m_sources.m_partner->run_ready( ) )
			return;

		ask( );
	}

	void PartnerSession::on_level_start( const level_start_event_t& event ) {
		if( !m_active )
			return;

		m_level_tick = event.m_tick;
		begin_story( );

		// an instant restart loads no map: a level that went without its partner tries again.
		const bool restarted = !m_loaded;
		m_loaded             = false;

		if( restarted && !m_waits && m_plan.level( ).m_map && !m_sources.m_partner->run_ready( ) )
			ask( );
	}

	void PartnerSession::on_frame( const frame_event_t& event ) {
		if( event.m_state && make_way( *event.m_state ) )
			return;

		if( !m_active )
			return;

		// the menu, run mode or another session ended the partner's.
		if( !m_sources.m_partner->full_run( ) ) {
			finish( );
			return;
		}

		tell_hub_restart( );

		if( !m_waits || !event.m_state )
			return;

		const run_level_t           level = m_plan.level( );
		const partner_sets::level_t known = m_sources.m_sets->level( level.m_map, level.m_visit );

		if( known.m_ready && take( ) )
			return;

		if( known.m_problem ) {
			go_without( "This level's demos couldn't be read, so there is no recorded partner in it" );
			return;
		}

		if( m_level_tick >= 0 && event.m_state->m_tick - m_level_tick > longest_wait )
			go_without( "This level's demos weren't read in time, so there is no recorded partner in it" );
	}

	// the recorded players skip Course 5's reveal with a restart. without it their run is over and the robot only stands.
	void PartnerSession::tell_hub_restart( ) {
		if( m_hub_told || m_plan.level( ).m_visit != last_visit || !m_sources.m_partner->run_ended( ) )
			return;

		m_hub_told = true;
		m_sources.m_notice( m_sources.m_context, "The run restarts the hub here: use Restart level to go on" );
	}

	// once, in the session's first level: a level change keeps the game's global states, also from before it.
	void PartnerSession::begin_story( ) {
		if( !m_story_starts )
			return;

		if( m_sources.m_set_global( m_sources.m_context, reveals_said, 0 ) ) {
			m_story_starts = false;
			console_detail( "[p2sr] partner_session: %s cleared\n", reveals_said );
			return;
		}

		// the level's start is the last chance.
		if( m_level_tick < 0 )
			return;

		m_story_starts = false;
		console_print( "[p2sr] partner_session: %s couldn't be cleared, so the hub may leave out a reveal\n",
		               reveals_said );
	}

	std::string PartnerSession::status( ) const {
		if( !m_active )
			return "full run with a partner: none";

		const run_level_t level = m_plan.level( );
		const run_level_t next  = m_plan.next( );
		const char*       state = m_waits ? "being read" : "none";

		if( m_sources.m_partner->run_ready( ) )
			state = m_sources.m_partner->level_over( ) ? "let go" : "in play";

		char line[ 256 ];
		std::snprintf( line, sizeof( line ),
		               "full run with a partner: %s, visit %d, partner %s, next %s, visit %d",
		               level.m_map ? level.m_map : "starting", level.m_visit, state, next.m_map ? next.m_map : "none",
		               next.m_visit );

		return line;
	}

	void PartnerSession::report( Report& report ) const {
		report.state( "partner_session", m_active ? "on" : "off" );
		report.value( "robot", robot_name( m_robot ) );
		report.value( "map", m_active ? m_plan.level( ).m_map : nullptr );
		report.value( "waits", m_waits );
		report.value( "ends_here", m_active && !m_plan.next( ).m_map );
	}
}
