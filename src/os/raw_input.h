#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

// the mouse's raw input on a thread of its own, so a 4000 Hz mouse doesn't cost the game thread
// thousands of messages a second (docs/re/raw_mouse.md). the decoding is plain code, so its tests
// run on every OS; each OS has a thread of its own (raw_input_windows.cpp, raw_input_linux.cpp).
namespace p2sr::os {

	// the parts of RAWINPUT the decoding reads, by the Windows SDK's values
	// (winuser.h), so this header needs no Windows headers.
	namespace raw_input {
		inline constexpr std::uint32_t type_mouse{ 0 };  // RIM_TYPEMOUSE

		// RAWINPUTHEADER is 16 bytes in a 32-bit process, but under WOW64
		// GetRawInputBuffer writes the 64-bit layout, whose header is 24
		// (its handle and WPARAM are 8 bytes each). GetRawInputData doesn't.
		inline constexpr std::uint32_t header_size{ 16 };
		inline constexpr std::uint32_t header_size_wow64{ 24 };

		inline constexpr std::uint32_t mouse_size{ 24 };  // RAWMOUSE

		// RAWMOUSE's usButtonFlags.
		inline constexpr std::uint16_t left_down{ 0x0001 };
		inline constexpr std::uint16_t left_up{ 0x0002 };
		inline constexpr std::uint16_t right_down{ 0x0004 };
		inline constexpr std::uint16_t right_up{ 0x0008 };
		inline constexpr std::uint16_t middle_down{ 0x0010 };
		inline constexpr std::uint16_t middle_up{ 0x0020 };
		inline constexpr std::uint16_t x1_down{ 0x0040 };
		inline constexpr std::uint16_t x1_up{ 0x0080 };
		inline constexpr std::uint16_t x2_down{ 0x0100 };
		inline constexpr std::uint16_t x2_up{ 0x0200 };
		inline constexpr std::uint16_t wheel{ 0x0400 };
		inline constexpr std::uint16_t hwheel{ 0x0800 };
	}

	// one mouse report, as the game's own WM_INPUT handler reads it: the
	// deltas whatever usFlags says (the handler doesn't look at them), and
	// the buttons and wheel only for the legacy messages below.
	struct raw_mouse_record_t {
		std::int32_t  m_x;
		std::int32_t  m_y;
		std::uint16_t m_button_flags;
		std::int16_t  m_button_data;  // the wheel's delta while wheel or hwheel is set
	};

	// calls visit( record ) for each mouse report among the count records of a GetRawInputBuffer
	// read, laid out with the given header size; other devices' records are stepped over. stops at
	// a record that doesn't fit. returns how many records were stepped through.
	template < typename visit_t >
	std::uint32_t for_each_raw_mouse( const std::uint8_t* data, std::size_t size, std::uint32_t count,
	                                  std::uint32_t header_size, visit_t&& visit ) noexcept {
		// NEXTRAWINPUTBLOCK: records start on pointer-size boundaries.
		const std::size_t align = header_size == raw_input::header_size_wow64 ? 8 : 4;
		std::size_t       offset{ };

		std::uint32_t index{ };
		for( ; index < count; ++index ) {
			if( !data || offset > size || size - offset < header_size )
				break;

			// the header starts with the device's type and the record's size.
			std::uint32_t type{ };
			std::uint32_t record_size{ };
			std::memcpy( &type, data + offset, sizeof( type ) );
			std::memcpy( &record_size, data + offset + 4, sizeof( record_size ) );

			if( record_size < header_size || record_size > size - offset )
				break;

			if( type == raw_input::type_mouse ) {
				if( record_size < header_size + raw_input::mouse_size )
					break;

				const std::uint8_t* mouse = data + offset + header_size;
				raw_mouse_record_t  record{ };
				std::memcpy( &record.m_button_flags, mouse + 4, sizeof( record.m_button_flags ) );
				std::memcpy( &record.m_button_data, mouse + 6, sizeof( record.m_button_data ) );
				std::memcpy( &record.m_x, mouse + 12, sizeof( record.m_x ) );
				std::memcpy( &record.m_y, mouse + 16, sizeof( record.m_y ) );
				visit( record );
			}

			offset += ( static_cast< std::size_t >( record_size ) + align - 1 ) & ~( align - 1 );
		}

		return index;
	}

	// how far one of XInput 2's raw motion reports moved the mouse.
	struct raw_motion_t {
		std::int32_t m_x;
		std::int32_t m_y;
	};

