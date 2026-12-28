#pragma once

#include "cm_maps.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the pictures behind the menus: a chamber's blurred picture, or one made at run time, fills the screen. two layers
// crossfade when it changes, and on the main menu they drift and cycle. a screen binds it to its model, puts
// theme/backdrop.rcss's markup first in its body and calls tick from its frame listener.
namespace p2sr {
	class GamePictures;

	// what shows for a map without a picture of its own: this chamber's, a calm one in greys and blues.
	inline constexpr const char* plain_chamber{ "sp_a4_tb_catch" };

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

		// crossfades to a picture now: a chamber's, by its map, or one made at run time, by its source
		// (ui_image_source). a map without one shows plain_chamber's, no map the plain background. true when the
		// model needs publishing.
		bool show( const char* picture );

		// the same for a list's selection: a change right after another
		// waits until they settle, so scrolling loads only the picture it
		// stops at. selecting what already shows or waits does nothing.
		bool select( const char* picture );

		// empties both layers at once, so the pictures made at run time can be removed. for a screen nobody sees.
		// true: publish.
		bool clear( );

		// the main menu: the game's own pictures, or without those every chamber in an order shuffled from seed, the
		// first one first when it has a picture. cycle moves on every slide_seconds and lets each picture drift; without
		// it the first picture stays still. true: publish.
		bool start_slideshow( const char* first, std::uint32_t seed, bool cycle, GamePictures* pictures = nullptr );

		// ends the slideshow and the drift (the screen closes). true: publish.
		bool stop( );

		// seconds since the last frame; true when the model needs publishing.
		bool tick( float seconds );

		// what shows: a chamber's map or a picture's source, empty for none.
		const char* shown( ) const noexcept {
			return m_shown;
		}

		// whether a layer has this picture, also while it fades out, or it is the next one.
		bool holds( const char* source ) const noexcept;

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
			char         m_picture[ 48 ];    // the file or source it loads; empty for none
			char         m_decorator[ 80 ];  // how the document draws it, or "none"
			std::int32_t m_motion;           // 0 still, 1 or 2: one of its two drifts
		};

		// puts the picture on the back layer and brings it to the front; false when
		// it already shows, unless force.
		bool        apply( const char* picture, bool force );
		const char* next_slide( );
		void        shuffle( std::uint32_t seed ) noexcept;
		void        lead_with( const char* map ) noexcept;

		// bound values.
		std::array< layer_t, 2 > m_layers{ { { "", "none", 0 }, { "", "none", 0 } } };
		std::int32_t             m_front{ };     // the layer shown, 0 or 1
		bool                     m_pictured{ };  // it has a picture, so the shade over it shows

		// what shows, and what was selected and waits until the selection settles.
		char  m_shown[ 64 ]{ };
		char  m_pending[ 64 ]{ };
		bool  m_has_pending{ };
		float m_quiet{ settle_seconds };  // since the selection last changed

		// the slideshow: the game's pictures, and indexes into cm_maps.
		GamePictures*                            m_pictures{ };
		std::array< std::uint8_t, cm_map_count > m_order{ };
		std::size_t                              m_next{ };
		float                                    m_slide{ };
		bool                                     m_cycling{ };
	};
}
