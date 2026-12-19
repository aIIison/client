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

	// events the game gets even when the listener consumed them: focus
	// changes, and key releases. the engine hands a release only to whoever
	// took the key's press, so a key held in a map when a screen opens is let
	// go there (+forward ends), and a release of a key whose press a screen
	// took is ignored. that is how the game's own console lets go of held
	// keys (docs/re/console.md, "Key releases").
	inline bool always_reaches_game( input_kind_t kind ) noexcept {
		return kind == input_kind_t::focus_lost || kind == input_kind_t::key_up;
	}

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

	// take the routing out of the window's chain, then put it back first:
	// around a change that hooks or unhooks the window's handler itself.
	// DXVK hooks it on the way into exclusive fullscreen and, on the way
	// out, unhooks it only if its handler is still first; with ours above
	// it, DXVK's stays and hands every message to the default handler
	// instead of the game's, so the keyboard and Alt+F4 go dead (#1220).
	// The listener stays subscribed; nothing reaches it in between. Safe to
	// call when not subscribed; on Linux (SDL's event filter) nothing to do.
	void suspend_window_input( ) noexcept;
	void resume_window_input( ) noexcept;

	// the window's client area in pixels; false for an invalid window.
	bool window_client_size( void* window, std::int32_t& width, std::int32_t& height ) noexcept;

	// give the window the client's icon (app_icon.h) in its title bar and
	// the taskbar; false when the window is invalid or the icon couldn't be
	// set. Only the running window changes, never a game file.
	bool set_window_icon( void* window ) noexcept;

	// what post_letter_key sends: a press and its release, or one of them
	// (a key held, and the repeats a held key sends, #1400).
	enum class key_post_t : std::uint8_t {
		tap,
		press,
		release,
	};

	// for game tests only: a letter key's press and release (a to z) posted
	// to the window the way the keyboard sends them, so a test shows a game
	// bind running without the user's keyboard, cursor or focus (on Linux
	// as SDL key events pushed into the game's SDL queue, #440). false for
	// an invalid window or another character.
	bool post_letter_key( void* window, char letter, key_post_t post = key_post_t::tap ) noexcept;

	// SDL2, which owns the game's window on Linux, read without its headers:
	// these take the raw bytes of an SDL_Event (56 bytes in SDL2's stable
	// ABI). They are portable so the tests run them on every OS.

	// the UI key for an SDL_Keycode; unknown for keys the UI doesn't use.
	key_t key_from_sdl( std::int32_t keycode ) noexcept;

	// translates one SDL_Event for window_id (0: any window) into up to
	// capacity input events and returns how many; typed text gives one event
	// per code point. Events for other windows, and kinds the UI doesn't use,
	// give none.
	int decode_sdl_event( const void* event, std::uint32_t window_id, input_event_t* events, int capacity ) noexcept;
}
