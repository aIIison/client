#pragma once

#include "window.h"

#include <cstdint>
#include <string>
#include <vector>

// ui_sandbox --timeline <file>: scripted input for a --record run, fed through the UI's own input path, so a
// recording shows the screens in real use. parse_timeline, below, says what a file holds.
namespace p2sr::sandbox {
	struct timeline_step_t {
		enum class kind_t : std::uint8_t {
			move,
			glide,
			drag,
			press,
			release,
			click,
			wheel,
			key,
			type,
			probe,
		};

		std::int32_t  m_frame{ };
		kind_t        m_kind{ };
		std::int32_t  m_frames{ };  // glide and drag: how long
		float         m_x{ };       // a target in pixels
		float         m_y{ };
		std::string   m_screen;         // a target `@<screen> <name>`, or probe's screen
		std::string   m_name;           // its name, probe's action or the text typed
		std::int32_t  m_button{ };      // 0 left, 1 right, 2 middle
		float         m_wheel{ };       // notches
		os::key_t     m_key{ };         // key
		std::uint32_t m_modifiers{ };   // key and drag: os::modifier_* bits
		bool          m_press{ true };  // key: its press, its release or both
		bool          m_release{ true };
	};

	// clang-format off
	// one step per line, `#` or `//` starts a comment:
	//
	//   <frame> <step> [arguments]     frame 0 is the first recorded frame; +N is
	//                                  N frames after the line before
	//
	//   move <target>                  the pointer jumps there
	//   glide <frames> <target>        the pointer moves there, eased
	//   drag <frames> <target> [alt]   press, glide there, let go (alt held: the
	//                                  HUD editor's free drag)
	//   press|release|click [right|middle]
	//   wheel <notches>                at the pointer, positive away from the user
	//   key <name> [shift|ctrl|alt]    press and let go: a-z, 0-9, f1-f12, up, down,
	//                                  left, right, home, end, page_up, page_down,
	//                                  insert, delete, backspace, tab, enter,
	//                                  escape, space, grave; with down or up only
	//                                  that half (a held key and its repeats)
	//   type <text>                    the text, a character every 3 frames
	//   probe <screen> <action>        UiBackend::request_probe: clicks the
	//                                  element with that action without the pointer
	//
	// a target is `x y` in back buffer pixels, `@<screen> <action>` for the
	// centre of the open screen's element with that click action (a trailing *
	// matches by prefix, UiBackend::clickable_centre; `<action>#n` is the nth
	// element with it, as a list's rows share theirs), or what the sandbox's own
	// resolver knows (`@hud <element>`: the HUD editor's element). an action
	// with spaces in it, as `step(row.id, 1)`, is written without them (they
	// don't count).
	//
	// gives the steps of a timeline file's text, sorted by frame; false with the
	// line and what's wrong in error.
	// clang-format on
	bool parse_timeline( const std::string& text, std::vector< timeline_step_t >& steps, std::string& error );

	// plays a timeline: step( ) once per recorded frame hands over the input
	// events due then and keeps the pointer's position for the drawn cursor.
	class Timeline {
	public:
		// a target `@<screen> <name>` in pixels; false when it isn't there.
		using resolve_fn_t = bool ( * )( void* context, const std::string& screen, const std::string& name, float& x,
		                                 float& y );

		// probe: UiBackend::request_probe.
		using probe_fn_t = void ( * )( void* context, const std::string& screen, const std::string& action );

		bool load( const std::string& path, std::string& error );

		// the events of frame (0 the first recorded) into events, in order.
		void step( std::int32_t frame, resolve_fn_t resolve, probe_fn_t probe, void* context,
		           std::vector< os::input_event_t >& events );

		// whether any step moves the pointer: the recording draws a cursor then.
		bool moves_pointer( ) const noexcept;

		// the frame after the last step's last event.
		std::int32_t end_frame( ) const noexcept;

		float pointer_x( ) const noexcept {
			return m_x;
		}

		float pointer_y( ) const noexcept {
			return m_y;
		}

		bool pointer_down( ) const noexcept {
			return m_down;
		}

	private:
		// an event to send at a later frame: a click's or key's release, typed text.
		struct pending_t {
			std::int32_t      m_frame;
			os::input_event_t m_event;
		};

		void move_to( float x, float y, std::uint32_t modifiers, std::vector< os::input_event_t >& events );

		// the parts of step.
		void advance_glide( std::int32_t frame, std::vector< os::input_event_t >& events );
		void send_due( std::int32_t frame, std::vector< os::input_event_t >& events );
		void start_glide( const timeline_step_t& step, float x, float y, std::int32_t frame,
		                  std::vector< os::input_event_t >& events );
		void press( const timeline_step_t& step, std::int32_t frame, std::vector< os::input_event_t >& events );
		void press_key( const timeline_step_t& step, std::int32_t frame, std::vector< os::input_event_t >& events );
		void type_text( const timeline_step_t& step, std::int32_t frame );

		std::vector< timeline_step_t > m_steps;
		std::size_t                    m_next{ };
		std::vector< pending_t >       m_pending;

		// the glide or drag under way.
		std::int32_t  m_glide_from_frame{ -1 };
		std::int32_t  m_glide_frames{ };
		float         m_from_x{ };
		float         m_from_y{ };
		float         m_to_x{ };
		float         m_to_y{ };
		bool          m_dragging{ };
		std::uint32_t m_drag_modifiers{ };

		float m_x{ -1.0f };
		float m_y{ -1.0f };
		bool  m_down{ };
	};
}
