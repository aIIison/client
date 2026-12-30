#pragma once

#include "caption.h"
#include "layer_windows.h"
#include "player_windows.h"
#include "question.h"
#include "windows_headers.h"

#include <d3d11_4.h>
#include <dcomp.h>
#include <dxgi1_3.h>

#include <cstdint>
#include <future>
#include <string>
#include <vector>

// the film's window: right over the game's, or where that will be, and see-through where the film is.
namespace p2sr::splash {
	struct window_options_t {
		std::wstring m_place_file;  // where the game's window was, for the next start
		DWORD        m_game{ };     // the game's process
		std::string  m_caption;     // a line of text low on the film, or empty
		std::string  m_fonts;       // the folder of the client's fonts
		bool         m_asks{ };     // it stands still for the question until the player answers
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
			double       m_asked{ };      // how long it stood still for the question, in seconds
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
		void  say( const std::string& text );
		void  draw_text( );
		void  place_caption( );
		float opacity( double now ) const;

		// -- the question --

		void draw_question_parts( );
		void place_question( );
		void show_question( double seconds );
		void hold( double now );
		void ask_player( );
		bool answer_player( UINT message, WPARAM wparam, LPARAM lparam );
		void go_on( );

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
		ComPtr< ID3D11Device >           m_device;
		ComPtr< ID3D11DeviceContext >    m_context;
		ComPtr< ID3D11VertexShader >     m_vertex_shader;
		ComPtr< ID3D11PixelShader >      m_pixel_shader;
		ComPtr< ID3D11SamplerState >     m_sampler;
		ComPtr< ID3D11Buffer >           m_constants;
		ComPtr< IDXGISwapChain2 >        m_swap_chain;
		ComPtr< ID3D11RenderTargetView > m_target;
		ComPtr< IDCompositionDevice >    m_composition;
		ComPtr< IDCompositionTarget >    m_composition_target;
		ComPtr< IDCompositionVisual >    m_visual;        // the film's
		HANDLE                           m_next_draw{ };  // signalled when the next picture can be drawn

		// the text.
		Layer                  m_caption;
		std::future< layer_t > m_caption_picture;  // as it is drawn
		caption_time_t         m_caption_time;

		// the question.
		Question                              m_question;
		Layer                                 m_question_layers[ question_layers ];
		std::future< std::vector< layer_t > > m_question_pictures;  // as they are drawn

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
