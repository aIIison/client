#include "window_windows.h"

#include "splash_messages_windows.h"
#include "splash_shaders.h"

#include <dxgi1_3.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace p2sr::splash {
	namespace {
		namespace message = os::splash_message;

		constexpr UINT picture_width  = 1920;
		constexpr UINT picture_height = 1080;

		// the film fades in over whatever is there.
		constexpr double fade_seconds = 0.25;

		// how often it looks where the game's window is.
		constexpr DWORD look_ms = 50;

		// a film nobody told that the game is ready (it hung) goes by itself.
		constexpr double give_up_seconds = 90.0;

		// the sound's last seconds over the menu; without a device to play it, it would never end.
		constexpr double ring_seconds = 5.0;

		// what splash.hlsl's constants are.
		struct constants_t {
			float m_shown;
			float m_with_hole;
			float m_left;
			float m_top;
			float m_scale;
			float m_unused[ 3 ];
		};

		double seconds_now( ) {
			LARGE_INTEGER count{ };
			LARGE_INTEGER frequency{ };
			QueryPerformanceCounter( &count );
			QueryPerformanceFrequency( &frequency );

			return static_cast< double >( count.QuadPart ) / static_cast< double >( frequency.QuadPart );
		}

		// the player's own.
		HCURSOR arrow( ) {
			return LoadCursorW( nullptr, MAKEINTRESOURCEW( 32512 ) );
		}

		DWORD process_of( HWND window ) {
			DWORD process{ };
			GetWindowThreadProcessId( window, &process );

			return process;
		}

		// a window's inside, on the screen.
		RECT inside_of( HWND window ) {
			RECT rect{ };
			GetClientRect( window, &rect );
			MapWindowPoints( window, nullptr, reinterpret_cast< POINT* >( &rect ), 2 );

			return rect;
		}

		// the whole monitor that a place on the screen belongs to.
		RECT monitor_of( const RECT& rect ) {
			MONITORINFO info{ };
			info.cbSize = sizeof( info );
			GetMonitorInfoW( MonitorFromRect( &rect, MONITOR_DEFAULTTONEAREST ), &info );

			return info.rcMonitor;
		}

		// the windows of the game's process that matter here. its own may not show yet.
		struct game_windows_t {
			DWORD m_process;
			HWND  m_game;
			HWND  m_dialog;
		};

		BOOL CALLBACK check_window( HWND window, LPARAM context ) {
			auto& found = *reinterpret_cast< game_windows_t* >( context );
			if( process_of( window ) != found.m_process )
				return TRUE;

			wchar_t name[ 32 ]{ };
			GetClassNameW( window, name, static_cast< int >( std::size( name ) ) );

			if( std::wcscmp( name, L"Valve001" ) == 0 )
				found.m_game = window;
			else if( std::wcscmp( name, L"#32770" ) == 0 && IsWindowVisible( window ) )
				found.m_dialog = window;

			return TRUE;
		}
	}

	Window::~Window( ) {
		if( m_window )
			DestroyWindow( m_window );

		if( m_next_draw )
			CloseHandle( m_next_draw );

		if( m_game_process )
			CloseHandle( m_game_process );
	}

	bool Window::make_device( ) {
		constexpr UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;

		// a graphics card without a video decoder still draws.
		for( const UINT tried : { flags, static_cast< UINT >( D3D11_CREATE_DEVICE_BGRA_SUPPORT ) } )
			if( SUCCEEDED( D3D11CreateDevice( nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, tried, nullptr, 0,
			                                  D3D11_SDK_VERSION, &m_device, nullptr, &m_context ) ) )
				break;

		// the pictures come from a thread of their own.
		ComPtr< ID3D11Multithread > threads;
		if( !m_device || FAILED( m_context.As( &threads ) ) )
			return false;

		threads->SetMultithreadProtected( TRUE );
		return make_pipeline( );
	}

	bool Window::make_pipeline( ) {
		if( FAILED( m_device->CreateVertexShader( splash_vertex_shader, sizeof( splash_vertex_shader ), nullptr,
		                                          &m_vertex_shader ) ) ||
		    FAILED( m_device->CreatePixelShader( splash_pixel_shader, sizeof( splash_pixel_shader ), nullptr,
		                                         &m_pixel_shader ) ) )
			return false;

		D3D11_SAMPLER_DESC sampler{ };
		sampler.Filter   = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
		sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
		sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sampler.MaxLOD   = D3D11_FLOAT32_MAX;

		D3D11_BUFFER_DESC constants{ };
		constants.ByteWidth = sizeof( constants_t );
		constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

		return SUCCEEDED( m_device->CreateSamplerState( &sampler, &m_sampler ) ) &&
		       SUCCEEDED( m_device->CreateBuffer( &constants, nullptr, &m_constants ) );
	}

	bool Window::open( const window_options_t& options ) {
		m_options     = options;
		m_first_front = GetForegroundWindow( );
		watch( options.m_game );

		WNDCLASSEXW type{ };
		type.cbSize        = sizeof( type );
		type.lpfnWndProc   = &procedure;
		type.hInstance     = GetModuleHandleW( nullptr );
		type.hCursor       = arrow( );
		type.lpszClassName = message::window_class;
		RegisterClassExW( &type );

		// none over the film. a window shares its cursor with the one it belongs to, and the game sets its arrow while it
		// starts, so it takes more than having no cursor.
		ShowCursor( FALSE );

		// the film alone is what one sees of it. it isn't on the taskbar, as the game will be, but for a question: the player
		// may go to another program first.
		const DWORD taskbar = options.m_asks ? 0 : WS_EX_TOOLWINDOW;
		const RECT  rect    = first_place( );
		CreateWindowExW( WS_EX_NOREDIRECTIONBITMAP | taskbar, message::window_class, L"P2SR Client", WS_POPUP,
		                 rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
		                 type.hInstance, this );

		return m_window && make_target( );
	}

	// what is drawn goes to the screen together with everything below it, by Windows' own composition.
	bool Window::make_target( ) {
		ComPtr< IDXGIDevice >   dxgi_device;
		ComPtr< IDXGIAdapter >  adapter;
		ComPtr< IDXGIFactory2 > factory;

		if( FAILED( m_device.As( &dxgi_device ) ) || FAILED( dxgi_device->GetAdapter( &adapter ) ) ||
		    FAILED( adapter->GetParent( IID_PPV_ARGS( &factory ) ) ) )
			return false;

		// the game's window may be minimised and have no size yet.
		RECT client{ };
		GetClientRect( m_window, &client );

		DXGI_SWAP_CHAIN_DESC1 description{ };
		description.Width            = static_cast< UINT >( std::max( client.right, 1L ) );
		description.Height           = static_cast< UINT >( std::max( client.bottom, 1L ) );
		description.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
		description.SampleDesc.Count = 1;
		description.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		description.BufferCount      = 3;
		description.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
		description.AlphaMode        = DXGI_ALPHA_MODE_PREMULTIPLIED;
		description.Flags            = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

		ComPtr< IDXGISwapChain1 > swap_chain;
		if( FAILED( factory->CreateSwapChainForComposition( m_device.Get( ), &description, nullptr, &swap_chain ) ) ||
		    FAILED( swap_chain.As( &m_swap_chain ) ) )
			return false;

		m_swap_chain->SetMaximumFrameLatency( 1 );
		m_next_draw = m_swap_chain->GetFrameLatencyWaitableObject( );

		ComPtr< IDCompositionVisual > all;
		ComPtr< IDCompositionVisual > film;
		if( FAILED( DCompositionCreateDevice( dxgi_device.Get( ), IID_PPV_ARGS( &m_composition ) ) ) ||
		    FAILED( m_composition->CreateTargetForHwnd( m_window, TRUE, &m_composition_target ) ) ||
		    FAILED( m_composition->CreateVisual( &all ) ) || FAILED( m_composition->CreateVisual( &film ) ) )
			return false;

		film->SetContent( m_swap_chain.Get( ) );
		all->AddVisual( film.Get( ), FALSE, nullptr );
		m_composition_target->SetRoot( all.Get( ) );

		// where one can't be made the film plays without its text.
		m_caption.make( m_composition.Get( ), all.Get( ), film.Get( ) );

		IDCompositionVisual* below = film.Get( );
		for( Layer& layer : m_question_layers ) {
			if( m_options.m_asks && !layer.make( m_composition.Get( ), all.Get( ), below ) )
				return false;

			below = layer.visual( );
		}

		m_composition->Commit( );
		fit( );

		return true;
	}

	// everything is drawn for the window's own size.
	void Window::fit( ) {
		RECT client{ };
		if( !m_swap_chain || !GetClientRect( m_window, &client ) || client.right <= 0 || client.bottom <= 0 )
			return;

		resize_film( static_cast< UINT >( client.right ), static_cast< UINT >( client.bottom ) );
		draw_text( );
		draw_question_parts( );
	}

	void Window::resize_film( UINT width, UINT height ) {
		DXGI_SWAP_CHAIN_DESC1 current{ };
		m_swap_chain->GetDesc1( &current );
		if( width == current.Width && height == current.Height )
			return;

		// a buffer that is still drawn to can't be replaced.
		m_context->OMSetRenderTargets( 0, nullptr, nullptr );

		// a film of the wrong size is worse than none.
		if( FAILED( m_swap_chain->ResizeBuffers( current.BufferCount, width, height, current.Format, current.Flags ) ) ) {
			m_over = true;
			return;
		}

		// the new buffers are empty.
		if( m_player )
			draw( );
	}

	// -- the text --

	// the game's side has something to say, or takes it back.
	void Window::say( const std::string& text ) {
		if( text.empty( ) ) {
			m_caption_time.m_until = std::min( m_caption_time.m_until, m_number );
			return;
		}

		if( text == m_options.m_caption )
			return;

		m_options.m_caption = text;
		m_caption_time      = { m_number };
		draw_text( );
	}

	// for the window's size, on a thread of its own: it takes a few pictures' time, and doesn't show before that anyway.
	void Window::draw_text( ) {
		RECT client{ };
		if( m_options.m_caption.empty( ) || !GetClientRect( m_window, &client ) )
			return;

		m_caption_picture = std::async( std::launch::async, &draw_caption, m_options.m_fonts, m_options.m_caption,
		                                static_cast< std::int32_t >( client.right ), static_cast< std::int32_t >( client.bottom ) );
	}

	// once its picture is drawn.
	void Window::place_caption( ) {
		if( !m_caption_picture.valid( ) ||
		    m_caption_picture.wait_for( std::chrono::seconds{ 0 } ) != std::future_status::ready )
			return;

		if( m_caption.place( m_context.Get( ), m_caption_picture.get( ) ) )
			m_numbers.m_captioned = true;
	}

	// -- the question --

	// for the window's size, on a thread of its own.
	void Window::draw_question_parts( ) {
		RECT client{ };
		if( !m_options.m_asks || m_question.answered( ) || !GetClientRect( m_window, &client ) )
			return;

		m_question.set_size( client.right, client.bottom );
		m_question_pictures = std::async( std::launch::async, &draw_question, m_options.m_fonts,
		                                  static_cast< std::int32_t >( client.right ), static_cast< std::int32_t >( client.bottom ) );
	}

	void Window::place_question( ) {
		if( !m_question_pictures.valid( ) ||
		    m_question_pictures.wait_for( std::chrono::seconds{ 0 } ) != std::future_status::ready )
			return;

		const std::vector< layer_t > pictures = m_question_pictures.get( );
		bool                         placed   = !pictures.empty( );
		for( std::size_t index = 0; index < pictures.size( ); ++index )
			placed = m_question_layers[ index ].place( m_context.Get( ), pictures[ index ] ) && placed;

		// nobody can answer what doesn't show. without the film the boot step asks in a dialog.
		if( !placed )
			m_over = true;
	}

	void Window::show_question( double seconds ) {
		if( !m_options.m_asks )
			return;

		m_question.step( static_cast< float >( seconds ) );

		bool changed = false;
		for( std::size_t index = 0; index < question_layers; ++index )
			changed = m_question_layers[ index ].show( m_question.shown( index ) ) || changed;

		if( changed )
			m_composition->Commit( );
	}

	// the film's clock stands still at the question's picture until there is an answer.
	void Window::hold( double now ) {
		const double start = held_start( m_start, now );
		if( !m_options.m_asks || m_question.answered( ) || start == m_start )
			return;

		if( !m_question.open( ) )
			ask_player( );

		m_numbers.m_asked += start - m_start;
		m_start = start;
	}

	void Window::ask_player( ) {
		m_question.ask( );
		m_player->sound( ).pause( );

		// it has the mouse and the keyboard until it is answered. the boot step gave its permission.
		SetForegroundWindow( m_window );
		ShowCursor( TRUE );
		SetCursor( arrow( ) );
	}

	// what the player does while it is open. false for a message that isn't about that.
	bool Window::answer_player( UINT message, WPARAM wparam, LPARAM lparam ) {
		if( !m_question.open( ) )
			return false;

		const std::int32_t x = GET_X_LPARAM( lparam );
		const std::int32_t y = GET_Y_LPARAM( lparam );
		question_sound_t   sound{ };

		switch( message ) {
		case WM_MOUSEMOVE:
			sound = m_question.point( x, y );
			break;
		case WM_LBUTTONDOWN:
			sound = m_question.press( x, y );
			break;
		case WM_LBUTTONUP:
			sound = m_question.release( x, y );
			break;
		case WM_CLOSE:
			sound = m_question.key( question_key_t::escape );
			break;
		case WM_KEYDOWN:
			if( wparam == VK_UP )
				sound = m_question.key( question_key_t::up );
			else if( wparam == VK_DOWN )
				sound = m_question.key( question_key_t::down );
			else if( wparam == VK_RETURN )
				sound = m_question.key( question_key_t::enter );
			else if( wparam == VK_ESCAPE )
				sound = m_question.key( question_key_t::escape );
			break;
		default:
			return false;
		}

		m_player->sound( ).play( sound );
		if( m_question.answered( ) )
			go_on( );

		return true;
	}

	void Window::go_on( ) {
		m_player->sound( ).start( );
		ShowCursor( FALSE );

		// the button on the taskbar is the game's from here on.
		ComPtr< ITaskbarList > taskbar;
		if( SUCCEEDED( CoCreateInstance( CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS( &taskbar ) ) ) &&
		    SUCCEEDED( taskbar->HrInit( ) ) )
			taskbar->DeleteTab( m_window );
	}

	// -- the film --

	void Window::run( Player& player ) {
		m_player = &player;

		// the first picture is there before the window is.
		m_start     = seconds_now( );
		m_last_draw = m_start;
		draw( );
		keep_above( );
		ShowWindow( m_window, SW_SHOWNOACTIVATE );
		player.sound( ).start( );

		double looked = 0.0;

		while( !m_over ) {
			// the screen takes the next picture, a message came, or it is time to look around.
			const DWORD woken = MsgWaitForMultipleObjects( 1, &m_next_draw, FALSE, look_ms, QS_ALLINPUT );

			MSG received{ };
			while( PeekMessageW( &received, nullptr, 0, 0, PM_REMOVE ) )
				DispatchMessageW( &received );

			if( m_over )
				break;

			if( woken == WAIT_OBJECT_0 )
				m_numbers.m_composed = true;

			// a screen that never asks (a desktop that isn't shown) gets its pictures by the clock.
			if( woken != WAIT_OBJECT_0 + 1 )
				draw( );

			// the game's new window has to be found before it shows.
			const double now = seconds_now( );
			if( m_owner && ( now - looked ) * 1000.0 < look_ms )
				continue;

			looked = now;
			follow_game( );
			keep_above( );

			if( game_ended( ) || now - m_start > give_up_seconds )
				m_over = true;
		}

		hide( );
		keep_place( );

		// the sound rings on over the menu.
		const double silent = seconds_now( ) + ring_seconds;
		while( !game_ended( ) && player.sound( ).playing( ) && seconds_now( ) < silent )
			Sleep( look_ms );
	}

	float Window::opacity( double now ) const {
		return static_cast< float >( std::min( 1.0, ( now - m_start ) / fade_seconds ) );
	}

	void Window::draw( ) {
		const double now = seconds_now( );
		hold( now );

		const double due    = ( now - m_start ) * pictures_per_second;
		const auto   number = picture_to_show( m_number, due );

		const picture_t* const picture = m_player->take( number );
		if( !picture ) {
			m_over = true;
			return;
		}

		// a faster screen gets the same picture again: it asks for the next one only after it got one.
		const double since  = now - m_last_draw;
		m_numbers.m_longest = std::max( m_numbers.m_longest, since * 1000.0 );
		m_last_draw         = now;

		if( picture->m_step.m_number != m_number ) {
			m_numbers.m_skipped += picture->m_step.m_number - m_number - 1;
			++m_numbers.m_shown;
			m_number = picture->m_step.m_number;

			if( picture->m_step.m_part == part_t::fall )
				m_numbers.m_left = m_number + 1;
		}

		draw_picture( *picture, opacity( now ) * left_of( picture->m_step ) );
		place_caption( );
		if( m_caption.show( caption_shown( picture->m_step, m_caption_time ) ) )
			m_composition->Commit( );

		place_question( );
		show_question( since );
	}

	void Window::draw_picture( const picture_t& picture, float shown ) {
		ComPtr< ID3D11Texture2D >        back;
		ComPtr< ID3D11RenderTargetView > target;
		if( FAILED( m_swap_chain->GetBuffer( 0, IID_PPV_ARGS( &back ) ) ) ||
		    FAILED( m_device->CreateRenderTargetView( back.Get( ), nullptr, &target ) ) )
			return;

		D3D11_TEXTURE2D_DESC size{ };
		back->GetDesc( &size );
		const auto across = static_cast< float >( size.Width );
		const auto down   = static_cast< float >( size.Height );

		// the picture fills the window, whatever its shape: what is too much is cut off on both sides.
		const float scale = std::max( across / picture_width, down / picture_height );

		constants_t constants{ };
		constants.m_shown     = shown;
		constants.m_with_hole = picture.m_step.m_part == part_t::hit ? 1.0f : 0.0f;
		constants.m_left      = ( across - scale * picture_width ) / 2.0f;
		constants.m_top       = ( down - scale * picture_height ) / 2.0f;
		constants.m_scale     = scale;
		m_context->UpdateSubresource( m_constants.Get( ), 0, nullptr, &constants, 0, 0 );

		const D3D11_VIEWPORT            viewport{ 0.0f, 0.0f, across, down, 0.0f, 1.0f };
		ID3D11ShaderResourceView* const planes[]{ picture.m_luma.Get( ), picture.m_chroma.Get( ) };

		m_context->OMSetRenderTargets( 1, target.GetAddressOf( ), nullptr );
		m_context->RSSetViewports( 1, &viewport );
		m_context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
		m_context->VSSetShader( m_vertex_shader.Get( ), nullptr, 0 );
		m_context->PSSetShader( m_pixel_shader.Get( ), nullptr, 0 );
		m_context->PSSetConstantBuffers( 0, 1, m_constants.GetAddressOf( ) );
		m_context->PSSetSamplers( 0, 1, m_sampler.GetAddressOf( ) );
		m_context->PSSetShaderResources( 0, 2, planes );
		m_context->Draw( 3, 0 );

		m_swap_chain->Present( 1, 0 );
	}

	// -- where it is --

	// over the game's window when that is there (a restart), where the last game's was, or over the first monitor.
	RECT Window::first_place( ) {
		game_windows_t windows{ m_options.m_game, nullptr, nullptr };
		EnumWindows( &check_window, reinterpret_cast< LPARAM >( &windows ) );
		if( windows.m_game )
			return inside_of( windows.m_game );

		RECT  rect{ };
		FILE* file{ };
		if( _wfopen_s( &file, m_options.m_place_file.c_str( ), L"r" ) == 0 && file ) {
			int        fills{ };
			const int  read = fscanf_s( file, "%ld %ld %ld %ld %d", &rect.left, &rect.top, &rect.right, &rect.bottom, &fills );
			const bool seen = MonitorFromRect( &rect, MONITOR_DEFAULTTONULL ) != nullptr;
			std::fclose( file );

			// a fullscreen game's display mode may be another one than the desktop's.
			m_fills_monitor = fills != 0;
			if( read == 5 && seen && rect.right > rect.left && rect.bottom > rect.top )
				return m_fills_monitor ? monitor_of( rect ) : rect;
		}

		return { 0, 0, GetSystemMetrics( SM_CXSCREEN ), GetSystemMetrics( SM_CYSCREEN ) };
	}

	void Window::keep_place( ) const {
		FILE* file{ };
		if( IsRectEmpty( &m_game_rect ) || _wfopen_s( &file, m_options.m_place_file.c_str( ), L"w" ) != 0 || !file )
			return;

		std::fprintf( file, "%ld %ld %ld %ld %d\n", m_game_rect.left, m_game_rect.top, m_game_rect.right,
		              m_game_rect.bottom, m_fills_monitor ? 1 : 0 );
		std::fclose( file );
	}

	// over: it is gone, and what lies under it has the keyboard.
	void Window::hide( ) {
		if( GetForegroundWindow( ) == m_window && m_game_window )
			SetForegroundWindow( m_game_window );

		SetPropW( m_window, message::over_mark, m_window );
		ShowWindow( m_window, SW_HIDE );
		belong_to( nullptr );

		// they don't share a cursor any more, and Windows gives the game a new one, the loading cursor. it is asked for its
		// own, as when the mouse moves (os::keep_window_cursor).
		const auto over_window = MAKELPARAM( HTCLIENT, WM_MOUSEMOVE );
		if( m_game_window )
			PostMessageW( m_game_window, WM_SETCURSOR, reinterpret_cast< WPARAM >( m_game_window ), over_window );
	}

	// Windows keeps a window above its owner. a fullscreen game puts itself over every other window more than once as it
	// starts, and would show for a moment each time.
	void Window::belong_to( HWND owner ) {
		if( owner == m_owner )
			return;

		m_owner = owner;
		SetWindowLongPtrW( m_window, GWLP_HWNDPARENT, reinterpret_cast< LONG_PTR >( owner ) );
	}

	void Window::follow_game( ) {
		game_windows_t windows{ m_options.m_game, nullptr, nullptr };
		EnumWindows( &check_window, reinterpret_cast< LPARAM >( &windows ) );

		// the game asks or tells the player something: the film would hide it.
		if( windows.m_dialog ) {
			m_game_window = windows.m_dialog;
			m_over        = true;
			return;
		}

		m_game_window = windows.m_game;
		if( !m_game_leaves )
			belong_to( m_game_window );

		if( !m_game_window || !IsWindowVisible( m_game_window ) || IsIconic( m_game_window ) )
			return;

		// a window that is being made moves once or twice before it stands.
		const RECT rect    = inside_of( m_game_window );
		const RECT monitor = monitor_of( rect );
		const bool still   = EqualRect( &rect, &m_game_rect ) != FALSE;
		m_game_rect        = rect;
		m_fills_monitor    = EqualRect( &rect, &monitor ) != FALSE;

		RECT own{ };
		GetWindowRect( m_window, &own );
		if( still && !IsRectEmpty( &rect ) && !EqualRect( &rect, &own ) )
			place( rect );
	}

	void Window::place( const RECT& rect ) {
		SetWindowPos( m_window, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
		              SWP_NOZORDER | SWP_NOACTIVATE );
	}

	// whether the player looks at the game, or at what they started it from while it has no window yet.
	bool Window::game_in_front( ) {
		const HWND front = GetForegroundWindow( );

		// the film has the keyboard, for the next game: a key that was pressed takes that game's permission away.
		if( front == m_window ) {
			AllowSetForegroundWindow( m_options.m_game );
			return true;
		}

		if( !front )
			return true;

		if( process_of( front ) == m_options.m_game ) {
			m_first_front = nullptr;
			return true;
		}

		return front == m_first_front;
	}

	// over every window while the game is in front, or lies over them all itself. the player may go to another program
	// meanwhile: then it is right above the game's window, below the others.
	void Window::keep_above( ) {
		const bool above = game_in_front( ) || ( GetWindowLongPtrW( m_owner, GWL_EXSTYLE ) & WS_EX_TOPMOST ) != 0;
		if( !above && !m_above )
			return;

		m_above              = above;
		constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
		if( above ) {
			SetWindowPos( m_window, HWND_TOPMOST, 0, 0, 0, 0, flags );
			return;
		}

		const HWND over_game = m_game_window ? GetWindow( m_game_window, GW_HWNDPREV ) : nullptr;
		SetWindowPos( m_window, HWND_NOTOPMOST, 0, 0, 0, 0, flags );
		SetWindowPos( m_window, over_game && over_game != m_window ? over_game : GetForegroundWindow( ), 0, 0, 0, 0,
		              flags );
	}

	// -- the player and the game --

	LRESULT CALLBACK Window::procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
		if( message == WM_NCCREATE ) {
			auto* const created = static_cast< Window* >( reinterpret_cast< CREATESTRUCTW* >( lparam )->lpCreateParams );
			created->m_window   = window;
			SetWindowLongPtrW( window, GWLP_USERDATA, reinterpret_cast< LONG_PTR >( created ) );
		}

		auto* const self = reinterpret_cast< Window* >( GetWindowLongPtrW( window, GWLP_USERDATA ) );
		return self ? self->answer( message, wparam, lparam ) : DefWindowProcW( window, message, wparam, lparam );
	}

	LRESULT Window::answer( UINT message, WPARAM wparam, LPARAM lparam ) {
		if( answer_player( message, wparam, lparam ) )
			return 0;

		switch( message ) {
		case message::game:
			// the keyboard goes on to the new game.
			m_game_leaves = false;
			watch( static_cast< DWORD >( wparam ) );
			AllowSetForegroundWindow( static_cast< DWORD >( wparam ) );
			return 1;
		case message::covers:
			return covers( ) ? 1 : 0;
		case message::nearly:
			m_player->set_progress( progress_t::nearly );
			return 1;
		case message::ready:
			return ready( );
		case message::choice:
			return m_question.answered( ) ? static_cast< LRESULT >( m_question.answer( ) ) + 1 : 0;
		case message::close:
			m_over = true;
			hide( );
			return 1;
		case WM_COPYDATA: {
			const auto& said = *reinterpret_cast< const COPYDATASTRUCT* >( lparam );
			if( said.dwData != message::text || said.cbData > message::most_text )
				return 0;

			say( said.cbData > 0 ? std::string{ static_cast< const char* >( said.lpData ), said.cbData } : std::string{ } );
			return 1;
		}
		case WM_DISPLAYCHANGE:
			// a fullscreen game took its display mode, or gave the desktop's back.
			if( m_fills_monitor ) {
				RECT own{ };
				GetWindowRect( m_window, &own );
				place( monitor_of( own ) );
			}

			return 0;
		case WM_SIZE:
			fit( );
			return 0;
		case WM_MOUSEACTIVATE:
			return m_question.open( ) ? MA_ACTIVATE : MA_NOACTIVATE;
		case WM_CLOSE:
			return 0;
		default:
			return DefWindowProcW( m_window, message, wparam, lparam );
		}
	}

	void Window::watch( DWORD process ) {
		if( m_game_process )
			CloseHandle( m_game_process );

		m_options.m_game = process;
		m_game_process   = OpenProcess( SYNCHRONIZE, FALSE, process );
	}

	bool Window::game_ended( ) const {
		return !m_game_process || WaitForSingleObject( m_game_process, 0 ) == WAIT_OBJECT_0;
	}

	// whether nothing below it can be seen any more. a restart waits for that: its game then hands the keyboard to the
	// film, and the film to the next game. not before, since a fullscreen game minimises.
	bool Window::covers( ) {
		if( !m_player || seconds_now( ) - m_start < fade_seconds )
			return false;

		// it would minimise and end with this game's window.
		m_game_leaves = true;
		belong_to( nullptr );

		if( process_of( GetForegroundWindow( ) ) == m_options.m_game )
			SetForegroundWindow( m_window );

		return true;
	}

	// what the film covers is ready. the milliseconds until it can be seen.
	std::int32_t Window::ready( ) {
		m_player->set_progress( progress_t::ready );

		const double through = m_start + static_cast< double >( m_player->through( ) ) / pictures_per_second;
		return std::max( 1, static_cast< std::int32_t >( ( through - seconds_now( ) ) * 1000.0 ) );
	}
}
