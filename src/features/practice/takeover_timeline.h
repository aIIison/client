#pragma once

#include "number_row.h"
#include "takeover/run_timeline.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>

// the run a takeover plays, as the Practice screen's timeline shows it (ui/elements/timeline_element.h): its speed
// over its time, what happens in it, and where the player takes over. it binds itself into the screen's data model.
namespace p2sr::practice {
	class TakeoverTimeline {
	public:
		// the point's row in the document's events, which the screen passes on.
		static constexpr std::int32_t row_id{ 2 };

		TakeoverTimeline( );

		bool bind( model_binder_t& bind );

		// the run, where the player takes over, and how long they watch it before that; all in ticks.
		void show( const takeover::run_timeline_t& timeline, std::int32_t point, std::int32_t lead_in );

		// there is none to show: its number goes, and the rest stays as it is while it fades out.
		void clear( ) noexcept;

		// -- other points, in ticks --

		std::int32_t at( float place ) const noexcept;
		std::int32_t stepped( double steps ) const noexcept;
		std::int32_t typed( const char* text ) const;

		// the next thing that happens in the run, forward or back, and before the first its start.
		std::int32_t jumped( std::int32_t direction ) const noexcept;

		const card_row_t& row( ) const noexcept {
			return m_row;
		}

		const char* since( ) const noexcept {
			return m_since;
		}

	private:
		// a time under the curve, and how far along it is, in percent.
		struct axis_time_t {
			char  m_label[ 16 ];
			float m_along;
		};

		static const ui_field_t axis_fields[ 2 ];

		void  build_curve( );
		void  build_axis( );
		void  build_since( );
		void  build_jumps( );
		float place_of( std::int32_t ticks ) const noexcept;

		// the run shown, and the point in it.
		const takeover::run_timeline_t* m_timeline{ };
		std::int32_t                    m_point{ };

		// -- bound values --

		card_row_t m_row{ };
		char       m_curve[ takeover::max_curve + 1 ]{ };
		char       m_marks[ 512 ]{ };
		float      m_place{ };
		float      m_watched_from{ };
		float      m_watched_to{ };
		bool       m_picks_later{ };  // the point is the moment they press the key at

		// next to the point: when that is, and how fast the runner is.
		char         m_since[ 128 ]{ };
		std::int32_t m_speed{ };

		// how much of the run is skipped, watched and played.
		char m_skipped[ 16 ]{ };
		char m_watched[ 16 ]{ };
		char m_played[ 16 ]{ };

		// what Page Up and Page Down go to; empty for nothing.
		char m_before[ 128 ]{ };
		char m_after[ 128 ]{ };
		bool m_has_before{ };
		bool m_has_after{ };

		axis_time_t m_axis[ 8 ]{ };
		std::size_t m_axis_count{ };
	};
}
