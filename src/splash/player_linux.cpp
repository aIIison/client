#include "player_linux.h"

#include "picture_size_linux.h"
#include "steam_folders_linux.h"
#include "user_data.h"

#include <unistd.h>

#include <algorithm>

namespace p2sr::splash {
	namespace {
		// Steam's 32-bit libraries, below its folder.
		constexpr const char* steam_libraries{ "/ubuntu12_32" };

		// FFmpeg 8 and 4: the ones that Steam has.
		constexpr av_versions_t versions[]{ { 60, 62 }, { 56, 58 } };

		// Steam's folder; empty when it isn't there.
		std::string find_steam( ) {
			const std::string home = os::environment_variable( "HOME" );

			for( const char* const folder : os::steam_folders ) {
				const std::string steam = home + folder;
				if( access( ( steam + steam_libraries ).c_str( ), F_OK ) == 0 )
					return steam;
			}

			return { };
		}
	}

	Player::~Player( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_stopping = true;
		}

		m_changed.notify_all( );

		if( m_thread.joinable( ) )
			m_thread.join( );

		for( picture_t& picture : m_pictures ) {
			if( picture.m_frame )
				m_ffmpeg.m_free_frame( &picture.m_frame );
		}
	}

	bool Player::open( const std::string& folder ) {
		m_folder = folder;
		m_steam  = find_steam( );

		return ( !m_steam.empty( ) && open_with( m_steam + steam_libraries, "Steam's" ) ) || open_with( { }, "the system's" );
	}

	bool Player::open_with( const std::string& libraries, const char* whose ) {
		for( const av_versions_t& version : versions ) {
			if( !m_ffmpeg.load( libraries, version ) )
				continue;

			// H.264 is reserved in Steam's, VP9 isn't.
			for( const char* const file : { "film.webm", "film.mp4" } ) {
				if( !m_reader.open( m_ffmpeg, m_folder + "/" + file, picture_width, stored_height ) )
					continue;

				m_decoder = std::string{ file } + " with " + whose + " libavcodec " + std::to_string( version.m_codec );
				return true;
			}

			// what is left of the last try goes before the library does.
			m_reader.close( );
		}

		return false;
	}

	bool Player::start( float volume ) {
		for( picture_t& picture : m_pictures ) {
			picture.m_frame = m_ffmpeg.m_make_frame( );
			if( !picture.m_frame )
				return false;
		}

		m_sound.open( m_ffmpeg, m_folder + "/sound.flac", m_steam, volume );
		m_thread = std::thread{ &Player::prepare, this };

		// start with a few pictures in hand.
		std::unique_lock lock{ m_mutex };
		m_changed.wait( lock, [ this ] { return m_ended || m_made >= static_cast< std::int32_t >( slots ) / 2; } );

		return m_made > 0;
	}

	// -- the thread --

	void Player::prepare( ) {
		while( prepare_next( ) ) {
		}

		{
			const std::lock_guard lock{ m_mutex };
			m_ended = true;
		}

		m_changed.notify_all( );
	}

	// false when there is no next one.
	bool Player::prepare_next( ) {
		std::unique_lock lock{ m_mutex };
		m_changed.wait( lock, [ this ] { return m_stopping || time_for_next( ); } );

		if( m_stopping || m_order.ended( ) )
			return false;

		const step_t step = m_order.next( m_progress );
		picture_t&   slot = m_pictures[ static_cast< std::size_t >( m_made ) % slots ];
		lock.unlock( );

		if( step.m_picture == 0 )
			m_sound.add( step );

		// nobody else uses the slot until it is counted as made.
		if( !m_reader.read( step.m_film_picture, slot.m_frame ) )
			return false;

		slot.m_step = step;

		lock.lock( );
		++m_made;
		lock.unlock( );
		m_changed.notify_all( );

		return true;
	}

	bool Player::time_for_next( ) const noexcept {
		const std::int32_t ahead = m_made - m_taken;
		return ahead < ( m_order.open( m_progress ) ? least_ahead : static_cast< std::int32_t >( slots ) );
	}

	// -- the screen's side --

	const picture_t* Player::take( std::int32_t number ) {
		const std::lock_guard lock{ m_mutex };

		// the film has ended, and its last picture showed.
		if( m_ended && number >= m_made )
			return nullptr;

		m_taken = std::max( m_taken, std::min( number, m_made - 1 ) );
		m_changed.notify_all( );

		return &m_pictures[ static_cast< std::size_t >( m_taken ) % slots ];
	}

	void Player::set_progress( progress_t progress ) {
		const std::lock_guard lock{ m_mutex };
		m_progress = std::max( m_progress, progress );
		m_changed.notify_all( );
	}

	std::int32_t Player::through( ) {
		const std::lock_guard lock{ m_mutex };
		return m_order.through( );
	}
}
