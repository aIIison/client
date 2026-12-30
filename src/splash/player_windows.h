#pragma once

#include "film.h"
#include "media_reader_windows.h"
#include "sound_windows.h"
#include "windows_headers.h"

#include <d3d11.h>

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
		step_t                             m_step{ };
		ComPtr< ID3D11Texture2D >          m_texture;
		ComPtr< ID3D11ShaderResourceView > m_luma;
		ComPtr< ID3D11ShaderResourceView > m_chroma;
	};

	class Player {
	public:
		~Player( );
		Player( )                          = default;
		Player( const Player& )            = delete;
		Player& operator=( const Player& ) = delete;

		// starts opening the film's files in folder, on threads of their own: next to a loading game that takes as long as
		// making the device.
		void open_files( const std::wstring& folder, float volume, const menu_sounds_t& menu );

		// waits for them, and gets the first pictures ready. false when the film can't be played.
		bool open( ID3D11Device* device );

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

		bool on_graphics_card( ) const noexcept {
			return m_reader.on_graphics_card( );
		}

	private:
		// a third of a second ahead: a busy disk never shows.
		static constexpr std::size_t slots{ 20 };

		// where the film can go on in two ways it waits until this many pictures are left, so that it leaves the soonest.
		// a jump in its file takes three.
		static constexpr std::int32_t least_ahead{ 12 };

		bool make_slots( ID3D11Device* device );

		// the thread.
		void prepare( );
		bool prepare_next( );
		bool time_for_next( ) const noexcept;

		ComPtr< IMFDXGIDeviceManager > m_manager;
		ComPtr< ID3D11DeviceContext >  m_context;
		VideoReader                    m_reader;
		Sound                          m_sound;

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
