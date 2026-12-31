#include "raw_input.h"

#include <windows.h>

#include <cstdio>
#include <iterator>
#include <thread>

namespace p2sr::os {
	namespace {
		// the mouse, as the game's input system registers it (docs/re/raw_mouse.md).
		constexpr USHORT usage_page_generic{ 1 };
		constexpr USHORT usage_mouse{ 2 };

		// how long start waits for the thread to hold the mouse.
		constexpr DWORD start_timeout_ms{ 2000 };

		constexpr wchar_t window_class[]{ L"p2sr_raw_input" };

		// the mouse's registration for this process, if it has one.
		bool registered_mouse( RAWINPUTDEVICE& found ) noexcept {
			RAWINPUTDEVICE devices[ 16 ]{ };
			UINT           count = static_cast< UINT >( std::size( devices ) );

			const UINT got = GetRegisteredRawInputDevices( devices, &count, sizeof( RAWINPUTDEVICE ) );
			if( got == static_cast< UINT >( -1 ) )
				return false;

			for( UINT index = 0; index < got; ++index ) {
				if( devices[ index ].usUsagePage == usage_page_generic && devices[ index ].usUsage == usage_mouse ) {
					found = devices[ index ];
					return true;
				}
			}

			return false;
		}

		bool held( int key ) noexcept {
			return ( GetAsyncKeyState( key ) & 0x8000 ) != 0;
		}

		// the MK_ flags of the buttons held now, as the legacy messages carry
		// them (GetAsyncKeyState reads the logical buttons, swapped or not).
		std::uint32_t held_buttons( ) noexcept {
			std::uint32_t buttons{ };

			if( held( VK_LBUTTON ) )
				buttons |= MK_LBUTTON;

			if( held( VK_RBUTTON ) )
				buttons |= MK_RBUTTON;

			if( held( VK_MBUTTON ) )
				buttons |= MK_MBUTTON;

			if( held( VK_XBUTTON1 ) )
				buttons |= MK_XBUTTON1;

			if( held( VK_XBUTTON2 ) )
				buttons |= MK_XBUTTON2;

			return buttons;
		}

		std::uint32_t held_modifiers( ) noexcept {
			std::uint32_t modifiers{ };

			if( held( VK_SHIFT ) )
				modifiers |= MK_SHIFT;

			if( held( VK_CONTROL ) )
				modifiers |= MK_CONTROL;

			return modifiers;
		}

		// raw_input.h names the SDK's values without its header.
		static_assert( legacy_mouse::mk_left == MK_LBUTTON && legacy_mouse::mk_right == MK_RBUTTON &&
		                   legacy_mouse::mk_middle == MK_MBUTTON && legacy_mouse::mk_x1 == MK_XBUTTON1 &&
		                   legacy_mouse::mk_x2 == MK_XBUTTON2 && legacy_mouse::mk_shift == MK_SHIFT &&
		                   legacy_mouse::mk_control == MK_CONTROL,
		               "the MK_ flags are the SDK's" );
		static_assert( legacy_mouse::left_down == WM_LBUTTONDOWN && legacy_mouse::x_double == WM_XBUTTONDBLCLK &&
		                   legacy_mouse::wheel == WM_MOUSEWHEEL && legacy_mouse::hwheel == WM_MOUSEHWHEEL,
		               "the legacy messages are the SDK's" );
		static_assert( raw_input::header_size == sizeof( RAWINPUTHEADER ) &&
		                   raw_input::mouse_size == sizeof( RAWMOUSE ) && raw_input::type_mouse == RIM_TYPEMOUSE,
		               "RAWINPUT is the SDK's" );
		static_assert( raw_input::left_down == RI_MOUSE_LEFT_BUTTON_DOWN && raw_input::x2_up == RI_MOUSE_BUTTON_5_UP &&
		                   raw_input::wheel == RI_MOUSE_WHEEL && raw_input::hwheel == RI_MOUSE_HWHEEL,
		               "the button flags are the SDK's" );
	}

