#include "takeover_timeline.h"

#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

namespace p2sr::practice {
	namespace {
		// a press of - or + moves the point a tenth of a second. Alt makes that one tick.
		constexpr step_policy_t point_steps{ fixed_steps( 6.0 ) };
		constexpr double        one_tick{ 1.0 };

		// the times under the curve are this many seconds apart, the first of these that needs few enough.
		constexpr std::int32_t axis_steps[]{ 1, 2, 5, 10, 15, 30, 60, 120, 300, 600 };
		constexpr std::int32_t most_axis_steps{ 6 };

		std::int32_t whole_ticks( double seconds ) noexcept {
			return static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) );
		}

		// "Portal trip 8.38".
		void name_and_time( const takeover::run_point_t& point, char* text, std::size_t size ) noexcept {
			char time[ 16 ];
			display::format_time( point.m_ticks, time, sizeof( time ) );
			std::snprintf( text, size, "%s %s", point.m_name, time );
		}
	}

	const ui_field_t TakeoverTimeline::axis_fields[ 2 ]{
	    { "label", ui_value_t::text, offsetof( axis_time_t, m_label ), sizeof( axis_time_t::m_label ) },
	    { "along", ui_value_t::decimal, offsetof( axis_time_t, m_along ), 0 },
	};

	TakeoverTimeline::TakeoverTimeline( ) {
		m_row.m_id = row_id;
		clear( );
	}

	bool TakeoverTimeline::bind( model_binder_t& bind ) {
		bind_card_row( bind, "takeover_points", m_row );

		// the curve and its handle.
		bind.value( "takeover_curve", m_curve );
		bind.value( "takeover_marks", m_marks );
		bind.value( "takeover_place", m_place );
		bind.value( "takeover_watched_from", m_watched_from );
		bind.value( "takeover_watched_to", m_watched_to );
		bind.list( "takeover_axis", axis_fields, m_axis, m_axis_count );

		// what they say.
		bind.value( "takeover_picks_later", m_picks_later );
		bind.value( "takeover_since", m_since );
		bind.value( "takeover_speed", m_speed );
		bind.value( "takeover_skipped", m_skipped );
		bind.value( "takeover_watched", m_watched );
		bind.value( "takeover_played", m_played );

		// and where the keys go.
		bind.value( "takeover_before", m_before );
		bind.value( "takeover_after", m_after );
		bind.value( "takeover_has_before", m_has_before );
		bind.value( "takeover_has_after", m_has_after );

		return bind.m_bound;
	}

	// -- what it shows --

	void TakeoverTimeline::show( const takeover::run_timeline_t& timeline, std::int32_t point, std::int32_t lead_in ) {
		m_timeline    = &timeline;
		m_point       = point;
		m_picks_later = point == 0;

		// the point's number, with - and + up to the run's ends.
		display::format_time( point, m_row.m_value, sizeof( m_row.m_value ) );
		m_row.m_number  = static_cast< float >( point );
		m_row.m_maximum = static_cast< float >( timeline.m_latest );

		// what comes before it is skipped but for the lead-in. without a point all of it is watched.
		const std::int32_t from = m_picks_later ? 0 : std::max( point - lead_in, 0 );
		const std::int32_t to   = m_picks_later ? timeline.m_ticks : point;
		m_place                 = place_of( point );
		m_watched_from          = place_of( from );
		m_watched_to            = place_of( to );

		// they keep their times while their line fades out.
		if( !m_picks_later ) {
			display::format_time( from, m_skipped, sizeof( m_skipped ) );
			display::format_time( to - from, m_watched, sizeof( m_watched ) );
			display::format_time( timeline.m_ticks - to, m_played, sizeof( m_played ) );
		}

		const std::size_t tick = static_cast< std::size_t >( point );
		m_speed                = tick < timeline.m_speeds.size( ) ? static_cast< std::int32_t >( std::lround( timeline.m_speeds[ tick ] ) ) : 0;

		build_curve( );
		build_axis( );
		build_since( );
		build_jumps( );
	}

	void TakeoverTimeline::clear( ) noexcept {
		m_timeline = nullptr;
		copy_text( m_row.m_value, display::missing_text );
		m_row.m_number  = 0.0f;
		m_row.m_maximum = 0.0f;
	}

	float TakeoverTimeline::place_of( std::int32_t ticks ) const noexcept {
		return m_timeline->m_ticks > 0 ? static_cast< float >( ticks ) / static_cast< float >( m_timeline->m_ticks ) : 0.0f;
	}

	void TakeoverTimeline::build_curve( ) {
		copy_text( m_curve, m_timeline->m_curve.c_str( ) );

		// "0.3316 0.7847".
		std::size_t length{ };
		m_marks[ 0 ] = '\0';

		for( const takeover::run_point_t& point : m_timeline->m_points ) {
			char* const       text  = m_marks + length;
			const std::size_t room  = sizeof( m_marks ) - length;
			const int         wrote = std::snprintf( text, room, "%.4f ", static_cast< double >( place_of( point.m_ticks ) ) );

			if( wrote < 0 || static_cast< std::size_t >( wrote ) >= room )
				break;

			length += static_cast< std::size_t >( wrote );
		}
	}

	void TakeoverTimeline::build_axis( ) {
		const std::int32_t seconds = m_timeline->m_ticks / whole_ticks( 1.0 );
		const auto         enough  = [ seconds ]( std::int32_t each ) { return seconds / each <= most_axis_steps; };
		const auto* const  found   = std::find_if( std::begin( axis_steps ), std::end( axis_steps ), enough );
		const std::int32_t step    = found != std::end( axis_steps ) ? *found : std::max( seconds / most_axis_steps, 1 );

		m_axis_count = 0;

		for( std::int32_t at = 0; at <= seconds && m_axis_count < std::size( m_axis ); at += step ) {
			axis_time_t&          each = m_axis[ m_axis_count++ ];
			display::time_parts_t parts{ };
			char                  time[ 16 ];

			// whole seconds: "5", "1:30".
			display::format_time( whole_ticks( at ), time, sizeof( time ) );
			display::split_time( time, parts );

			copy_text( each.m_label, parts.m_whole );
			each.m_along = place_of( whole_ticks( at ) ) * 100.0f;
		}
	}

	void TakeoverTimeline::build_since( ) {
		if( m_picks_later ) {
			copy_text( m_since, "The whole run plays" );
			return;
		}

		const takeover::run_point_t* const last = takeover::point_by( *m_timeline, m_point );

		if( last && last->m_ticks == m_point ) {
			copy_text( m_since, last->m_name );
			return;
		}

		char time[ 16 ];
		display::format_time( last ? m_point - last->m_ticks : m_point, time, sizeof( time ) );
		std::snprintf( m_since, sizeof( m_since ), "%s s after %s", time, last ? last->m_name : "the start" );
	}

	void TakeoverTimeline::build_jumps( ) {
		const takeover::run_point_t* const before = takeover::point_by( *m_timeline, m_point - 1 );
		const takeover::run_point_t* const after  = takeover::point_after( *m_timeline, m_point );

		// each keeps its text while it fades out.
		m_has_before = m_point > 0;
		m_has_after  = after != nullptr;

		if( before )
			name_and_time( *before, m_before, sizeof( m_before ) );
		else if( m_has_before )
			copy_text( m_before, "Whole run" );

		if( after )
			name_and_time( *after, m_after, sizeof( m_after ) );
	}

	// -- other points --

	std::int32_t TakeoverTimeline::at( float place ) const noexcept {
		if( !m_timeline )
			return 0;

		const float ticks = place * static_cast< float >( m_timeline->m_ticks );
		return std::clamp( static_cast< std::int32_t >( std::lround( ticks ) ), 0, m_timeline->m_latest );
	}

	std::int32_t TakeoverTimeline::stepped( double steps ) const noexcept {
		const double moved = step_number( m_row.m_number, steps, point_steps, 0.0, m_row.m_maximum, one_tick );
		return static_cast< std::int32_t >( std::lround( moved ) );
	}

	// "12.4", or "1:05.20" as it shows a long run's. any other text leaves the point where it is.
	std::int32_t TakeoverTimeline::typed( const char* text ) const {
		const char* const colon = std::strchr( text, ':' );
		double            minutes{ };
		double            seconds{ };

		if( colon && !parse_decimal( std::string{ text, colon }, minutes ) )
			return m_point;

		if( !parse_decimal( colon ? colon + 1 : text, seconds ) )
			return m_point;

		const double most = m_row.m_maximum / ticks_per_second;
		return whole_ticks( std::clamp( minutes * 60.0 + seconds, 0.0, most ) );
	}

	std::int32_t TakeoverTimeline::jumped( std::int32_t direction ) const noexcept {
		if( !m_timeline )
			return 0;

		if( direction > 0 ) {
			const takeover::run_point_t* const after = takeover::point_after( *m_timeline, m_point );
			return after ? after->m_ticks : m_point;
		}

		const takeover::run_point_t* const before = takeover::point_by( *m_timeline, m_point - 1 );
		return before ? before->m_ticks : 0;
	}
}
