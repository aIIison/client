#pragma once

#include <cstdint>

namespace p2sr::os {
	// the keys the UI understands, independent of the OS's key codes.
	enum class key_t : std::uint8_t {
		unknown,
		a,
		b,
		c,
		d,
		e,
		f,
		g,
		h,
		i,
		j,
		k,
		l,
		m,
		n,
		o,
		p,
		q,
		r,
		s,
		t,
		u,
		v,
		w,
		x,
		y,
		z,
		digit_0,
		digit_1,
		digit_2,
		digit_3,
		digit_4,
		digit_5,
		digit_6,
		digit_7,
		digit_8,
		digit_9,
		f1,
		f2,
		f3,
		f4,
		f5,
		f6,
		f7,
		f8,
		f9,
		f10,
		f11,
		f12,
		up,
		down,
		left,
		right,
		home,
		end,
		page_up,
		page_down,
		insert,
		delete_key,
		backspace,
		tab,
		enter,
		escape,
		space,
		shift,
		control,
		alt,
		count
	};

	// modifier bits in input_event_t::m_modifiers.
	inline constexpr std::uint32_t modifier_control{ 1u << 0 };
	inline constexpr std::uint32_t modifier_shift{ 1u << 1 };
	inline constexpr std::uint32_t modifier_alt{ 1u << 2 };

	enum class input_kind_t : std::uint8_t {
		mouse_move,   // m_x, m_y: client-area pixels
		mouse_down,   // m_button: 0 left, 1 right, 2 middle
		mouse_up,
		mouse_wheel,  // m_wheel: notches, positive away from the user
		key_down,     // m_key
		key_up,
		text,         // m_character: one UTF-32 code point typed
		focus_lost,   // the window lost focus; release anything held
	};

	// one input event from the game window, in a form the UI can use on
	// both OSes.
	struct input_event_t {
		input_kind_t  m_kind;
		key_t         m_key;
		std::int32_t  m_button;
		std::int32_t  m_x;
		std::int32_t  m_y;
		float         m_wheel;
		std::uint32_t m_modifiers;
		std::uint32_t m_character;
	};

	// return true to consume the event: the game never sees it. called on
	// the thread that owns the window, the game's main thread.
	using input_fn_t = bool ( * )( void* context, const input_event_t& event );

	// route a window's mouse and keyboard input through listener first. window
	// is the native handle the renderer reports: an HWND on Windows, the
	// SDL_Window* DXVK-native was given on Linux. one window at a time; false
	// when the window is invalid, already subscribed, or input can't be
	// intercepted on this OS yet.
	bool subscribe_window_input( void* window, input_fn_t listener, void* context ) noexcept;

	// stop routing; safe to call when not subscribed. if something else
	// replaced the window's handler after us, ours stays in place but passes
	// everything through, so the chain is never broken.
	void unsubscribe_window_input( ) noexcept;

	// the window's client area in pixels; false for an invalid window.
	bool window_client_size( void* window, std::int32_t& width, std::int32_t& height ) noexcept;
}
