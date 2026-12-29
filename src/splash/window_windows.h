#pragma once

#include "caption.h"
#include "player_windows.h"
#include "windows_headers.h"

#include <d3d11_4.h>
#include <dcomp.h>
#include <dxgi1_3.h>

#include <cstdint>
#include <future>
#include <string>

// the film's window: right over the game's, or where that will be, and see-through where the film is.
namespace p2sr::splash {
	struct window_options_t {
		std::wstring m_place_file;  // where the game's window was, for the next start
		DWORD        m_game{ };     // the game's process
		std::string  m_caption;     // a line of text low on the film, or empty
		std::string  m_font_file;   // for that
	};

	class Window {
	public:
		~Window( );
		Window( )                          = default;
		Window( const Window& )            = delete;
		Window& operator=( const Window& ) = delete;

		// the device the film is drawn and decoded with; first of all.
		bool make_device( );

		ID3D11Device* device( ) const noexcept {
			return m_device.Get( );
		}

		bool open( const window_options_t& options );

		// shows the film until it is over. how it went is in the numbers below.
		void run( Player& player );

		// for the log.
		struct numbers_t {
			std::int32_t m_shown{ };      // pictures that were on screen
			std::int32_t m_skipped{ };    // and ones that never were, as the one after them was due
			std::int32_t m_left{ };       // the picture it began to leave with
			double       m_longest{ };    // the longest time between two draws, in ms
			bool         m_composed{ };   // Windows paced the drawing
			bool         m_captioned{ };  // there was a text over it
		};

		const numbers_t& numbers( ) const noexcept {
			return m_numbers;
		}

	private:
		// -- drawing --

		bool  make_pipeline( );
		bool  make_target( );
		void  fit( );
		void  draw( );
		void  draw_picture( const picture_t& picture, float shown );
		void  make_caption( IDCompositionVisual* all );
		void  say( const std::string& text );
		void  draw_text( );
		void  place_caption( );
		void  show_caption( float shown );
		float opacity( double now ) const;

		// -- where it is --

		RECT first_place( );
		void follow_game( );
		void place( const RECT& rect );
		void belong_to( HWND owner );
		void keep_above( );
		bool game_in_front( );
		void keep_place( ) const;
		void hide( );

		// -- the player and the game --

		static LRESULT CALLBACK procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam );
		LRESULT                 answer( UINT message, WPARAM wparam, LPARAM lparam );
		void                    watch( DWORD process );
		bool                    game_ended( ) const;
		bool                    covers( );
		std::int32_t            ready( );

		window_options_t m_options;
		HWND             m_window{ };
		Player*          m_player{ };
		numbers_t        m_numbers;

		// drawing.
		com_ptr< ID3D11Device >           m_device;
		com_ptr< ID3D11DeviceContext >    m_context;
		com_ptr< ID3D11VertexShader >     m_vertex_shader;
		com_ptr< ID3D11PixelShader >      m_pixel_shader;
		com_ptr< ID3D11SamplerState >     m_sampler;
		com_ptr< ID3D11Buffer >           m_constants;
		com_ptr< IDXGISwapChain2 >        m_swap_chain;
		com_ptr< ID3D11RenderTargetView > m_target;
		com_ptr< IDCompositionDevice >    m_composition;
		com_ptr< IDCompositionTarget >    m_composition_target;
		com_ptr< IDCompositionVisual >    m_visual;        // the film's
		HANDLE                            m_next_draw{ };  // signalled when the next picture can be drawn

		// the text: a picture of its own above the film, as sharp as the screen is.
		com_ptr< IDCompositionVisual >      m_caption;
		com_ptr< IDCompositionEffectGroup > m_caption_look;
		std::future< image_t >              m_caption_picture;  // as it is drawn
		caption_time_t                      m_caption_time;
		float                               m_caption_shown{ };

		// the clock: when the first picture showed, and the last one that did.
		double       m_start{ };
		double       m_last_draw{ };
		std::int32_t m_number{ -1 };
		bool         m_over{ };

		// the game.
		HANDLE m_game_process{ };
		HWND   m_game_window{ };
		HWND   m_owner{ };        // the game's window, once the film belongs to it
		bool   m_game_leaves{ };  // a restart: the next game's window is the one to belong to
		RECT   m_game_rect{ };
		bool   m_fills_monitor{ };  // it was a whole monitor, whose size may change with the game's display mode
		HWND   m_first_front{ };    // the window in front when the film started: what the player started it from
		bool   m_above{ };          // over every window
	};
}