	struct RawInputThread::impl_t {
		HWND            m_game{ };
		HWND            m_window{ };
		RawMouseDeltas* m_deltas{ };
		std::thread     m_thread;
		HANDLE          m_wake{ };     // auto-reset: the capture changed or a reclaim was asked
		HANDLE          m_pause{ };    // manual: stop registering, then say so
		HANDLE          m_paused{ };   // manual: the thread won't register again
		HANDLE          m_exit{ };     // manual: read what is left and end
		HANDLE          m_started{ };  // manual: start's answer is in m_start_ok
		bool            m_start_ok{ };
		const char*     m_problem{ };

		// the game's own registration, put back by stop.
		RAWINPUTDEVICE m_game_device{ };
		bool           m_game_registered{ };

		std::atomic_bool             m_capture{ };
		std::atomic_bool             m_legacy_off{ };
		std::atomic_bool             m_reclaim{ };
		std::atomic< std::uint64_t > m_reports{ };
		std::atomic< std::uint64_t > m_batches{ };
		std::atomic< std::uint64_t > m_reclaims{ };

		// the thread's own.
		bool                 m_foreground{ };
		bool                 m_pausing{ };
		std::uint32_t        m_header_size{ raw_input::header_size };
		LegacyMouse          m_legacy;
		legacy_mouse_rules_t m_rules{ };
		HWINEVENTHOOK        m_foreground_hook{ };

		// GetRawInputBuffer's records: a 4000 Hz mouse makes 4 a millisecond
		// and each is 48 bytes at most, so a read rarely needs a second pass.
		alignas( 8 ) std::uint8_t m_buffer[ 16384 ];

		static thread_local impl_t* m_current;

		~impl_t( ) {
			for( HANDLE event : { m_wake, m_pause, m_paused, m_exit, m_started } ) {
				if( event )
					CloseHandle( event );
			}
		}

		bool create_events( ) noexcept {
			m_wake    = CreateEventW( nullptr, FALSE, FALSE, nullptr );
			m_pause   = CreateEventW( nullptr, TRUE, FALSE, nullptr );
			m_paused  = CreateEventW( nullptr, TRUE, FALSE, nullptr );
			m_exit    = CreateEventW( nullptr, TRUE, FALSE, nullptr );
			m_started = CreateEventW( nullptr, TRUE, FALSE, nullptr );

			return m_wake && m_pause && m_paused && m_exit && m_started;
		}

		// the game's own registration, as it was: from then on its window
		// gets the mouse's raw input again, with legacy messages.
		void give_back( ) noexcept {
			const RAWINPUTDEVICE remove{ usage_page_generic, usage_mouse, RIDEV_REMOVE, nullptr };
			RegisterRawInputDevices( m_game_registered ? &m_game_device : &remove, 1, sizeof( RAWINPUTDEVICE ) );

			m_legacy_off.store( false, std::memory_order_relaxed );
		}

		bool register_mouse( bool legacy_off ) noexcept {
			const DWORD          flags = RIDEV_INPUTSINK | ( legacy_off ? RIDEV_NOLEGACY : 0 );
			const RAWINPUTDEVICE device{ usage_page_generic, usage_mouse, flags, m_window };

			return RegisterRawInputDevices( &device, 1, sizeof( device ) ) != FALSE;
		}

		// one batch's sums.
		struct batch_t {
			impl_t*       m_owner;
			bool          m_forward;  // Windows makes no legacy messages: they are posted here
			std::uint32_t m_x;
			std::uint32_t m_y;
			std::uint32_t m_reports;

			void operator( )( const raw_mouse_record_t& record ) noexcept {
				m_x += static_cast< std::uint32_t >( record.m_x );
				m_y += static_cast< std::uint32_t >( record.m_y );
				++m_reports;

				if( m_forward && record.m_button_flags )
					m_owner->post_legacy( record );
			}
		};

		// one batch of records: the deltas are summed and handed over at once.
		void process( const std::uint8_t* data, std::size_t size, std::uint32_t count, std::uint32_t header_size,
		              bool forward ) noexcept {
			batch_t batch{ };
			batch.m_owner   = this;
			batch.m_forward = forward;
			for_each_raw_mouse( data, size, count, header_size, batch );

			if( batch.m_x || batch.m_y )
				hand_over( static_cast< std::int32_t >( batch.m_x ), static_cast< std::int32_t >( batch.m_y ) );

			m_reports.fetch_add( batch.m_reports, std::memory_order_relaxed );
		}

