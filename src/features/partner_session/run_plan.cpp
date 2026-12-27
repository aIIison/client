#include "run_plan.h"

#include "partner_session.h"

#include <cstring>

namespace p2sr::partner_session {
	namespace {
		const start_point_t* find_point( const char* map ) noexcept {
			for( const start_point_t& point : start_points( ) ) {
				if( std::strcmp( point.m_map, map ) == 0 )
					return &point;
			}

			return nullptr;
		}

		run_level_t first_level( std::int32_t course ) noexcept {
			for( const start_point_t& point : start_points( ) ) {
				if( point.m_first && point.m_course == course )
					return { point.m_map, 0 };
			}

			return { };
		}

		// the level after this one in its course; null after its last.
		const start_point_t* next_in_course( const start_point_t* point ) noexcept {
			const start_point_t* const after = point + 1;
			const start_point_t* const end   = start_points( ).data( ) + start_points( ).size( );

			return after < end && after->m_course == point->m_course ? after : nullptr;
		}
	}

	void RunPlan::start( const start_point_t& from ) noexcept {
		m_level  = { };
		m_course = from.m_course;
		m_whole  = from.m_course == 0;
	}

	loaded_t RunPlan::loaded( const char* map ) noexcept {
		if( !map )
			return loaded_t::over;

		if( std::strcmp( map, hub_map ) == 0 )
			return hub_loaded( );

		const start_point_t* const point = find_point( map );
		if( !point )
			return loaded_t::over;

		const bool again = m_level.m_map && std::strcmp( m_level.m_map, map ) == 0;

		m_level  = { point->m_map, 0 };
		m_course = point->m_course;
		m_whole  = m_whole || m_course == 0;

		return again ? loaded_t::again : loaded_t::another;
	}

	// it opens the course after the one played last.
	loaded_t RunPlan::hub_loaded( ) noexcept {
		if( !m_whole )
			return loaded_t::over;

		if( !m_level.hub( ) ) {
			if( m_course >= last_visit )
				return loaded_t::over;

			m_level = { hub_map, m_course + 1 };
			return loaded_t::another;
		}

		// only the run's own reload has a segment of its own.
		if( m_level.m_visit != last_visit )
			return loaded_t::again;

		m_level.m_visit = skip_visit;
		return loaded_t::another;
	}

	run_level_t RunPlan::next( ) const noexcept {
		if( m_level.m_visit == last_visit )
			return { hub_map, skip_visit };

		if( m_level.hub( ) )
			return first_level( m_course + 1 );

		const start_point_t* const point = m_level.m_map ? find_point( m_level.m_map ) : nullptr;
		if( !point )
			return { };

		if( const start_point_t* const after = next_in_course( point ) )
			return { after->m_map, 0 };

		// the hub, unless the course or the run ends here.
		if( !m_whole || m_course >= last_visit )
			return { };

		return { hub_map, m_course + 1 };
	}

	std::int32_t RunPlan::finished_courses( ) const noexcept {
		return m_course;
	}
}
