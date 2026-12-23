#pragma once

#include "cm_maps.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the chamber pictures behind the menus. A chamber's blurred picture (scripts/chamber_images.py)
// fills the screen behind a screen's content; two layers crossfade when the chamber changes, and on
// the main menu they drift and cycle. A screen binds it to its model, puts theme/backdrop.rcss's
// markup first in its body and calls tick from its frame listener while it is open.
namespace p2sr {
	// where a chamber's picture is, as documents load it
	// ("/p2sr/theme/chambers/47458.jpg"); false and empty for a map without one.
	bool chamber_picture( const char* map, char* buffer, std::size_t size ) noexcept;

	class ChamberBackdrop {
	public:
		// changes closer together than this show only the last one, so
		// scrolling through a list loads only the picture it stops at.
		static constexpr float settle_seconds{ 0.15f };

		// how long the main menu shows each picture before the next.
		static constexpr float slide_seconds{ 10.0f };

		// adds the layers' values to the screen's model: "backdrop_front" and the others.
		bool bind( Ui& ui, ui_model_t model );

		// crossfades to the map's picture now, or to the plain background
		// for a map without one. true when the model needs publishing.
		bool show( const char* map );

		// the same for a list's selection: a change right after another
		// waits until they settle, so scrolling loads only the picture it
		// stops at. selecting what already shows or waits does nothing.
		bool select( const char* map );

		// the main menu: every chamber in an order shuffled from seed, the
		// first one first when it has a picture. cycle moves on every
		// slide_seconds and lets each picture drift; without it the first
		// picture stays still. true: publish.
		bool start_slideshow( const char* first, std::uint32_t seed, bool cycle );

		// ends the slideshow and the drift (the screen closes). true: publish.
		bool stop( );

		// seconds since the last frame; true when the model needs publishing.
		bool tick( float seconds );

		// the map whose picture shows, empty for none.
		const char* map( ) const noexcept {
			return m_map;
		}

		bool cycling( ) const noexcept {
			return m_cycling;
		}

		// the layer in front and a layer's decorator, for the tests.
		std::int32_t front( ) const noexcept {
			return m_front;
		}

		const char* decorator( std::int32_t layer ) const noexcept {
			return m_layers[ layer == 0 ? 0 : 1 ].m_decorator;
		}

		std::int32_t motion( std::int32_t layer ) const noexcept {
			return m_layers[ layer == 0 ? 0 : 1 ].m_motion;
		}

	private:
		struct layer_t {
			char         m_decorator[ 80 ];  // its picture, or "none"
			char         m_name[ 48 ];       // its chamber's name
			std::int32_t m_motion;           // 0 still, 1 or 2: one of its two drifts
		};

		// puts map on the back layer and brings it to the front; false when
		// it already shows, unless force.
		bool        apply( const char* map, bool force );
		const char* next_slide( ) noexcept;
		void        shuffle( std::uint32_t seed ) noexcept;
		void        lead_with( const char* map ) noexcept;

		// bound values.
		std::array< layer_t, 2 > m_layers{ { { "none", "", 0 }, { "none", "", 0 } } };
		std::int32_t             m_front{ };     // the layer shown, 0 or 1
		bool                     m_pictured{ };  // it has a picture, so the shade over it shows

		// the map shown, and the one selected that waits until the selection settles.
		char  m_map[ 64 ]{ };
		char  m_pending[ 64 ]{ };
		bool  m_has_pending{ };
		float m_quiet{ settle_seconds };  // since the selection last changed

		// the slideshow: indexes into cm_maps.
		std::array< std::uint8_t, cm_map_count > m_order{ };
		std::size_t                              m_next{ };
		float                                    m_slide{ };
		bool                                     m_cycling{ };
	};
}
