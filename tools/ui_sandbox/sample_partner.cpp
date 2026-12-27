#include "sample_partner.h"

#include "callback.h"
#include "partner_segments.h"
#include "sandbox_common.h"

namespace p2sr::sandbox {
	namespace {
		// the run whose demos couldn't be downloaded in the stage "missing".
		constexpr const char* missing_run{ "zxq2k9km" };
	}

	SamplePartner::SamplePartner( Ui& ui ) : m_ui( ui ), m_sets( partner_sets::amc_sources( ) ) {
	}

	bool SamplePartner::start( const std::string& stage ) {
		m_stage = stage;

		partner_screen::PartnerScreen::sources_t sources{ };
		sources.m_ui     = &m_ui;
		sources.m_events = &m_events;

		partner_screen::actions_t& actions = sources.m_actions;
		actions.m_context                  = this;
		actions.m_state                    = member_callback< &SamplePartner::state >;
		actions.m_level                    = member_callback< &SamplePartner::level >;
		actions.m_download                 = member_callback< &SamplePartner::download >;
		actions.m_cancel                   = member_callback< &SamplePartner::cancel >;
		actions.m_blocked                  = member_callback< &SamplePartner::blocked >;
		actions.m_start                    = member_callback< &SamplePartner::start_run >;
		actions.m_robot                    = member_callback< &SamplePartner::robot >;
		actions.m_set_robot                = member_callback< &SamplePartner::set_robot >;

		if( !m_screen.install( sources ) )
			return false;

		// Team Building.
		m_screen.set_badge( sample_badge( "practice", run_mode_t::practice ) );
		const bool opened = m_screen.open( );
		m_screen.select_course( 1 );

		return opened;
	}

	partner_sets::state_t SamplePartner::state( ) const {
		partner_sets::state_t state{ };
		state.m_phase  = m_stage == "downloading" ? partner_sets::phase_t::downloading : partner_sets::phase_t::idle;
		state.m_levels = m_sets.m_segments.size( );

		// what is left.
		for( const auto& download : m_sets.m_downloads ) {
			if( m_stage == "ready" || ( m_stage == "missing" && download.m_run.m_id != missing_run ) )
				continue;

			++state.m_runs;
			state.m_bytes += download.m_bytes;
		}

		// the second run at two fifths.
		if( m_stage == "downloading" ) {
			state.m_finished = 1;
			state.m_received = 40;
			state.m_total    = 100;
		}

		return state;
	}

	partner_sets::level_t SamplePartner::level( const char* map, std::int32_t visit ) const {
		partner_sets::level_t level{ };

		for( const auto& segment : m_sets.m_segments ) {
			if( segment.m_map == map && segment.m_visit == visit )
				level.m_segment = &segment;
		}

		if( !level.m_segment )
			return level;

		for( const auto& download : m_sets.m_downloads ) {
			if( download.m_run.m_id == level.m_segment->m_run_id )
				level.m_run = &download.m_run;
		}

		// the first run came in, or all of them but one.
		const bool first   = level.m_segment->m_run_id == m_sets.m_downloads.front( ).m_run.m_id;
		const bool missing = m_stage == "missing" && level.m_segment->m_run_id == missing_run;

		level.m_downloaded = m_stage == "downloading" ? first : m_stage != "needed" && !missing;
		level.m_problem    = missing ? "Google Drive didn't answer" : nullptr;

		return level;
	}

	bool SamplePartner::download( ) {
		m_stage = "downloading";
		return true;
	}

	void SamplePartner::cancel( ) {
		m_stage = "needed";
	}

	const char* SamplePartner::blocked( const partner_session::start_point_t& ) const {
		return m_stage == "ready" ? nullptr : "The run's demos aren't all downloaded yet";
	}

	const char* SamplePartner::start_run( robot_t robot, const partner_session::start_point_t& from ) {
		say( m_ui,
		     robot == robot_t::blue ? "The game would start %s with an orange partner now"
		                            : "The game would start %s with a blue partner now",
		     from.m_name );

		return nullptr;
	}

	robot_t SamplePartner::robot( ) const {
		return m_robot;
	}

	void SamplePartner::set_robot( robot_t robot ) {
		m_robot = robot;
	}
}