	// reads such a report as SDL does: its first two axes, in whole counts. values holds one number for each bit
	// set in mask, in the bits' order.
	inline raw_motion_t read_raw_motion( const std::uint8_t* mask, int mask_size, const double* values ) noexcept {
		const bool x = mask_size > 0 && ( mask[ 0 ] & 1 ) != 0;
		const bool y = mask_size > 0 && ( mask[ 0 ] & 2 ) != 0;

		raw_motion_t moved{ };

		if( x )
			moved.m_x = static_cast< std::int32_t >( values[ 0 ] );

		if( y )
			moved.m_y = static_cast< std::int32_t >( values[ x ? 1 : 0 ] );

		return moved;
	}

	// the summed deltas, x and y packed in one word so a reader takes both
	// halves of the same reports. the sums wrap as the game's own int sums
	// do. any thread; lock-free.
	class RawMouseDeltas {
	public:
		void add( std::int32_t x, std::int32_t y ) noexcept {
			std::uint64_t packed = m_packed.load( std::memory_order_relaxed );

			for( ;; ) {
				const std::uint32_t sum_x = static_cast< std::uint32_t >( packed ) + static_cast< std::uint32_t >( x );
				const std::uint32_t sum_y = static_cast< std::uint32_t >( packed >> 32 ) +
				                            static_cast< std::uint32_t >( y );
				const std::uint64_t sums = ( static_cast< std::uint64_t >( sum_y ) << 32 ) | sum_x;

				if( m_packed.compare_exchange_weak( packed, sums, std::memory_order_acq_rel,
				                                    std::memory_order_relaxed ) )
					return;
			}
		}

		// everything added since the last take, then zero.
		void take( std::int32_t& x, std::int32_t& y ) noexcept {
			const std::uint64_t packed = m_packed.exchange( 0, std::memory_order_acq_rel );
			x                          = static_cast< std::int32_t >( static_cast< std::uint32_t >( packed ) );
			y                          = static_cast< std::int32_t >( static_cast< std::uint32_t >( packed >> 32 ) );
		}

	private:
		std::atomic< std::uint64_t > m_packed{ };
	};

	// the legacy messages a mouse report makes, by the Windows SDK's values.
	namespace legacy_mouse {
		inline constexpr std::uint32_t mouse_move{ 0x0200 };  // WM_MOUSEMOVE
		inline constexpr std::uint32_t left_down{ 0x0201 };
		inline constexpr std::uint32_t left_up{ 0x0202 };
		inline constexpr std::uint32_t left_double{ 0x0203 };
		inline constexpr std::uint32_t right_down{ 0x0204 };
		inline constexpr std::uint32_t right_up{ 0x0205 };
		inline constexpr std::uint32_t right_double{ 0x0206 };
		inline constexpr std::uint32_t middle_down{ 0x0207 };
		inline constexpr std::uint32_t middle_up{ 0x0208 };
		inline constexpr std::uint32_t middle_double{ 0x0209 };
		inline constexpr std::uint32_t wheel{ 0x020a };  // WM_MOUSEWHEEL
		inline constexpr std::uint32_t x_down{ 0x020b };
		inline constexpr std::uint32_t x_up{ 0x020c };
		inline constexpr std::uint32_t x_double{ 0x020d };
		inline constexpr std::uint32_t hwheel{ 0x020e };  // WM_MOUSEHWHEEL

		// the MK_ flags in their wParam.
		inline constexpr std::uint32_t mk_left{ 0x0001 };
		inline constexpr std::uint32_t mk_right{ 0x0002 };
		inline constexpr std::uint32_t mk_shift{ 0x0004 };
		inline constexpr std::uint32_t mk_control{ 0x0008 };
		inline constexpr std::uint32_t mk_middle{ 0x0010 };
		inline constexpr std::uint32_t mk_x1{ 0x0020 };
		inline constexpr std::uint32_t mk_x2{ 0x0040 };
		inline constexpr std::uint32_t mk_buttons{ mk_left | mk_right | mk_middle | mk_x1 | mk_x2 };

		// the most messages one report makes: a press and a release of each
		// of five buttons, and both wheels.
		inline constexpr std::size_t max_per_report{ 12 };
	}

	// one legacy message: lParam is the cursor (client coordinates for the
	// buttons, screen coordinates for the wheels), which the sender adds.
	struct legacy_mouse_message_t {
		std::uint32_t m_message;
		std::uint32_t m_wparam;
	};

