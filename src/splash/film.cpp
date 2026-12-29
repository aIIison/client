#include "film.h"

#include <algorithm>
#include <cmath>

namespace p2sr::splash {
	namespace {
		// a picture this little before its time, in pictures, is still the one from before.
		constexpr double early = 0.1;
	}

	step_t Order::next( progress_t progress ) {
		if( stretch_over( ) )
			go_on( progress );

		step_t step{ };
		step.m_part         = m_part;
		step.m_picture      = m_picture;
		step.m_pictures     = pictures( );
		step.m_film_picture = first_picture( ) + m_picture;
		step.m_number       = m_number;
		step.m_again        = m_again;

		++m_picture;
		++m_number;

		return step;
	}

	bool Order::open( progress_t progress ) const noexcept {
		if( !stretch_over( ) )
			return false;

		return m_part == part_t::fall ? progress == progress_t::loading : progress != progress_t::ready;
	}

	bool Order::stretch_over( ) const noexcept {
		return m_part != part_t::hit && m_picture == pictures( );
	}

	// a stretch has ended: which one comes now?
	void Order::go_on( progress_t progress ) noexcept {
		m_picture = 0;

		if( m_part != part_t::fall ) {
			m_part = progress == progress_t::ready ? part_t::hit : part_t::swing;
			return;
		}

		// a round's end is where the opening ended.
		const std::size_t ended = m_fall;
		m_fall                  = ended + 1 == falls ? first_waiting_fall : ended + 1;
		m_again                 = m_again || m_fall < ended;

		if( progress != progress_t::loading ) {
			m_part   = part_t::gather;
			m_ending = endings_after[ ended ];
		}
	}

	std::int32_t Order::pictures( ) const noexcept {
		switch( m_part ) {
		case part_t::gather:
			return gather_pictures;
		case part_t::hit:
			return hit_pictures;
		case part_t::swing:
			return swing_pictures;
		default:
			return fall_pictures[ m_fall ];
		}
	}

	// where the stretch starts in the film's file.
	std::int32_t Order::first_picture( ) const noexcept {
		const std::int32_t ending = whole_fall + m_ending * ending_pictures;

		switch( m_part ) {
		case part_t::gather:
			return ending;
		case part_t::hit:
			return ending + gather_pictures;
		case part_t::swing:
			return ending + gather_pictures + hit_pictures;
		default:
			break;
		}

		std::int32_t first = 0;
		for( std::size_t fall = 0; fall < m_fall; ++fall )
			first += fall_pictures[ fall ];

		return first;
	}

	std::int32_t Order::through( ) const {
		if( m_part == part_t::hit )
			return m_number - m_picture + through_picture;

		// play the rest of it in thought.
		Order  ahead = *this;
		step_t step  = ahead.next( progress_t::ready );
		while( step.m_part != part_t::hit )
			step = ahead.next( progress_t::ready );

		return step.m_number + through_picture;
	}

	float left_of( const step_t& step ) noexcept {
		if( step.m_part != part_t::hit )
			return 1.0f;

		return std::min( 1.0f, static_cast< float >( hit_pictures - step.m_picture ) / fading_pictures );
	}

	piece_t sound_of( const step_t& first ) noexcept {
		const std::int32_t picture = first.m_film_picture + ( first.m_again ? film_pictures : 0 );
		return { picture * picture_samples, first.m_pictures * picture_samples };
	}

	piece_t last_sound( std::int32_t samples ) noexcept {
		constexpr std::int32_t start = 2 * film_pictures * picture_samples;
		return { start, std::max( 0, samples - start ) };
	}

	std::int32_t picture_to_show( std::int32_t shown, double due ) noexcept {
		constexpr double late = 1.9;

		const double behind = due - shown;
		if( behind <= early )
			return shown;

		if( behind < late )
			return shown + 1;

		return shown + static_cast< std::int32_t >( std::floor( behind + early ) );
	}

	double next_picture_due( std::int32_t shown ) noexcept {
		return shown + early;
	}
}
