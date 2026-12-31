#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace Rml {
	class Context;
	class EventListener;
}

// the menus' sounds, made by the shared components, not the screens: a listener on the UI's RmlUi context hears hovers
// and clicks on any element with a click action, and the UI backend adds toasts and screens opening and closing. the
// game thread plays one Portal 2 stock UI sound a frame through the engine.
namespace p2sr {
	// in order of precedence: when several are asked for before the game
	// thread plays one, the first of them plays and the others are dropped,
	// so a click that opens a screen sounds like a click.
	enum class ui_sound_t : std::uint8_t {
		error,       // an error toast, a click on something greyed
		success,     // a success toast (saved, imported)
		back,        // back, close, cancel, leave
		toggle_on,   // a switch turned on
		toggle_off,  // a switch turned off
		click,       // any other click: confirm, pick, open
		step,        // a number's - or +, a step through values
		open,        // a screen opened by a key, not by a click
		close,       // a screen closed by a key (Esc)
		hover,       // the pointer reached something clickable
	};

	inline constexpr std::size_t ui_sound_count{ 10 };

	// the stock Portal 2 UI sound a kind plays, under sound/ in the game's
	// own files ("ui/menu_focus.wav").
	const char* ui_sound_file( ui_sound_t sound ) noexcept;

	// its name for logs: "hover", "toggle_on".
	const char* ui_sound_name( ui_sound_t sound ) noexcept;

	// what a click on an element with this click action sounds like
	// ("back()", "step(row.id, 1)", "action('close')"); toggle: the element
	// is a switch or holds one, on: that switch is on before the click.
	ui_sound_t click_sound( const char* action, bool toggle, bool on ) noexcept;

	// the sound that plays from a set of asked-for sounds (bit n for
	// ui_sound_t n): the first in precedence. false for none.
	bool first_sound( std::uint32_t pending, ui_sound_t& sound ) noexcept;

	// their settings (settings/menu_sounds.h), which the startup film reads before there is a client.
	inline constexpr const char* menu_sounds_setting{ "audio.menu_sounds" };
	inline constexpr const char* menu_volume_setting{ "audio.menu_sounds_volume" };
	inline constexpr float       default_menu_volume{ 0.8f };

	// hovers closer together than this make no sound, so sweeping the
	// pointer down a list doesn't rattle.
	inline constexpr double hover_interval{ 0.08 };

	// a screen's opening or closing sounds only when a key or button was
	// pressed this recently: a finished chamber's panel comes and goes on its
	// own, silently. a load's screens never sound (UiBackend::show_screen).
	inline constexpr double screen_input_window{ 0.5 };

	// and not this soon after another sound: the click or Back that opened
	// or closed it already made one.
	inline constexpr double screen_after_action{ 0.3 };

	class UiSounds {
	public:
		UiSounds( );
		~UiSounds( );
		UiSounds( const UiSounds& )            = delete;
		UiSounds& operator=( const UiSounds& ) = delete;

		// plays one sound: the client's goes to the engine, ui_sandbox's
		// to its log. game thread.
		using play_fn_t = void ( * )( void* context, ui_sound_t sound, const char* file, float volume );

		// game thread, before or while the UI runs; null plays nothing.
		void set_player( play_fn_t player, void* context ) noexcept {
			m_context.store( context, std::memory_order_relaxed );
			m_player.store( player, std::memory_order_release );
		}

		// Settings > Audio's "Menu sounds" and its volume (0 to 1). off, no
		// sound is asked for or played.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		void set_volume( float volume ) noexcept {
			m_volume.store( std::clamp( volume, 0.0f, 1.0f ), std::memory_order_relaxed );
		}

		float volume( ) const noexcept {
			return m_volume.load( std::memory_order_relaxed );
		}

		// asks for a sound, at now (ui_clock seconds); dropped by hover_interval, screen_input_window and
		// screen_after_action. the thread that runs the UI; lock-free.
		void request( ui_sound_t sound, double now ) noexcept;

		// a key or mouse button was pressed at now: the window thread.
		void note_press( double now ) noexcept {
			m_last_press.store( milliseconds( now ), std::memory_order_relaxed );
		}

		// game thread, once a frame: plays the sound asked for since, if
		// any. one relaxed load while none was.
		void play_pending( );

		// hovers and clicks on the context's clickable elements ask for
		// sounds here. the thread that runs the UI, once per context; a
		// new context replaces the last (which RmlUi has shut down).
		void listen( Rml::Context* context );

	private:
		// ui_clock seconds as milliseconds plus one, so 0 means never.
		static std::uint32_t milliseconds( double seconds ) noexcept {
			return static_cast< std::uint32_t >( seconds * 1000.0 ) + 1;
		}

		// ui_sounds.cpp: the listener, render thread only.
		std::unique_ptr< Rml::EventListener > m_listener;

		std::atomic< std::uint32_t > m_pending{ };  // the sounds asked for: bit n for ui_sound_t n
		std::atomic_bool             m_enabled{ true };
		std::atomic< float >         m_volume{ 1.0f };
		std::atomic< play_fn_t >     m_player{ };
		std::atomic< void* >         m_context{ };

		// when, in ui_clock milliseconds plus one (0 for never): the last
		// hover, the last sound other than a screen's, and the last press.
		std::atomic< std::uint32_t > m_last_hover{ };
		std::atomic< std::uint32_t > m_last_action{ };
		std::atomic< std::uint32_t > m_last_press{ };
	};
}