		// movement counts only while the game's window is in front. Windows is asked
		// each time: the hook's last answer can be stale after an alt-tab back in.
		void hand_over( std::int32_t x, std::int32_t y ) noexcept {
			const bool front = game_in_front( );
			if( front )
				m_deltas->add( x, y );

			// the registration follows on the next wake.
			if( front != m_foreground ) {
				m_foreground = front;
				SetEvent( m_wake );
			}
		}

		bool game_in_front( ) const noexcept {
			return GetForegroundWindow( ) == m_game;
		}

		void post_legacy( const raw_mouse_record_t& record ) noexcept {
			POINT screen{ };
			GetCursorPos( &screen );
			POINT client = screen;
			ScreenToClient( m_game, &client );

			mouse_moment_t moment{ };
			moment.m_time_ms   = GetTickCount( );
			moment.m_x         = screen.x;
			moment.m_y         = screen.y;
			moment.m_modifiers = held_modifiers( );

			legacy_mouse_message_t messages[ legacy_mouse::max_per_report ];
			const std::size_t      count = m_legacy.translate( record, moment, m_rules, messages );

			for( std::size_t index = 0; index < count; ++index ) {
				// the wheels carry screen coordinates, the buttons client ones.
				const legacy_mouse_message_t& message = messages[ index ];

				const bool wheel = message.m_message == legacy_mouse::wheel ||
				                   message.m_message == legacy_mouse::hwheel;
				const POINT& at = wheel ? screen : client;
				PostMessageW( m_game, message.m_message, message.m_wparam, MAKELPARAM( at.x, at.y ) );
			}
		}

		// every report waiting, in as few reads as it takes.
		void drain( ) noexcept {
			const bool forward = m_legacy_off.load( std::memory_order_relaxed );
			bool       read{ };

			for( ;; ) {
				UINT size = sizeof( m_buffer );

				const UINT count = GetRawInputBuffer( reinterpret_cast< RAWINPUT* >( m_buffer ), &size,
				                                      sizeof( RAWINPUTHEADER ) );
				if( count == 0 || count == static_cast< UINT >( -1 ) )
					break;

				process( m_buffer, sizeof( m_buffer ), count, m_header_size, forward );
				read = true;
			}

			if( read )
				m_batches.fetch_add( 1, std::memory_order_relaxed );
		}

		// the game registered the mouse again: what is waiting is read first.
		void take_back( ) noexcept {
			RAWINPUTDEVICE current{ };
			if( registered_mouse( current ) && current.hwndTarget == m_window )
				return;

			drain( );

			if( register_mouse( m_legacy_off.load( std::memory_order_relaxed ) ) )
				m_reclaims.fetch_add( 1, std::memory_order_relaxed );
		}

		// what the legacy messages need, as it is when Windows stops making them.
		void read_rules( ) noexcept {
			m_rules.m_double_click_ms     = GetDoubleClickTime( );
			m_rules.m_double_click_width  = GetSystemMetrics( SM_CXDOUBLECLK );
			m_rules.m_double_click_height = GetSystemMetrics( SM_CYDOUBLECLK );
			m_rules.m_double_clicks       = ( GetClassLongW( m_game, GCL_STYLE ) & CS_DBLCLKS ) != 0;
			m_rules.m_swapped             = GetSystemMetrics( SM_SWAPBUTTON ) != 0;
			m_legacy.reset( held_buttons( ) );
		}

		// legacy messages off only while the game holds the mouse and its window has
		// the focus: a click on the window of a game in the background must still
		// reach it.
		void update_registration( ) noexcept {
			if( m_pausing )
				return;

			if( m_reclaim.exchange( false, std::memory_order_relaxed ) )
				take_back( );

			const bool off = m_capture.load( std::memory_order_relaxed ) && m_foreground;
			if( off == m_legacy_off.load( std::memory_order_relaxed ) )
				return;

			// what is waiting is read under the old registration first.
			drain( );

			if( off )
				read_rules( );

			if( register_mouse( off ) )
				m_legacy_off.store( off, std::memory_order_relaxed );
		}