	// when and where a report came in.
	struct mouse_moment_t {
		std::uint32_t m_time_ms;  // GetTickCount's clock
		std::int32_t  m_x;        // the cursor
		std::int32_t  m_y;
		std::uint32_t m_modifiers;  // MK_SHIFT and MK_CONTROL as they are
	};

	// what Windows' double click depends on: its time and its box.
	struct legacy_mouse_rules_t {
		std::uint32_t m_double_click_ms;
		std::int32_t  m_double_click_width;
		std::int32_t  m_double_click_height;
		bool          m_double_clicks;  // the window's class has CS_DBLCLKS
		bool          m_swapped;        // SM_SWAPBUTTON: the left and right messages trade places
	};

	// the legacy button and wheel messages Windows would have made for raw reports, while the mouse is
	// registered with RIDEV_NOLEGACY and it makes none. it tracks the buttons held, which every message
	// carries, and the last press for double clicks. the thread's own state; not thread safe.
	class LegacyMouse {
	public:
		// start from the buttons held now (MK_ flags), with no last press.
		void reset( std::uint32_t buttons ) noexcept {
			m_buttons     = buttons & legacy_mouse::mk_buttons;
			m_last_button = no_button;
		}

		std::uint32_t buttons( ) const noexcept {
			return m_buttons;
		}

		// one report's messages in Windows' order: each button's press, then its
		// release, left to the second X button, then the wheel and the horizontal
		// wheel. out holds legacy_mouse::max_per_report; returns how many.
		std::size_t translate( const raw_mouse_record_t& record, const mouse_moment_t& moment,
		                       const legacy_mouse_rules_t& rules, legacy_mouse_message_t* out ) noexcept {
			std::size_t count{ };

			for( std::size_t button = 0; button < button_count; ++button ) {
				// swapped buttons: the left one's reports make right-button
				// messages and the other way round.
				const button_t& physical = buttons_table[ button ];
				const bool      swapped  = rules.m_swapped && button < 2;
				const button_t& logical  = swapped ? buttons_table[ 1 - button ] : physical;

				if( record.m_button_flags & physical.m_down ) {
					m_buttons |= logical.m_mk;
					out[ count++ ] = { press( button_index( logical ), moment, rules ),
					                   wparam( logical, moment.m_modifiers ) };
				}

				if( record.m_button_flags & physical.m_up ) {
					m_buttons &= ~logical.m_mk;
					out[ count++ ] = { logical.m_up_message, wparam( logical, moment.m_modifiers ) };
				}
			}

			if( record.m_button_flags & raw_input::wheel )
				out[ count++ ] = { legacy_mouse::wheel, wheel_wparam( record.m_button_data, moment.m_modifiers ) };

			if( record.m_button_flags & raw_input::hwheel )
				out[ count++ ] = { legacy_mouse::hwheel, wheel_wparam( record.m_button_data, moment.m_modifiers ) };

			return count;
		}

	private:
		struct button_t {
			std::uint16_t m_down;  // raw_input's flags
			std::uint16_t m_up;
			std::uint32_t m_mk;
			std::uint32_t m_down_message;
			std::uint32_t m_up_message;
			std::uint32_t m_double_message;
			std::uint32_t m_x_button;  // XBUTTON1 or XBUTTON2 in the high word, 0 for the others
		};

		static constexpr std::size_t button_count{ 5 };
		static constexpr std::size_t no_button{ button_count };

		// each row in button_t's order.
		static constexpr button_t buttons_table[ button_count ]{
		    { raw_input::left_down, raw_input::left_up, legacy_mouse::mk_left, legacy_mouse::left_down,
		      legacy_mouse::left_up, legacy_mouse::left_double, 0 },
		    { raw_input::right_down, raw_input::right_up, legacy_mouse::mk_right, legacy_mouse::right_down,
		      legacy_mouse::right_up, legacy_mouse::right_double, 0 },
		    { raw_input::middle_down, raw_input::middle_up, legacy_mouse::mk_middle, legacy_mouse::middle_down,
		      legacy_mouse::middle_up, legacy_mouse::middle_double, 0 },
		    { raw_input::x1_down, raw_input::x1_up, legacy_mouse::mk_x1, legacy_mouse::x_down, legacy_mouse::x_up,
		      legacy_mouse::x_double, 1 },
		    { raw_input::x2_down, raw_input::x2_up, legacy_mouse::mk_x2, legacy_mouse::x_down, legacy_mouse::x_up,
		      legacy_mouse::x_double, 2 },
		};

		static std::size_t button_index( const button_t& button ) noexcept {
			return static_cast< std::size_t >( &button - buttons_table );
		}

