#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace Rml {
	class Element;
}

// ui_sandbox --jumps: finds what moves, resizes, appears or goes in a single frame, where everything should tween
// (docs/style.md, Motion). it clicks each switch of the screen in turn (or plays the --timeline given) and prints
// every element that jumped, with the click that did it. at the end it prints what a motion left behind on an element.
namespace p2sr::sandbox {
	class JumpCheck {
	public:
		// after each frame of the UI. clicks: whether it presses the screen's switches itself. false once every switch
		// was pressed and settled.
		bool frame( bool clicks );

		std::size_t jumps( ) const noexcept {
			return m_jumps;
		}

	private:
		// where an element is in its parent, how large it is and how much of it can be seen.
		struct place_t {
			std::string   m_name;
			std::string   m_parent_name;
			Rml::Element* m_parent{ };
			float         m_left{ };
			float         m_top{ };
			float         m_width{ };
			float         m_height{ };
			float         m_opacity{ };
			bool          m_drawn{ };
			bool          m_clipped{ };

			float left( ) const {
				return m_left;
			}

			float right( ) const {
				return m_left + m_width;
			}

			float top( ) const {
				return m_top;
			}

			float bottom( ) const {
				return m_top + m_height;
			}

			bool fills_space( ) const {
				return m_width >= 1.0f && m_height >= 1.0f;
			}
		};

		// the elements shown in one frame. they may be gone by now: only what is in place_t is read later.
		using places_t = std::unordered_map< Rml::Element*, place_t >;

		static void collect( Rml::Element& element, float opacity, places_t& places );
		static void collect_switches( Rml::Element& element, std::vector< Rml::Element* >& switches );

		void compare( );
		bool place_jumped( Rml::Element* element ) const;
		void report( const place_t& before, const place_t& now, const char* what );
		bool press_next( );
		bool settled( );
		void find_leftovers( Rml::Element& element );

		// the last four frames, the newest last: a jump is seen once the frame after it is known.
		std::array< places_t, 4 > m_places;

		int         m_frames{ };
		std::size_t m_next{ };   // the switch pressed next
		bool        m_again{ };  // it is pressed a second time, back to where it was
		bool        m_pressed_all{ };
		std::string m_pressed;  // the last one pressed
		double      m_pressed_at{ };
		std::size_t m_reported{ };  // jumps printed since
		std::size_t m_jumps{ };
	};
}