		static void CALLBACK ForegroundChanged( HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD ) {
			impl_t* self = m_current;
			if( !self )
				return;

			self->m_foreground = self->game_in_front( );
			self->update_registration( );
		}

		static LRESULT CALLBACK WindowProc( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
			impl_t* self = m_current;

			// a WM_INPUT that reached the window procedure after all is read
			// on its own; DefWindowProc then frees it.
			if( message == WM_INPUT && self && self->m_window == window ) {
				RAWINPUT input{ };
				UINT     size = sizeof( input );

				const UINT got = GetRawInputData( reinterpret_cast< HRAWINPUT >( lparam ), RID_INPUT, &input, &size,
				                                  sizeof( RAWINPUTHEADER ) );
				if( got != static_cast< UINT >( -1 ) )
					self->process( reinterpret_cast< const std::uint8_t* >( &input ), sizeof( input ), 1,
					               raw_input::header_size, self->m_legacy_off.load( std::memory_order_relaxed ) );
			}

			return DefWindowProcW( window, message, wparam, lparam );
		}

		bool open( ) noexcept {
			m_current = this;
			SetThreadPriority( GetCurrentThread( ), THREAD_PRIORITY_TIME_CRITICAL );

			BOOL wow64{ };
			if( IsWow64Process( GetCurrentProcess( ), &wow64 ) && wow64 )
				m_header_size = raw_input::header_size_wow64;

			// its own message-only window gets the reports.
			WNDCLASSEXW window{ };
			window.cbSize        = sizeof( window );
			window.lpfnWndProc   = &WindowProc;
			window.hInstance     = GetModuleHandleW( nullptr );
			window.lpszClassName = window_class;

			if( !RegisterClassExW( &window ) && GetLastError( ) != ERROR_CLASS_ALREADY_EXISTS ) {
				m_problem = "its window class couldn't be registered";
				return false;
			}

			m_window = CreateWindowExW( 0, window_class, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, window.hInstance,
			                            nullptr );
			if( !m_window ) {
				m_problem = "its message-only window couldn't be made";
				return false;
			}

			if( !register_mouse( false ) ) {
				m_problem = "Windows refused its raw input registration";
				return false;
			}

			// told when another window comes to the front.
			m_foreground      = game_in_front( );
			m_foreground_hook = SetWinEventHook( EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
			                                     &ForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT );

			return true;
		}

		void close( ) noexcept {
			if( m_foreground_hook )
				UnhookWinEvent( m_foreground_hook );

			m_foreground_hook = nullptr;

			if( m_window )
				DestroyWindow( m_window );

			m_window  = nullptr;
			m_current = nullptr;
		}

		// the other messages: the foreground events, anything sent, and a
		// report that arrived after the read (its WM_INPUT is read on its own
		// in WindowProc, so nothing is counted twice or lost).
		bool pump( ) noexcept {
			MSG message{ };
			while( PeekMessageW( &message, nullptr, 0, 0, PM_REMOVE ) ) {
				if( message.message == WM_QUIT )
					return false;

				TranslateMessage( &message );
				DispatchMessageW( &message );
			}

			return true;
		}

		void run( ) noexcept {
			m_start_ok = open( );
			SetEvent( m_started );

			if( !m_start_ok ) {
				close( );
				return;
			}

			const HANDLE events[]{ m_pause, m_wake };

			for( ;; ) {
				const DWORD woke = MsgWaitForMultipleObjectsEx( 2, events, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE );
				if( woke == WAIT_OBJECT_0 )
					break;

				drain( );

				if( !pump( ) )
					break;

				if( woke == WAIT_OBJECT_0 + 1 )
					update_registration( );
			}

			// stop puts the game's registration back while the thread waits,
			// then lets it read what arrived before that and end.
			m_pausing = true;
			SetEvent( m_paused );
			WaitForSingleObject( m_exit, INFINITE );
			drain( );
			close( );
		}
	};

	thread_local RawInputThread::impl_t* RawInputThread::impl_t::m_current{ };