		std::uint32_t wparam( const button_t& button, std::uint32_t modifiers ) const noexcept {
			return ( button.m_x_button << 16 ) | m_buttons |
			       ( modifiers & ( legacy_mouse::mk_shift | legacy_mouse::mk_control ) );
		}

		std::uint32_t wheel_wparam( std::int16_t delta, std::uint32_t modifiers ) const noexcept {
			return ( static_cast< std::uint32_t >( static_cast< std::uint16_t >( delta ) ) << 16 ) | m_buttons |
			       ( modifiers & ( legacy_mouse::mk_shift | legacy_mouse::mk_control ) );
		}

		// the box around the last press. Windows leaves out its right and bottom edges.
		bool near_last_press( const mouse_moment_t& moment, const legacy_mouse_rules_t& rules ) const noexcept {
			const std::int32_t half_width  = rules.m_double_click_width / 2;
			const std::int32_t half_height = rules.m_double_click_height / 2;

			const bool in_width  = moment.m_x >= m_last_x - half_width && moment.m_x < m_last_x + half_width;
			const bool in_height = moment.m_y >= m_last_y - half_height && moment.m_y < m_last_y + half_height;

			return in_width && in_height;
		}

		// the press's message: a double click when it repeats the last press in time
		// and place. the press after a double click starts over.
		std::uint32_t press( std::size_t button, const mouse_moment_t& moment,
		                     const legacy_mouse_rules_t& rules ) noexcept {
			const button_t& pressed = buttons_table[ button ];
			const bool      in_time = moment.m_time_ms - m_last_time < rules.m_double_click_ms;

			const bool again = m_last_button == button && in_time && near_last_press( moment, rules );
			if( rules.m_double_clicks && again ) {
				m_last_button = no_button;
				return pressed.m_double_message;
			}

			m_last_button = button;
			m_last_time   = moment.m_time_ms;
			m_last_x      = moment.m_x;
			m_last_y      = moment.m_y;

			return pressed.m_down_message;
		}

		std::uint32_t m_buttons{ };
		std::size_t   m_last_button{ no_button };
		std::uint32_t m_last_time{ };
		std::int32_t  m_last_x{ };
		std::int32_t  m_last_y{ };
	};

	// the thread that owns the mouse's raw input (docs/re/raw_mouse.md). the deltas go to the RawMouseDeltas it was
	// given. on Windows it posts the button and wheel messages itself (LegacyMouse); on Linux SDL keeps those, and
	// the thread takes only the motion.
	class RawInputThread {
	public:
		RawInputThread( );
		~RawInputThread( );
		RawInputThread( const RawInputThread& )            = delete;
		RawInputThread& operator=( const RawInputThread& ) = delete;

		// start the thread for the game's window (Linux: its SDL_Window); on Windows it holds the
		// mouse from then on. false, changing nothing, when it can't (problem says why). game thread.
		bool start( void* game_window, RawMouseDeltas* deltas );

		// give the mouse's raw input back as the game registered it, then end
		// the thread; returns once it has ended and handed over every report
		// it read. game thread.
		void stop( );

		bool running( ) const noexcept;

		// whether the game holds the mouse for mouse look: in a level, the
		// cursor hidden and m_rawinput 1. told at every read of the input; the
		// thread acts on a change. game thread.
		void set_game_capture( bool captured ) noexcept;

		// the game's window gets no legacy mouse messages from Windows now; on
		// Linux, SDL no longer hears the mouse's motion.
		bool legacy_off( ) const noexcept;

		// reports read since start.
		std::uint64_t reports( ) const noexcept;

		// batches read since start: one wake reads every report waiting.
		std::uint64_t batches( ) const noexcept;

		// why the last start failed, or null.
		const char* problem( ) const noexcept;

		// how the mouse is shared with the game now, for p2sr_feature.
		void describe( char* out, std::size_t size ) const noexcept;

		// Windows: ask the thread to check its registration and take it back if
		// the game re-registered the mouse. any thread.
		void reclaim( ) noexcept;

	private:
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};

	// Linux: the game's window while it has the keyboard's focus, or null, and whether SDL holds the mouse for it:
	// the launcher asks for that while the game holds the mouse and m_rawinput is 1. always null on Windows, where the
	// input system knows both. game thread.
	void* focused_sdl_window( bool& holds_mouse ) noexcept;

	// what the system says about the game's cursor, to follow another text: ", Windows: arrow", or on Linux
	// ", SDL: visible, mouse free" and nothing before the game's window is there. game thread.
	const char* cursor_state( ) noexcept;
}
