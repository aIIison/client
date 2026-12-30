#include "caption.h"
#include "files.h"
#include "film.h"
#include "loading/startup_film.h"
#include "menu_sound.h"
#include "modpacks/vpk.h"
#include "question.h"
#include "test_support.h"
#include "tests.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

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

			// where the clock paces the pictures, waiting for the next one brings just that one.
			const double due     = splash::next_picture_due( 10 );
			const bool   waited  = splash::picture_to_show( 10, due + 0.01 ) == 11 && splash::picture_to_show( 10, due ) == 10;
			const bool   no_wait = due < 10.5;

			return steps && again && late && waited && no_wait;
		}

		// a restart's text comes softly, breathes without ever going away, and is gone before the logo stands.
		bool test_film_text( ) {
			float least = 1.0f;
			float most  = 0.0f;
			float last  = 0.0f;
			bool  soft  = true;

			for( std::int32_t number = 0; number < 600; ++number ) {
				const float shown = splash::caption_shown( { part_t::fall, number % 100, 100, 0, number } );
				soft              = soft && std::abs( shown - last ) < 0.04f;
				last              = shown;

				if( number >= 60 ) {
					least = std::min( least, shown );
					most  = std::max( most, shown );
				}
			}

			const float leaving = splash::caption_shown( { part_t::gather, 0, 72, 0, 600 } );
			const float gone    = splash::caption_shown( { part_t::gather, 24, 72, 0, 624 } );
			const float hit     = splash::caption_shown( { part_t::hit, 0, 150, 0, 672 } );

			return soft && splash::caption_shown( { part_t::fall, 0, 120 } ) == 0.0f && least > 0.4f && most < 0.9f &&
			       most > least + 0.3f && leaving > 0.4f && gone == 0.0f && hit == 0.0f;
		}

		// a text that is there from the film's 200th picture until its 500th.
		float later_text_at( std::int32_t number ) {
			return splash::caption_shown( { part_t::fall, number % 100, 100, 0, number }, { 200, 500 } );
		}

		// an update's text comes while the film plays, and goes softly when there is no update after all.
		bool test_film_text_said( ) {
			const bool comes = later_text_at( 100 ) == 0.0f && later_text_at( 215 ) == 0.0f && later_text_at( 230 ) > 0.0f;
			const bool stays = later_text_at( 300 ) > 0.4f && later_text_at( 500 ) > 0.4f;

			return comes && stays && later_text_at( 505 ) > 0.0f && later_text_at( 524 ) == 0.0f;
		}

		// it is as sharp as the window is large, with room for its shadow, and just isn't there without its font.
		bool test_film_text_picture( ) {
			const std::string fonts = fixture_path( "../src/ui/theme/fonts" );
			const image_t     small = splash::draw_caption( fonts, "Enabling\xE2\x80\xA6", 1280, 720 ).m_image;
			const image_t     large = splash::draw_caption( fonts, "Enabling\xE2\x80\xA6", 2560, 1440 ).m_image;
			const image_t     none  = splash::draw_caption( "no such folder", "Enabling", 1280, 720 ).m_image;

			std::uint8_t brightest = 0;
			for( std::size_t pixel = 0; pixel < large.m_pixels.size( ); pixel += 4 )
				brightest = std::max( brightest, large.m_pixels[ pixel ] );

			return large.m_width > small.m_width * 3 / 2 && large.m_height == small.m_height * 27 / 13 &&
			       brightest > 200 && large.m_pixels[ 3 ] == 0 && none.m_pixels.empty( );
		}

		bool test_film_volume( ) {
			return startup_film::read_volume( "", "" ) == 70 &&
			       startup_film::read_volume( "version = 1\n\nstartup_film_volume = 15\n", "" ) == 15 &&
			       startup_film::read_volume( "version = 1\n\nstartup_film_volume = 900\n", "" ) == 100;
		}

		// the program squares it: half the strength of the game's sounds is half of the film's too.
		bool test_film_master_volume( ) {
			const std::string config = "bind \"w\" \"+forward\"\nsnd_musicvolume \"0.000000\"\nvolume \".25\"\n";
			return startup_film::read_volume( "", config ) == 35 && startup_film::read_volume( "", "volume \"0\"" ) == 0 &&
			       startup_film::heard_volume( 100, 0.25f ) == 50 && startup_film::heard_volume( 70, 1.0f ) == 70 &&
			       startup_film::heard_volume( 70, 9.0f ) == 70;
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

		// a menu's sounds are as loud as in the game, and gone when they are switched off.
		bool test_film_menu_volume( ) {
			const std::string config = "volume \"0.25\"\n";
			return startup_film::read_menu_volume( "version = 1\n\naudio.menu_sounds_volume = 1\n", config ) == 50 &&
			       startup_film::read_menu_volume( "", "" ) == 89 &&
			       startup_film::read_menu_volume( "version = 1\n\naudio.menu_sounds = 0\n", "" ) == 0;
		}

		// -- the question in it --

		using splash::Question;
		using splash::question_key_t;
		using splash::question_sound_t;

		constexpr std::int32_t question_width{ 1920 };
		constexpr std::int32_t question_height{ 1080 };

		// places on the two answers, and beside them.
		constexpr std::int32_t answers_x{ 200 };
		constexpr std::int32_t for_runs_y{ 890 };
		constexpr std::int32_t instant_y{ 944 };

		Question open_question( ) {
			Question question;
			question.set_size( question_width, question_height );
			question.ask( );
			question.step( 1.0f );

			return question;
		}

		// it plays until its picture, stands still there, and goes on from it.
		bool test_question_holds( ) {
			const double start  = 100.0;
			const double before = start + 0.8;
			const double later  = start + 30.0;
			const double held   = splash::held_start( start, later );

			return splash::held_start( start, before ) == start &&
			       std::lround( ( later - held ) * splash::pictures_per_second ) == splash::question_picture;
		}

		bool test_question_mouse( ) {
			Question question = open_question( );

			// beside the answers nothing happens.
			bool right = question.point( 1500, for_runs_y ) == question_sound_t::none &&
			             question.press( 1500, 200 ) == question_sound_t::none &&
			             question.release( 1500, 200 ) == question_sound_t::none;

			// a sound for each new answer that the mouse comes to, and only for that.
			right = right && question.point( answers_x, instant_y ) == question_sound_t::focus &&
			        question.point( answers_x + 5, instant_y ) == question_sound_t::none;

			// a button let go somewhere else is no click.
			question.press( answers_x, instant_y );
			right = right && question.release( answers_x, for_runs_y ) == question_sound_t::none && question.open( );

			question.press( answers_x, instant_y );
			return right && question.release( answers_x, instant_y ) == question_sound_t::accept && question.answered( ) &&
			       question.answer( ) == os::choice_t::first;
		}

		bool test_question_keys( ) {
			// Enter starts for runs unless the player picked the other one.
			Question enter = open_question( );
			enter.key( question_key_t::enter );

			Question   down  = open_question( );
			const bool moved = down.key( question_key_t::up ) == question_sound_t::none &&
			                   down.key( question_key_t::down ) == question_sound_t::focus;
			down.key( question_key_t::enter );

			// Escape does what closing the dialog does, whatever is picked.
			Question escape = open_question( );
			escape.key( question_key_t::down );
			escape.key( question_key_t::escape );

			return moved && enter.answer( ) == os::choice_t::second && down.answer( ) == os::choice_t::first &&
			       escape.answered( ) && escape.answer( ) == os::choice_t::second;
		}

		// nobody can answer before it asks, and the first answer stands.
		bool test_question_once( ) {
			Question early;
			early.set_size( question_width, question_height );
			early.press( answers_x, instant_y );
			early.release( answers_x, instant_y );
			early.key( question_key_t::enter );

			Question twice = open_question( );
			twice.key( question_key_t::escape );
			twice.key( question_key_t::down );
			twice.key( question_key_t::enter );

			return !early.answered( ) && twice.answer( ) == os::choice_t::second;
		}

		// nothing of it pops: it comes and goes softly, and so does the picked answer.
		bool test_question_fades( ) {
			Question question;
			question.set_size( question_width, question_height );
			question.step( 1.0f );
			const bool hidden = question.shown( 0 ) == 0.0f && question.shown( 1 ) == 0.0f;

			question.ask( );
			question.step( 0.1f );
			const bool comes = question.shown( 0 ) > 0.0f && question.shown( 0 ) < 1.0f;

			question.step( 1.0f );
			const bool there = question.shown( 0 ) == 1.0f && question.shown( 1 ) == 1.0f && question.shown( 2 ) == 0.0f;

			question.key( question_key_t::down );
			question.step( 0.05f );
			const bool between = question.shown( 1 ) > 0.0f && question.shown( 1 ) < 1.0f && question.shown( 2 ) > 0.0f;

			question.key( question_key_t::enter );
			question.step( 1.0f );
			return hidden && comes && there && between && question.shown( 0 ) == 0.0f && question.shown( 2 ) == 0.0f;
		}

		// the picked answers are drawn where the mouse finds them, in any window.
		bool test_question_pictures( ) {
			const std::string fonts = fixture_path( "../src/ui/theme/fonts" );
			bool              right = splash::draw_question( "no such folder", question_width, question_height ).empty( );

			const struct {
				std::int32_t m_width;
				std::int32_t m_height;
			} windows[]{ { 1920, 1080 }, { 1280, 960 }, { 2560, 1080 }, { 640, 360 } };

			for( const auto& [ width, height ] : windows ) {
				const std::vector< splash::layer_t > layers = splash::draw_question( fonts, width, height );
				if( layers.size( ) != splash::question_layers || layers[ 0 ].m_image.m_width != width )
					return false;

				for( std::size_t index = 1; index < layers.size( ); ++index ) {
					const splash::layer_t& layer = layers[ index ];
					const std::int32_t     x     = layer.m_image.m_width / 2;
					const std::int32_t     y     = layer.m_image.m_height / 2;

					Question question;
					question.set_size( width, height );
					question.ask( );
					question.press( layer.m_left + x, layer.m_top + y );
					question.release( layer.m_left + x, layer.m_top + y );

					const auto pixel = static_cast< std::size_t >( y * layer.m_image.m_width + x ) * 4 + 3;
					right            = right && layer.m_image.m_pixels[ pixel ] == 255 && question.answered( ) &&
					        question.answer( ) == ( index == 1 ? os::choice_t::second : os::choice_t::first );
				}
			}

			return right;
		}

		template < typename value_t >
		void add_value( std::string& out, value_t value ) {
			char bytes[ sizeof( value ) ];
			std::memcpy( bytes, &value, sizeof( value ) );
			out.append( bytes, sizeof( value ) );
		}

		// a WAV file with two samples a side.
		std::string make_wave( std::uint32_t rate ) {
			std::string wave{ "RIFF----WAVEfmt " };
			add_value( wave, std::uint32_t{ 16 } );
			add_value( wave, std::uint16_t{ 1 } );
			add_value( wave, std::uint16_t{ 2 } );
			add_value( wave, rate );
			add_value( wave, rate * 4 );
			add_value( wave, std::uint16_t{ 4 } );
			add_value( wave, std::uint16_t{ 16 } );
			wave += "data";
			add_value( wave, std::uint32_t{ 8 } );
			for( const int sample : { 1000, -1000, 200, -200 } )
				add_value( wave, static_cast< std::int16_t >( sample ) );

			return wave;
		}

		// the menu's sounds come out of the game's archive; one it hasn't, or of another kind, is silence.
		bool test_question_sounds( ) {
			const TempFolder  game{ "menu_sounds" };
			const std::string known = make_wave( 44100 );
			const std::string other = make_wave( 22050 );

			std::vector< modpacks::vpk_file_t > files( 2 );
			files[ 0 ].m_path   = "sound/ui/known.wav";
			files[ 0 ].m_size   = static_cast< std::uint32_t >( known.size( ) );
			files[ 1 ].m_path   = "sound/ui/other.wav";
			files[ 1 ].m_size   = static_cast< std::uint32_t >( other.size( ) );
			files[ 1 ].m_offset = files[ 0 ].m_size;

			std::filesystem::create_directory( game.file( "portal2" ) );
			write_file( game.file( "portal2/pak01_dir.vpk" ), modpacks::write_vpk_directory( files ) );
			write_file( game.file( "portal2/pak01_000.vpk" ), known + other );

			const std::vector< std::int16_t > half{ 500, -500, 100, -100 };
			return splash::read_menu_sound( { game.path( ), 0.5f }, "ui/known.wav" ) == half &&
			       splash::read_menu_sound( { game.path( ), 0.5f }, "ui/other.wav" ).empty( ) &&
			       splash::read_menu_sound( { game.path( ), 0.5f }, "ui/missing.wav" ).empty( ) &&
			       splash::read_menu_sound( { game.path( ), 0.0f }, "ui/known.wav" ).empty( ) &&
			       splash::read_menu_sound( { "no such game", 0.5f }, "ui/known.wav" ).empty( );
		}

		constexpr test_t tests[]{
		    { "startup film order", test_film_order },
		    { "startup film swing", test_film_swing },
		    { "startup film way out", test_film_way_out },
		    { "startup film sound", test_film_sound },
		    { "startup film end", test_film_end },
		    { "startup film clock", test_film_clock },
		    { "startup film text", test_film_text },
		    { "startup film text said later", test_film_text_said },
		    { "startup film text picture", test_film_text_picture },
		    { "startup film volume", test_film_volume },
		    { "startup film master volume", test_film_master_volume },
		    { "startup film plays", test_film_plays },
		    { "startup film menu volume", test_film_menu_volume },
		    { "startup film question holds", test_question_holds },
		    { "startup film question mouse", test_question_mouse },
		    { "startup film question keys", test_question_keys },
		    { "startup film question once", test_question_once },
		    { "startup film question fades", test_question_fades },
		    { "startup film question pictures", test_question_pictures },
		    { "startup film question sounds", test_question_sounds },
		};
	}

	const add_tests_t add{ tests };
}