	RawInputThread::RawInputThread( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	RawInputThread::~RawInputThread( ) {
		stop( );
	}

	bool RawInputThread::start( void* game_window, RawMouseDeltas* deltas ) {
		stop( );
		m_impl = std::make_unique< impl_t >( );

		impl_t& impl = *m_impl;

		if( !game_window || !deltas ) {
			impl.m_problem = "the game has no window yet";
			return false;
		}

		if( !impl.create_events( ) ) {
			impl.m_problem = "its events couldn't be made";
			return false;
		}

		impl.m_game            = static_cast< HWND >( game_window );
		impl.m_deltas          = deltas;
		impl.m_game_registered = registered_mouse( impl.m_game_device );
		impl.m_thread          = std::thread{ &impl_t::run, &impl };

		const bool answered = WaitForSingleObject( impl.m_started, start_timeout_ms ) == WAIT_OBJECT_0;
		if( answered && impl.m_start_ok )
			return true;

		if( !answered )
			impl.m_problem = "its thread didn't start in time";

		SetEvent( impl.m_pause );
		SetEvent( impl.m_exit );
		impl.m_thread.join( );

		// a thread that took the mouse after all gives it back.
		if( impl.m_start_ok )
			impl.give_back( );

		impl.m_start_ok = false;
		return false;
	}

	void RawInputThread::stop( ) {
		if( !m_impl || !m_impl->m_thread.joinable( ) )
			return;

		// the thread stops registering, the game's registration comes back, and the
		// thread reads what is left.
		impl_t& impl = *m_impl;
		SetEvent( impl.m_pause );
		WaitForSingleObject( impl.m_paused, INFINITE );

		impl.give_back( );
		SetEvent( impl.m_exit );
		impl.m_thread.join( );
	}

	bool RawInputThread::running( ) const noexcept {
		return m_impl && m_impl->m_thread.joinable( ) && m_impl->m_start_ok &&
		       WaitForSingleObject( m_impl->m_paused, 0 ) != WAIT_OBJECT_0;
	}

	void RawInputThread::set_game_capture( bool captured ) noexcept {
		if( !m_impl || !m_impl->m_wake ||
		    m_impl->m_capture.exchange( captured, std::memory_order_relaxed ) == captured )
			return;

		SetEvent( m_impl->m_wake );
	}

	void RawInputThread::reclaim( ) noexcept {
		if( !m_impl || !m_impl->m_wake )
			return;

		m_impl->m_reclaim.store( true, std::memory_order_relaxed );
		SetEvent( m_impl->m_wake );
	}

	bool RawInputThread::legacy_off( ) const noexcept {
		return m_impl && m_impl->m_legacy_off.load( std::memory_order_relaxed );
	}

	std::uint64_t RawInputThread::reports( ) const noexcept {
		return m_impl ? m_impl->m_reports.load( std::memory_order_relaxed ) : 0;
	}

	std::uint64_t RawInputThread::batches( ) const noexcept {
		return m_impl ? m_impl->m_batches.load( std::memory_order_relaxed ) : 0;
	}

	const char* RawInputThread::problem( ) const noexcept {
		return m_impl ? m_impl->m_problem : nullptr;
	}

	// the last two: what the game had registered for the mouse when the thread started, and how often the thread
	// found the mouse registered to the game again (it had attached its window anew) and took it back.
	void RawInputThread::describe( char* out, std::size_t size ) const noexcept {
		const bool          registered = m_impl && m_impl->m_game_registered;
		const unsigned      flags      = registered ? m_impl->m_game_device.dwFlags : 0;
		const std::uint64_t reclaims   = m_impl ? m_impl->m_reclaims.load( std::memory_order_relaxed ) : 0;

		std::snprintf( out, size, "legacy %s, game had 0x%x%s, %llu reclaims", legacy_off( ) ? "off" : "on", flags,
		               registered ? "" : " (none)", static_cast< unsigned long long >( reclaims ) );
	}

	void* focused_sdl_window( bool& holds_mouse ) noexcept {
		holds_mouse = false;

		return nullptr;
	}

	const char* cursor_state( ) noexcept {
		const HCURSOR cursor = GetCursor( );
		if( !cursor )
			return ", Windows: none";

		if( cursor == LoadCursorA( nullptr, IDC_ARROW ) )
			return ", Windows: arrow";

		return cursor == LoadCursorA( nullptr, IDC_WAIT ) ? ", Windows: loading" : ", Windows: another";
	}
}
