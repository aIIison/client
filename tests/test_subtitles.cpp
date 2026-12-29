#include "bridge/captions.h"
#include "events.h"
#include "files.h"
#include "hud_test_support.h"
#include "subtitles/subtitle_hud.h"
#include "subtitles/subtitle_text.h"
#include "subtitles/subtitles.h"
#include "subtitles/word_times.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		using subtitles::line_times_t;
		using subtitles::parse_subtitle;
		using subtitles::position_t;
		using subtitles::SpokenLine;
		using subtitles::subtitle_key;
		using subtitles::subtitle_t;
		using subtitles::SubtitleTexts;
		using subtitles::word_time_t;
		using subtitles::WordTimes;

		// -- the shipped times --

		bool test_word_times( ) {
			WordTimes times;
			if( !times.read( "# a comment\nGLaDOS.one 0-20 25-60\n\nturret.hello 5-5\n" ) || times.size( ) != 2 )
				return false;

			// the game knows a sound by its name in any case.
			const line_times_t line = times.find( subtitle_key( "glados.ONE" ) );
			if( line.m_count != 2 || line.m_words[ 1 ].m_start != 25 || line.m_words[ 1 ].m_end != 60 )
				return false;

			if( times.find( subtitle_key( "glados.two" ) ).m_count != 0 )
				return false;

			// a damaged file gives nothing at all: no time, a word that ends early, words out of order, not a number.
			for( const char* damaged : { "a", "a 30-20", "a 0-20 10-30", "a 0-20 x-30", "a 0-70000", "b 0-1\na 5" } ) {
				if( times.read( damaged ) || times.size( ) != 0 )
					return false;
			}

			return true;
		}

		// -- the game's texts --

		bool test_parse( ) {
			const subtitle_t named = parse_subtitle( "<clr:255,0,16>GLaDOS: Hello\\nthere, <i>you</i>. " );
			if( !( named.m_speaker == "GLaDOS" && named.m_colour == "#ff0010" &&
			       named.m_words == std::vector< std::string >{ "Hello", "there,", "you." } ) )
				return false;

			// a colon of its own, a colour that isn't one, and a bracket without an end.
			const subtitle_t plain = parse_subtitle( "<clr:300,0,0>Note: 1 < 2" );
			return plain.m_speaker.empty( ) && plain.m_colour.empty( ) &&
			       plain.m_words == std::vector< std::string >{ "Note:", "1", "<", "2" } &&
			       parse_subtitle( "" ).m_words.empty( );
		}

		template < typename value_t >
		void append( std::string& file, value_t value ) {
			file.append( reinterpret_cast< const char* >( &value ), sizeof( value ) );
		}

		using texts_t = std::vector< std::pair< const char*, std::u16string > >;

		// a compiled subtitle file, as the game has them: every text in one block.
		std::string compiled( const texts_t& texts ) {
			std::string block;
			std::string entries;

			for( const auto& [ sound, text ] : texts ) {
				const std::size_t size = ( text.size( ) + 1 ) * sizeof( char16_t );
				append( entries, subtitle_key( sound ) );
				append( entries, std::int32_t{ 0 } );
				append( entries, static_cast< std::uint16_t >( block.size( ) ) );
				append( entries, static_cast< std::uint16_t >( size ) );
				block.append( reinterpret_cast< const char* >( text.c_str( ) ), size );
			}

			std::string file{ "VCCD" };
			append( file, std::int32_t{ 1 } );
			append( file, std::int32_t{ 1 } );
			append( file, std::int32_t{ 8192 } );
			append( file, static_cast< std::int32_t >( texts.size( ) ) );
			append( file, static_cast< std::int32_t >( 24 + entries.size( ) ) );
			return file + entries + block;
		}

		bool test_texts( ) {
			SubtitleTexts     texts;
			const std::string file = compiled( { { "a.one", u"Caf\u00e9 \u4f60 \U0001f600" }, { "a.two", u"Two" } } );
			if( !texts.add( file ) || texts.size( ) != 2 )
				return false;

			const std::string* const one = texts.find( subtitle_key( "A.One" ) );
			if( !one || *one != "Caf\xc3\xa9 \xe4\xbd\xa0 \xf0\x9f\x98\x80" )
				return false;

			// a later file's text comes in place of it.
			if( !texts.add( compiled( { { "a.one", u"New" } } ) ) || *texts.find( subtitle_key( "a.one" ) ) != "New" )
				return false;

			// not such a file, and one that ends too early: its last text is left out.
			SubtitleTexts cut;
			return !cut.add( "" ) && !cut.add( std::string( 40, 'x' ) ) && !cut.add( file.substr( 0, 30 ) ) &&
			       cut.add( file.substr( 0, file.size( ) - 2 ) ) && cut.size( ) == 1;
		}

		// -- one line --

		bool at( const position_t& position, std::int32_t word, std::int32_t percent ) {
			return position.m_word == word && position.m_percent == percent;
		}

		bool test_position( ) {
			constexpr word_time_t times[]{ { 50, 100 }, { 100, 120 }, { 200, 300 } };
			const SpokenLine      line{ parse_subtitle( "GLaDOS: one two three" ), { times, std::size( times ) } };

			// before the first word, in one, in the pause after one, and after the last.
			return line.timed( ) && line.end( ) == 3.0f && line.at( 0.0f ).m_count == 3 && at( line.at( 0.0f ), 0, 0 ) &&
			       at( line.at( 0.75f ), 0, 50 ) && at( line.at( 1.1f ), 1, 50 ) && at( line.at( 1.6f ), 1, 100 ) &&
			       at( line.at( 2.25f ), 2, 25 ) && at( line.at( 9.0f ), 2, 100 );
		}

		// a text with another number of words than its times has changed since: it shows, but nothing fills.
		bool test_changed_text( ) {
			constexpr word_time_t times[]{ { 0, 10 }, { 10, 20 } };
			const SpokenLine      changed{ parse_subtitle( "one two three" ), { times, std::size( times ) } };
			const SpokenLine      without{ parse_subtitle( "one two" ), {} };

			return !changed.timed( ) && changed.end( ) == 0.0f && !without.timed( );
		}

		bool test_pages( ) {
			// sixty words of five characters; the thirtieth and the thirty-second end a sentence.
			std::string                text;
			std::vector< word_time_t > times;
			for( std::uint16_t word = 0; word < 60; ++word ) {
				text += word == 29 || word == 31 ? "word. " : "words ";
				times.push_back( { static_cast< std::uint16_t >( word * 10 ), static_cast< std::uint16_t >( word * 10 + 8 ) } );
			}
			const SpokenLine line{ parse_subtitle( text ), { times.data( ), times.size( ) } };

			// the first page ends with the second of them, and stays until its last word is said.
			const position_t first = line.at( 3.17f );
			if( !( first.m_page == 0 && first.m_first == 0 && first.m_count == 32 && first.m_word == 31 ) )
				return false;

			const position_t second = line.at( 3.19f );
			return second.m_page == 1 && second.m_first == 32 && second.m_count == 28 && at( second, 0, 0 ) &&
			       at( line.at( 60.0f ), 27, 100 );
		}

		// -- the message a line starts with --

		bool test_caption( ) {
			// 25.7 seconds, spoken by the player's own robot.
			constexpr std::uint8_t message[]{ 0x78, 0x56, 0x34, 0x12, 0x01, 0x81 };
			caption_t              caption{ };

			return read_caption( message, sizeof( message ), caption ) && caption.m_key == 0x12345678 &&
			       caption.m_seconds == 25.7f && !read_caption( message, 5, caption ) &&
			       !read_caption( nullptr, sizeof( message ), caption );
		}

		// -- the feature --

		// the feature with the texts of a folder of the test's.
		class FedSubtitles : public subtitles::Subtitles {
		public:
			std::string m_folder;
			std::string m_language{ "english" };

		private:
			std::string game_root( ) const override {
				return m_folder;
			}

			std::string language( ) const override {
				return m_language;
			}

			std::string times_file( ) const override {
				return m_folder + "/times.txt";
			}
		};

		// a game with three lines, the client's times for two of them, and frames at the game's ticks.
		struct rig_t {
			TempFolder   m_folder{ "subtitles" };
			Client       m_client;
			FedHud       m_hud;
			FedSubtitles m_subtitles;
			game_state_t m_state{ };

			subtitles::SubtitleHud& m_element{ m_client.get< subtitles::SubtitleHud >( ) };

			rig_t( ) {
				write( "portal2", "english",
				       { { "glados.a", u"GLaDOS: one two" }, { "glados.b", u"GLaDOS: old" }, { "turret.a", u"Hello there" } } );
				write( "portal2_dlc1", "english", { { "glados.b", u"GLaDOS: three four" } } );
				write( "portal2", "german", { { "glados.a", u"GLaDOS: eins zwei" } } );
				write_file( m_folder.file( "times.txt" ), "glados.a 0-60 60-120\nglados.b 0-60 60-120\n" );
				m_state.m_interval_per_tick = 1.0f / 60.0f;
			}

			~rig_t( ) {
				m_subtitles.switch_to( false );
				m_element.remove( );
			}

			void write( const char* folder, const char* language, const texts_t& texts ) {
				const std::string resource = m_folder.file( folder ) + "/resource";
				std::filesystem::create_directories( std::filesystem::u8path( resource ) );
				write_file( resource + "/subtitles_" + language + ".dat", compiled( texts ) );
			}

			bool install( run_mode_t mode = run_mode_t::practice ) {
				if( !m_hud.install( services_of( m_client ), nullptr ) || !m_element.join( m_client.ui( ), m_hud ) )
					return false;

				m_client.events( ).dispatch( mode_changed_event_t{ mode, run_mode_t::run } );

				m_subtitles.m_folder = m_folder.path( );
				m_subtitles.use( services_of( m_client ) );
				m_subtitles.install( );
				m_subtitles.switch_to( true );

				return true;
			}

			bool say( const char* sound ) {
				return m_subtitles.on_caption( { subtitle_key( sound ), 1.0f } );
			}

			// what is on screen at a tick: each line's text up to the word being said, and how much of it is.
			std::string frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_client.events( ).dispatch( frame_event_t{ 0, 0.0f, &m_state } );
				return m_element.shown_text( );
			}
		};

		bool test_feature( ) {
			rig_t rig;
			if( !rig.install( ) || !rig.frame( 100 ).empty( ) )
				return false;

			// the game shows none of its own, not even for a sound without a line here.
			if( !rig.say( "door.opens" ) || !rig.frame( 101 ).empty( ) || !rig.say( "GLaDOS.a" ) )
				return false;

			// it fills with the game's ticks, and a paused game's don't move on.
			if( !( rig.frame( 200 ) == "one 0%" && rig.frame( 219 ) == "one 52%" && rig.frame( 219 ) == "one 52%" &&
			       rig.frame( 255 ) == "one two 52%" ) )
				return false;

			// it stays a moment after its last word, and then goes.
			return rig.frame( 300 ) == "one two 100%" && rig.frame( 310 ).empty( );
		}

		bool test_two_lines( ) {
			rig_t rig;
			if( !rig.install( ) || !rig.say( "glados.a" ) || rig.frame( 100 ) != "one 0%" )
				return false;

			// another speaker's line comes below it; it has no times. the same speaker's next one takes its place, with
			// the text of the newer folder.
			if( !rig.say( "turret.a" ) || rig.frame( 119 ) != "one 52% | Hello there" )
				return false;

			return rig.say( "glados.b" ) && rig.frame( 124 ) == "Hello there | three 0%";
		}

		// a load back into a line goes on in it, and a line from after that place is gone.
		bool test_savestate( ) {
			rig_t rig;
			if( !rig.install( ) || !rig.say( "glados.a" ) || rig.frame( 100 ) != "one 0%" || !rig.frame( 900 ).empty( ) )
				return false;

			if( !rig.say( "turret.a" ) || rig.frame( 901 ) != "Hello there" )
				return false;

			return rig.frame( 119 ) == "one 52%" && rig.frame( 50 ).empty( ) && rig.frame( 119 ).empty( );
		}

		// another language has its texts and no times, from the next map on. without its file the game shows its own.
		bool test_language( ) {
			rig_t rig;
			if( !rig.install( ) )
				return false;

			rig.m_subtitles.m_language = "german";
			rig.m_client.events( ).dispatch( map_loaded_event_t{ } );
			if( !rig.say( "glados.a" ) || rig.frame( 10 ) != "eins zwei" )
				return false;

			rig.m_subtitles.m_language = "french";
			rig.m_client.events( ).dispatch( map_loaded_event_t{ } );
			return !rig.say( "glados.a" );
		}

		// off, and in a layout that doesn't show it, the game's own subtitles stay.
		bool test_off( ) {
			rig_t other_layout;
			if( !other_layout.install( run_mode_t::run ) || other_layout.say( "glados.a" ) )
				return false;

			rig_t rig;
			if( !rig.install( ) || !rig.say( "glados.a" ) || rig.frame( 10 ).empty( ) )
				return false;

			rig.m_subtitles.switch_to( false );
			return rig.m_element.shown_text( ).empty( ) && !rig.say( "glados.a" ) && rig.frame( 20 ).empty( );
		}

		constexpr test_t tests[]{
		    { "subtitles word times", test_word_times },
		    { "subtitles parse", test_parse },
		    { "subtitles texts", test_texts },
		    { "subtitles position", test_position },
		    { "subtitles changed text", test_changed_text },
		    { "subtitles pages", test_pages },
		    { "subtitles caption message", test_caption },
		    { "subtitles feature", test_feature },
		    { "subtitles two lines", test_two_lines },
		    { "subtitles savestate", test_savestate },
		    { "subtitles language", test_language },
		    { "subtitles off", test_off },
		};
	}

	const add_tests_t add{ tests };
}
