#include "film.h"
#include "loading/startup_film.h"
#include "tests.h"
#include "user_data.h"

#include <cstdint>

namespace p2sr::tests {
	namespace {
		using splash::film_pictures;
		using splash::part_t;
		using splash::picture_samples;
		using splash::progress_t;
		using splash::step_t;

		// how a whole film went whose menu is nearly ready, and ready, from these pictures on.
		struct film_t {
			std::int32_t m_pictures{ };  // that played
			std::int32_t m_through{ };   // when the player is through the portal, as asked once it was ready
			std::int32_t m_ending{ };    // where its ending starts in the file
			std::int32_t m_swings{ };
			bool         m_seamless{ true };  // every jump goes to where it may
			step_t       m_last{ };
		};

		film_t play( std::int32_t nearly_at, std::int32_t ready_at ) {
			splash::Order order;
			film_t        film{ };

			while( !order.ended( ) ) {
				progress_t progress = progress_t::loading;
				if( film.m_pictures >= nearly_at )
					progress = progress_t::nearly;

				if( film.m_pictures >= ready_at )
					progress = progress_t::ready;

				if( film.m_pictures == ready_at )
					film.m_through = order.through( );

				const step_t step  = order.next( progress );
				const step_t last  = film.m_last;
				const bool   jumps = film.m_pictures > 0 && step.m_film_picture != last.m_film_picture + 1;

				film.m_seamless = film.m_seamless && step.m_number == film.m_pictures &&
				                  ( !jumps || ( step.m_picture == 0 && last.m_picture == last.m_pictures - 1 ) );

				if( step.m_picture == 0 && step.m_part == part_t::gather )
					film.m_ending = step.m_film_picture;

				if( step.m_picture == 0 && step.m_part == part_t::swing )
					++film.m_swings;

				film.m_last = step;
				++film.m_pictures;
			}

			return film;
		}

		// it leaves at the first way out once the menu is nearly ready.
		bool test_film_order( ) {
			const film_t fast  = play( 0, 0 );
			const film_t map   = play( 200, 250 );
			const film_t slow  = play( 241, 300 );
			const film_t round = play( 530, 530 );
			const film_t long_ = play( 1100, 1100 );

			const bool lengths = fast.m_pictures == 120 + 222 && map.m_pictures == 210 + 222 &&
			                     slow.m_pictures == 340 + 222 && round.m_pictures == 540 + 222 &&
			                     long_.m_pictures == 1140 + 222;

			// both ends of a round are left the same way, whether it is the first or a later one.
			const bool endings = fast.m_ending == 540 && map.m_ending == 540 + 2 * 282 && slow.m_ending == 540 + 4 * 282 &&
			                     round.m_ending == 540 + 3 * 282 && long_.m_ending == 540 + 3 * 282;

			bool right = lengths && endings && !fast.m_last.m_again && !slow.m_last.m_again && long_.m_last.m_again;
			for( const film_t& film : { fast, map, slow, round, long_ } )
				right = right && film.m_seamless && film.m_swings == 0 &&
				        film.m_through == film.m_pictures - 222 + 190;

			return right;
		}

		// it hangs in the air before the hit until it really is ready.
		bool test_film_swing( ) {
			const film_t late  = play( 0, 193 );
			const film_t later = play( 0, 1000 );

			return late.m_swings == 1 && late.m_seamless && late.m_through == 120 + 72 + 60 + 118 &&
			       late.m_pictures == 120 + 222 + 60 && later.m_swings == 14 && later.m_seamless;
		}

		// it only waits where it can go on in two ways, and as long as it can.
		bool test_film_way_out( ) {
			splash::Order order;
			bool          shut = !order.open( progress_t::loading );
			for( std::int32_t picture = 0; picture < 120; ++picture ) {
				shut = shut && !order.open( progress_t::loading );
				order.next( progress_t::loading );
			}

			const bool leaves = order.open( progress_t::loading ) && !order.open( progress_t::nearly );
			for( std::int32_t picture = 0; picture < 72; ++picture )
				order.next( progress_t::nearly );

			return shut && leaves && order.open( progress_t::nearly ) && !order.open( progress_t::ready );
		}

		// the sound lies as the pictures do, twice, and what rings on comes last.
		bool test_film_sound( ) {
			const step_t gather{ part_t::gather, 0, 72, 540, 120 };
			const step_t again{ part_t::fall, 0, 100, 240, 840, true };

			const splash::piece_t first = splash::sound_of( gather );
			const splash::piece_t round = splash::sound_of( again );
			const splash::piece_t rings = splash::last_sound( ( 2 * film_pictures + 126 ) * picture_samples );

			return first.m_start == 540 * 800 && first.m_length == 72 * 800 &&
			       round.m_start == ( film_pictures + 240 ) * 800 && round.m_length == 100 * 800 &&
			       rings.m_start == 2 * film_pictures * 800 && rings.m_length == 126 * 800 &&
			       splash::last_sound( 1000 ).m_length == 0;
		}

		// it is whole until the logo stands in the corner, and goes softly.
		bool test_film_end( ) {
			const float fall    = splash::left_of( { part_t::fall, 119, 120 } );
			const float through = splash::left_of( { part_t::hit, splash::through_picture, 150 } );
			const float half    = splash::left_of( { part_t::hit, 144, 150 } );
			const float last    = splash::left_of( { part_t::hit, 149, 150 } );

			return fall == 1.0f && through == 1.0f && half == 0.5f && last > 0.0f && last < 0.1f;
		}

		// one step at a time on a 60 Hz screen, however its refreshes jitter. what is late is skipped.
		bool test_film_clock( ) {
			std::int32_t shown = 0;
			bool         steps = true;
			for( std::int32_t refresh = 1; refresh <= 600; ++refresh ) {
				const double jitter = refresh % 2 == 0 ? 0.3 : -0.3;
				const auto   next   = splash::picture_to_show( shown, refresh + 0.5 + jitter );
				steps               = steps && next == shown + 1;
				shown               = next;
			}

			// a 144 Hz screen shows a picture two or three times.
			const bool again = splash::picture_to_show( 10, 10.05 ) == 10 && splash::picture_to_show( 10, 10.42 ) == 11;
			const bool late  = splash::picture_to_show( 10, 15.2 ) == 15;

			return steps && again && late;
		}

		bool test_film_volume( ) {
			return startup_film::read_volume( "" ) == 70 &&
			       startup_film::read_volume( "version = 1\n\nstartup_film_volume = 15\n" ) == 15 &&
			       startup_film::read_volume( "version = 1\n\nstartup_film_volume = 900\n" ) == 100;
		}

		// a player always has it, a test run only when it asks.
		bool test_film_plays( ) {
			os::set_environment_variable( startup_film::test_variable, "" );
			const bool unasked = startup_film::plays( false ) && !startup_film::plays( true );

			os::set_environment_variable( startup_film::test_variable, "1" );
			const bool asked = startup_film::plays( false ) && startup_film::plays( true );

			os::set_environment_variable( startup_film::test_variable, "" );
			return unasked && asked;
		}

		constexpr test_t tests[]{
		    { "startup film order", test_film_order },
		    { "startup film swing", test_film_swing },
		    { "startup film way out", test_film_way_out },
		    { "startup film sound", test_film_sound },
		    { "startup film end", test_film_end },
		    { "startup film clock", test_film_clock },
		    { "startup film volume", test_film_volume },
		    { "startup film plays", test_film_plays },
		};
	}

	test_table_t startup_film_tests( ) noexcept {
		return make_table( tests );
	}
}
