#pragma once

#include <cstddef>
#include <cstdint>

// a long list's sections, followed as it scrolls. Put <scroll-spy> in the scrolling element, and give its children
// (the rows) spy-row="their index" and spy-section="the section's index" on a section's heading (-1 on other rows).
// It sends a "spy" event (ev.section) when the section in view changes. A new serial attribute scrolls the list
// instead: its section's heading to the top, its row (-1 for none) kept in view, smoothly unless it has instant.
// Hidden rows don't count, and nothing runs while the list is still.
namespace p2sr {
	// the section a scroll position shows, as an index into tops (each
	// section's heading top in the list's content, top to bottom): the last
	// one above a line a third down the view, or at the end of the list the
	// last one that shows, so short sections at the end are reached too. -1
	// when the list doesn't scroll or has no sections.
	std::int32_t spied_section( const float* tops, std::size_t count, float scroll_top, float view_height,
	                            float content_height ) noexcept;

	// the scroll top that puts a heading at the top, then moves on as far as
	// needed for a row (row_top to row_bottom, when there is one) to show
	// whole: kept within the list's range.
	float jump_top( float heading_top, bool row, float row_top, float row_bottom, float view_height,
	                float content_height ) noexcept;

	// what the element reports, update by update.
	class ScrollSpy {
	public:
		// unchanged updates after which a scroll that stopped short of its
		// target (the player took over) counts as over.
		static constexpr int settle_updates{ 3 };

		// a scroll to this top starts: reports wait until it settles, so the
		// section picked stays highlighted while the list passes others.
		void jump( float target ) noexcept;

		// one update while the list moves or a jump runs: its scroll top and
		// the section that shows (spied_section). the section to report, or
		// -1 for none. a jump that settles reports nothing.
		std::int32_t update( float scroll_top, std::int32_t section ) noexcept;

		bool jumping( ) const noexcept {
			return m_jumping;
		}

	private:
		// the jump that runs: where it goes, and its updates without a move.
		bool  m_jumping{ };
		float m_target{ };
		int   m_still{ };

		float        m_top{ -1.0f };
		std::int32_t m_reported{ -1 };
	};

	// makes <scroll-spy> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_scroll_spy_element( );
}
