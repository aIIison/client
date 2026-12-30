#include "subtitles.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "files.h"
#include "report.h"
#include "subtitle_hud.h"

#include <algorithm>
#include <array>
#include <filesystem>

namespace p2sr::subtitles {
	namespace {
		// the language the times were made for.
		constexpr const char* timed_language{ "english" };

		// a line stays on screen this long after its last word, in seconds.
		constexpr float stays_for{ 0.6f };

		// several of these talk at once under one name; anybody else's new line ends their last one.
		constexpr const char* many_voices{ "Defective Turret" };

		// a language's subtitles, those of a later folder in place of an earlier one's, as the game mounts them.
		void read_language( const std::string& game_root, const std::string& language, SubtitleTexts& texts ) {
			std::string folder = game_root + "/portal2";
			std::string file;

			for( int dlc = 1;; ++dlc ) {
				if( read_file( folder + "/resource/subtitles_" + language + ".dat", file ) )
					texts.add( file );

				folder = game_root + "/portal2_dlc" + std::to_string( dlc );
				if( !std::filesystem::is_directory( std::filesystem::u8path( folder ) ) )
					return;
			}
		}
	}

	Subtitles::Subtitles( )
	    : Feature{ "karaoke_subtitles",
	               "show who is speaking on the HUD, each word of the subtitle filling as it is spoken, in place of the "
	               "game's own" } {
		row( "Practice", "Karaoke subtitles",
		     "Each word fills as it's spoken. Shows in place of the game's subtitles." );
		off_by_default( );
		practice_only( );

		goes_in( stage_t::hud );
		needs< SubtitleHud >( );
	}

	void Subtitles::install( ) {
		if( !get< SubtitleHud >( ).joined( ) ) {
			fail( "it needs the HUD, which couldn't start" );
			return;
		}

		listen< &Subtitles::on_map >( );
		listen< &Subtitles::on_frame >( );
	}

	void Subtitles::remove( ) {
		if( on( ) )
			set_enabled( false );
	}

	void Subtitles::set_enabled( bool enabled ) {
		Captions& captions = game( ).captions( );

		if( enabled ) {
			read_texts( );
			captions.listen( member_callback< &Subtitles::on_caption >, this );
			return;
		}

		captions.listen( nullptr, nullptr );

		// the lines point into the times, so they go first.
		m_waiting.clear( );
		m_lines.clear( );
		get< SubtitleHud >( ).show( nullptr, 0 );

		m_language.clear( );
		m_texts.clear( );
		m_times.clear( );
	}

	std::string Subtitles::game_root( ) const {
		return Client::game_root( );
	}

	std::string Subtitles::language( ) const {
		char language[ 32 ];
		game( ).captions( ).language( language, sizeof( language ) );

		return language;
	}

	std::string Subtitles::times_file( ) const {
		return client( ).ui_folder( ) + "/screens/hud/subtitle_times.txt";
	}

	// the player can choose another language in the game's menu, so every map asks again.
	void Subtitles::read_texts( ) {
		const std::string now = language( );
		if( now.empty( ) || now == m_language )
			return;

		m_lines.clear( );
		m_texts.clear( );
		m_times.clear( );

		m_language = now;
		read_language( game_root( ), m_language, m_texts );

		std::string times;
		if( m_language == timed_language && read_file( times_file( ), times ) )
			m_times.read( times );
	}

	bool Subtitles::on_caption( const caption_t& caption ) {
		if( m_texts.size( ) == 0 || !get< SubtitleHud >( ).in_layout( ) )
			return false;

		// the others are the game's descriptions of sounds, such as a door's. they would show behind the lines.
		if( m_texts.find( caption.m_key ) )
			m_waiting.push_back( caption );

		return true;
	}

	void Subtitles::on_map( const map_loaded_event_t& ) {
		m_lines.clear( );
		read_texts( );
	}

	void Subtitles::on_frame( const frame_event_t& event ) {
		if( m_waiting.empty( ) && m_lines.empty( ) )
			return;

		const std::int32_t tick     = event.m_state->m_tick;
		const float        interval = event.m_state->m_interval_per_tick;

		// a savestate load went back to before these.
		m_lines.erase( std::remove_if( m_lines.begin( ), m_lines.end( ),
		                               [ tick ]( const line_t& line ) { return line.m_start > tick; } ),
		               m_lines.end( ) );

		start_waiting( tick, interval );
		show( tick, interval );
	}

	void Subtitles::start_waiting( std::int32_t tick, float interval ) {
		for( const caption_t& caption : m_waiting ) {
			const std::string* const text = m_texts.find( caption.m_key );
			if( !text )
				continue;

			SpokenLine         spoken{ parse_subtitle( *text ), m_times.find( caption.m_key ) };
			const std::string& speaker = spoken.subtitle( ).m_speaker;
			const bool         alone   = !speaker.empty( ) && speaker != many_voices;

			// it ends the same line, and the same speaker's last one.
			for( line_t& line : m_lines ) {
				const bool same_speaker = alone && line.m_spoken.subtitle( ).m_speaker == speaker;
				if( line.speaking( tick, interval ) && ( line.m_key == caption.m_key || same_speaker ) )
					line.m_length = static_cast< float >( tick - line.m_start ) * interval;
			}

			const float length = std::max( caption.m_seconds, spoken.end( ) ) + stays_for;
			m_lines.push_back( line_t{ caption.m_key, ++m_count, tick, length, std::move( spoken ) } );
			if( m_lines.size( ) > kept_lines )
				m_lines.pop_front( );
		}

		m_waiting.clear( );
	}

	bool Subtitles::line_t::speaking( std::int32_t tick, float interval ) const noexcept {
		return tick >= m_start && static_cast< float >( tick - m_start ) * interval < m_length;
	}

	void Subtitles::show( std::int32_t tick, float interval ) {
		std::array< line_view_t, max_lines > views{ };
		std::size_t                          count = 0;

		// the newest ones, when more talk at once than there is room for.
		const auto speaking = [ & ]( const line_t& line ) { return line.speaking( tick, interval ); };
		auto       skipped  = std::count_if( m_lines.begin( ), m_lines.end( ), speaking );
		skipped -= static_cast< std::ptrdiff_t >( max_lines );

		for( const line_t& line : m_lines ) {
			if( !line.speaking( tick, interval ) || skipped-- > 0 )
				continue;

			line_view_t& view = views[ count++ ];
			view.m_number     = line.m_number;
			view.m_line       = &line.m_spoken;

			if( line.m_spoken.timed( ) )
				view.m_at = line.m_spoken.at( static_cast< float >( tick - line.m_start ) * interval );
		}

		get< SubtitleHud >( ).show( views.data( ), count );
	}

	std::string Subtitles::status( ) const {
		if( !on( ) )
			return "karaoke subtitles: off";

		if( m_language.empty( ) )
			return "karaoke subtitles: nothing read yet";

		return "karaoke subtitles: " + std::to_string( m_texts.size( ) ) + " texts (" + m_language + "), " +
		       std::to_string( m_times.size( ) ) + " with word times, " + std::to_string( m_count ) + " lines so far";
	}

	void Subtitles::report( Report& report ) const {
		const char* word = state_word( );

		if( on( ) && m_texts.size( ) == 0 )
			word = "no_texts";
		else if( on( ) && !get< SubtitleHud >( ).in_layout( ) )
			word = "hidden";

		report.state( "karaoke_subtitles", word );
		report.value( "language", m_language.c_str( ) );
	}
}
