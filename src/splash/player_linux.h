#pragma once

#include "ffmpeg_linux.h"
#include "film.h"
#include "media_reader_linux.h"
#include "sound_linux.h"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

// gets the film's pictures ready a little ahead of the screen, on a thread of its own, and queues each stretch's sound.
namespace p2sr::splash {
	// a picture that is ready to be drawn.
	struct picture_t {
		step_t      m_step{ };
		av_frame_t* m_frame{ };
	};

	class Player {
	public:
		~Player( );
		Player( )                          = default;
		Player( const Player& )            = delete;
		Player& operator=( const Player& ) = delete;

		// finds a decoder for the film in folder. false when nobody hands one out.
		bool open( const std::string& folder );

		const std::string& problem( ) const noexcept {
			return m_problem;
		}

		// gets the first pictures ready. false when they can't be decoded.
		bool start( float volume, const menu_sounds_t& menu );

		Sound& sound( ) noexcept {
			return m_sound;
		}

		// the picture with that number, or the last one before it while it isn't ready. it stays valid until the next
		// call. null once the film has ended.
		const picture_t* take( std::int32_t number );

		// how far what the film covers is.
		void set_progress( progress_t progress );

		// how many pictures from the film's start until the player is through the portal, once it is ready.
		std::int32_t through( );

		// which file is decoded by whose FFmpeg, for the log.
		const std::string& decoder( ) const noexcept {
			return m_decoder;
		}

	private:
		// a third of a second ahead: a busy disk never shows.
		static constexpr std::size_t slots{ 20 };

		// where the film can go on in two ways it waits until this many pictures are left, so that it leaves the soonest.
		static constexpr std::int32_t least_ahead{ 12 };

		bool open_with( const std::string& steam, const char* whose );

		// the thread.
		void prepare( );
		bool prepare_next( );
		bool time_for_next( ) const noexcept;

		std::string m_folder;
		std::string m_steam;
		std::string m_decoder;
		std::string m_problem;
		Ffmpeg      m_ffmpeg;
		VideoReader m_reader;
		Sound       m_sound;

		// the pictures: made ones are in slots m_taken to m_made, counted from the start. the one that shows is
		// m_taken, and isn't written again before the next is taken.
		std::mutex                     m_mutex;
		std::condition_variable        m_changed;
		std::array< picture_t, slots > m_pictures;
		std::int32_t                   m_made{ };
		std::int32_t                   m_taken{ };
		Order                          m_order;
		progress_t                     m_progress{ progress_t::loading };
		bool                           m_ended{ };  // nothing more will be made
		bool                           m_stopping{ };
		std::thread                    m_thread;
	};
}
