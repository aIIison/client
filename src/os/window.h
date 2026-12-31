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
		grave,  // ` and ~, where the console key sits on most layouts

		// the other keys that type a sign, by what they type on a US keyboard.
		minus,
		equals,
		left_bracket,
		right_bracket,
		backslash,
		semicolon,
		apostrophe,
		comma,
		period,
		slash,

		// the number pad, while Num Lock is on for its digits.
		numpad_0,
		numpad_1,
		numpad_2,
		numpad_3,
		numpad_4,
		numpad_5,
		numpad_6,
		numpad_7,
		numpad_8,
		numpad_9,
		numpad_decimal,
		numpad_enter,
		numpad_add,
		numpad_subtract,
		numpad_multiply,
		numpad_divide,

		// the right-hand modifiers; shift, control and alt are the left ones.
		right_shift,
		right_control,
		right_alt,
		left_windows,
		right_windows,
		menu,

		caps_lock,
		num_lock,
		scroll_lock,
		pause,
		count
	};

	// modifier bits in input_event_t::m_modifiers.
	inline constexpr std::uint32_t modifier_control{ 1u << 0 };
	inline constexpr std::uint32_t modifier_shift{ 1u << 1 };
	inline constexpr std::uint32_t modifier_alt{ 1u << 2 };

	enum class input_kind_t : std::uint8_t {
		mouse_move,  // m_x, m_y: client-area pixels
		mouse_down,  // m_button: 0 left, 1 right, 2 middle, 3 and 4 the side buttons
		mouse_up,
		mouse_wheel,  // m_wheel: notches, positive away from the user
		key_down,     // m_key
		key_up,
		text,        // m_character: one UTF-32 code point typed
		focus_lost,  // the window lost focus; release anything held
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

	// events the game gets even when the listener consumed them. a release ends a key held in the map when a screen opens;
	// the engine drops it when it didn't see the press (docs/re/console.md, "Key releases"). the release of a mouse button
	// that it did see is each system's own work (docs/re/raw_mouse.md, "A button's release").
	inline bool always_reaches_game( input_kind_t kind ) noexcept {
		return kind == input_kind_t::focus_lost || kind == input_kind_t::key_up;
	}

	// route a window's mouse and keyboard input through listener first. window is the native handle the
	// renderer reports: an HWND on Windows, the SDL_Window* DXVK-native was given on Linux. one window at a
	// time; false when the window is invalid, already subscribed, or input can't be intercepted on this OS yet.
	bool subscribe_window_input( void* window, input_fn_t listener, void* context ) noexcept;

	// stop routing; safe to call when not subscribed. if something else
	// replaced the window's handler after us, ours stays in place but passes
	// everything through, so the chain is never broken.
	void unsubscribe_window_input( ) noexcept;

	// take the routing out of the window's chain, then put it back first: around DXVK's change
	// into or out of exclusive fullscreen (docs/re/renderer.md, "Present, Reset"). safe
	// when not subscribed; nothing to do on Linux (SDL's event filter).
	void suspend_window_input( ) noexcept;
	void resume_window_input( ) noexcept;

	// for Windows: the game's window has no cursor of its own, and the game sets one only when it wants another. so when
	// Windows takes it away for the loading cursor, that stays. from now on the window has the one that cursor points to
	// (a null HCURSOR is none) whenever Windows asks. null ends that. nothing to do on Linux.
	void keep_window_cursor( void* const* cursor ) noexcept;

	// for Linux, once a frame on the game thread: an ordinary window that was borderless or fullscreen goes back where it
	// was before (docs/re/window_place.md).
	void keep_window_place( void* window ) noexcept;

	// the window's client area in pixels; false for an invalid window.
	bool window_client_size( void* window, std::int32_t& width, std::int32_t& height ) noexcept;

	// give the window the client's icon (app_icon.h) in its title bar and
	// the taskbar; false when the window is invalid or the icon couldn't be
	// set. Only the running window changes, never a game file.
	bool set_window_icon( void* window ) noexcept;

	// what post_letter_key sends: a press and its release, or one of them
	// (a key held, and the repeats a held key sends).
	enum class key_post_t : std::uint8_t {
		tap,
		press,
		release,
	};

	// the keys a game test can post, by their character, which is the key's code on both systems too: a letter
	// (a to z), Enter and Escape. and Mouse 4, which has no character: a number of ours.
	inline constexpr char mouse4_character{ 1 };
	inline constexpr char enter_character{ 13 };
	inline constexpr char escape_character{ 27 };

	constexpr bool postable_key( char key ) noexcept {
		const bool letter = key >= 'a' && key <= 'z';
		return letter || key == mouse4_character || key == enter_character || key == escape_character;
	}

	// for game tests only: a key posted to the window the way the keyboard or the mouse sends it, so a test shows a game
	// bind running without the user's keyboard, cursor or focus. false for an invalid window or another character.
	bool post_test_key( void* window, char key, key_post_t post = key_post_t::tap ) noexcept;

	// SDL2 owns the game's window on Linux and is read without its headers: these
	// take the raw bytes of an SDL_Event (56 in its stable ABI). they are portable,
	// so the tests run them on every OS.

	// the UI key for an SDL_Keycode; unknown for keys the UI doesn't use.
	key_t key_from_sdl( std::int32_t keycode ) noexcept;

	// the player's layout as SDL has it (keyboard_layout_sdl.h).
	struct sdl_layout_t;

	// one SDL_Event for window_id (0: any window) as up to capacity input events; returns how many. typed text gives
	// one per code point; other windows' events, and kinds the UI doesn't use, give none.
	int decode_sdl_event( const void* event, std::uint32_t window_id, const sdl_layout_t& layout, input_event_t* events,
	                      int capacity ) noexcept;
}
