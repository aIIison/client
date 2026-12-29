#pragma once

#include "window.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

// a scripted pointer and keyboard for the client's screens, fed through the UI's own input path (UiBackend), never the
// OS's: p2sr_test_pointer (test mode only) drags in a screen as the mouse does, so a hidden game run needs nobody's
// mouse. steps run one after another, timed by the UI's clock.
namespace p2sr {
	// RmlUi's ease-in-out: slow off, fast through the middle, slow in.
	float ease_in_out( float t ) noexcept;

	// a key by name: a-z, 0-9, f1-f12, up, down, left, right, home, end,
	// page_up, page_down, insert, delete, backspace, tab, enter, escape,
	// space, shift, ctrl, alt, grave; key_t::unknown for none.
	os::key_t key_named( const std::string& name ) noexcept;

	// a modifier word (shift, ctrl, alt) added to modifiers as its
	// os::modifier_* bit; false for another word.
	bool add_modifier( const std::string& word, std::uint32_t& modifiers ) noexcept;

	struct test_pointer_step_t {
		enum class kind_t : std::uint8_t {
			glide,    // to m_x, m_y over m_seconds, eased (0: a jump)
			press,    // m_button down
			release,  // m_button up
			wait,     // m_seconds
			key,      // m_key down and up, with m_modifiers held
			type,     // m_text, a character every type_step seconds
			hide,     // the drawn cursor goes away
			rate,     // glides send m_rate moves a second from here on
		};

		kind_t        m_kind{ };
		float         m_x{ };
		float         m_y{ };
		double        m_seconds{ };
		std::int32_t  m_button{ };  // 0 left, 1 right, 2 middle
		os::key_t     m_key{ };
		std::uint32_t m_modifiers{ };  // os::modifier_* bits
		double        m_rate{ };       // moves a second, as a fast mouse sends them (0: one a frame)
		std::string   m_text;

		// glide to an element instead (m_screen not empty): the centre of the open screen's m_nth (from 0)
		// element whose click action is m_text (UiBackend::clickable_centre), found when the glide starts.
		std::string m_screen;
		std::size_t m_nth{ };
	};

	// clang-format off
	// adds the step these words name; click adds a press, a wait and a release. false with what's wrong
	// in error. an action is written without its spaces, and its #n counts from 1:
	//   glide <x> <y> [ms]    glide @<screen> <action>[#n] [ms]    press|release|click [right|middle]
	//   wait <ms>    key <name> [shift|ctrl|alt]    type <text>    hide    rate <moves a second>
	// clang-format on
	bool parse_test_pointer( const std::vector< std::string >& words, std::vector< test_pointer_step_t >& steps,
	                         std::string& error );

	class TestPointer {
	public:
		// seconds between two typed characters.
		static constexpr double type_step{ 0.06 };

		void add( test_pointer_step_t step );

		// an element target's centre in pixels; false when it isn't there.
		using resolve_fn_t = bool ( * )( void* context, const std::string& screen, const std::string& action,
		                                 std::size_t nth, float& x, float& y );

		// the events due at now (seconds, the UI's clock), in order, into
		// events; the steps that ended are done. resolve finds element
		// targets; a glide to one it can't find stays put and is counted.
		void advance( double now, std::vector< os::input_event_t >& events, resolve_fn_t resolve = nullptr,
		              void* context = nullptr );

		// glides whose element wasn't there.
		std::uint32_t misses( ) const noexcept {
			return m_misses;
		}

		// no step waiting or under way.
		bool idle( ) const noexcept {
			return m_steps.empty( );
		}

		// the drawn cursor: shown from the first move until a hide.
		bool shown( ) const noexcept {
			return m_shown;
		}

		float x( ) const noexcept {
			return m_x;
		}

		float y( ) const noexcept {
			return m_y;
		}

		bool down( ) const noexcept {
			return m_down;
		}

	private:
		void begin_step( double now );
		void find_target( test_pointer_step_t& step, resolve_fn_t resolve, void* context );
		bool run_step( const test_pointer_step_t& step, double elapsed, std::vector< os::input_event_t >& events );
		bool glide( const test_pointer_step_t& step, double elapsed, std::vector< os::input_event_t >& events );
		bool type( const test_pointer_step_t& step, double elapsed, std::vector< os::input_event_t >& events );
		void glide_to( const test_pointer_step_t& step, double seconds, std::vector< os::input_event_t >& events );
		void move_to( float x, float y, std::vector< os::input_event_t >& events );
		void press( const test_pointer_step_t& step, std::vector< os::input_event_t >& events );

		// the steps waiting, the one under way first.
		std::deque< test_pointer_step_t > m_steps;
		double                            m_started{ -1.0 };  // the front step's start; -1 before it starts
		std::size_t                       m_typed{ };         // type: characters sent
		double                            m_glided{ };        // glide: the seconds of it whose moves are sent
		double                            m_rate{ };          // the last rate step's
		std::uint32_t                     m_misses{ };

		// where the step under way started, and where the pointer is.
		float m_from_x{ };
		float m_from_y{ };
		float m_x{ };
		float m_y{ };
		bool  m_down{ };
		bool  m_shown{ };
	};
}
