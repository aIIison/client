#include "subtitles.h"

#include "callback.h"
#include "files.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cstdio>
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

	Subtitles::~Subtitles( ) {
		remove( );
	}

	bool Subtitles::install( const subtitle_sources_t& sources ) {
		remove( );
		m_sources = sources;

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< map_loaded_event_t >( member_callback< &Subtitles::on_map >, this ) &&
		                    events.add_listener< frame_event_t >( member_callback< &Subtitles::on_frame >, this );
		if( !added )
			remove( );

		return added;
	}

	void Subtitles::remove( ) {
		if( !m_sources.m_events )
			return;

		set_enabled( false );
		m_sources.m_events->remove_listeners( this );
		m_sources = { };
	}

	void Subtitles::set_enabled( bool enabled ) {
		if( enabled == m_enabled || !m_sources.m_events )
			return;

		m_enabled = enabled;
		if( m_enabled ) {
			read_texts( );
			return;
		}

		// the lines point into the times, so they go first.
		m_waiting.clear( );
		m_lines.clear( );
		m_sources.m_hud->show( nullptr, 0 );

		m_language.clear( );
		m_texts.clear( );
		m_times.clear( );
	}

	// the player can choose another language in the game's menu, so every map asks again.
	void Subtitles::read_texts( ) {
		std::array< char, 32 > language{ };
		m_sources.m_language( m_sources.m_context, language.data( ), language.size( ) );
		if( !language[ 0 ] || m_language == language.data( ) )
			return;

		m_lines.clear( );
		m_texts.clear( );
		m_times.clear( );

		m_language = language.data( );
		read_language( m_sources.m_game_root( ), m_language, m_texts );

		std::string times;
		if( m_language == timed_language && read_file( m_sources.m_times_file, times ) )
			m_times.read( times );
	}

	bool Subtitles::on_caption( const caption_t& caption ) {
		if( !m_enabled || !m_sources.m_hud->wanted( ) || m_texts.size( ) == 0 )
			return false;

		// the others are the game's descriptions of sounds, such as a door's. they would show behind the lines.
		if( m_texts.find( caption.m_key ) )
			m_waiting.push_back( caption );

		return true;
	}

	void Subtitles::on_map( const map_loaded_event_t& ) {
		if( !m_enabled )
			return;

		m_lines.clear( );
		read_texts( );
	}

	void Subtitles::on_frame( const frame_event_t& event ) {
		if( !m_enabled || ( m_waiting.empty( ) && m_lines.empty( ) ) )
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

		m_sources.m_hud->show( views.data( ), count );
	}

	void Subtitles::status( char* buffer, std::size_t size ) const {
		if( m_language.empty( ) )
			copy_text( buffer, size, "nothing read yet" );
		else
			std::snprintf( buffer, size, "%zu texts (%s), %zu with word times, %u lines so far", m_texts.size( ),
			               m_language.c_str( ), m_times.size( ), m_count );
	}
}
