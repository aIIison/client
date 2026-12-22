#pragma once

#include "cm_maps.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the chamber pictures behind the menus (#228). A chamber's picture, blurred
// when it was made (scripts/chamber_images.py, src/ui/theme/chambers/), fills
// the screen behind a screen's content and fades into the theme. Two layers
// crossfade when the chamber changes; on the main menu they also drift slowly
// and cycle through every chamber. A screen binds the backdrop to its model,
// puts the markup from theme/backdrop.rcss first in its body and calls tick
// from its frame listener while it is open. Everything on the game thread.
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

		// the layers' values: "backdrop_a" and "backdrop_b" (each layer's
		// decorator: its picture, or none), "backdrop_front" (the layer shown,
		// 0 or 1), "backdrop_name_a" and "backdrop_name_b" (its chamber's
		// name) and "backdrop_motion_a" and "backdrop_motion_b" (0 still, 1
		// or 2: one of the layer's two drifts) and "backdrop_pictured" (the
		// front layer has a picture, so the shade over it shows).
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
			char         m_decorator[ 80 ];
			char         m_name[ 48 ];
			std::int32_t m_motion;
		};

		// puts map on the back layer and brings it to the front; false when
		// it already shows, unless force.
		bool        apply( const char* map, bool force );
		const char* next_slide( ) noexcept;

		std::array< layer_t, 2 > m_layers{ { { "none", "", 0 }, { "none", "", 0 } } };
		std::int32_t             m_front{ };
		bool                     m_pictured{ };
		char                     m_map[ 64 ]{ };
		char                     m_pending[ 64 ]{ };
		bool                     m_has_pending{ };
		float                    m_quiet{ settle_seconds };  // since the selection last changed

		// the slideshow: indexes into cm_maps.
		std::array< std::uint8_t, cm_map_count > m_order{ };
		std::size_t                              m_next{ };
		float                                    m_slide{ };
		bool                                     m_cycling{ };
	};
}
