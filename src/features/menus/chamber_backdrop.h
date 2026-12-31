#pragma once

#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the picture behind a screen: a map's where a player picks one and while it loads, else one of the game's own
// (game_pictures.h). two layers crossfade when it changes, and drift on the main menu. a screen binds it to its model, puts
// theme/backdrop.rcss's markup first in its body and calls tick from its frame listener.
namespace p2sr {
	class GamePictures;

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

		ChamberBackdrop( ) noexcept;
		~ChamberBackdrop( );

		ChamberBackdrop( const ChamberBackdrop& )            = delete;
		ChamberBackdrop& operator=( const ChamberBackdrop& ) = delete;

		// adds the layers' values to the screen's model: "backdrop_front" and the others.
		bool bind( Ui& ui, ui_model_t model );

		// crossfades to a picture now: a chamber's, by its map, or another by its file or source (ui_image_source). a map
		// without one, or null, shows the game's. true when the model needs publishing.
		bool show( const char* picture );

		// the same without a crossfade, for a screen that is about to open and fades in as a whole.
		bool place( const char* picture );

		// the same for a list's selection, as soon as the picture's file is read (UiBackend::picture_ready). a change right
		// after another waits until they settle, so scrolling loads only the picture it stops at. selecting what already
		// shows or waits does nothing.
		bool select( const char* picture );

		// empties both layers at once, so the pictures made at run time can be removed. for a screen nobody sees.
		// true: publish.
		bool clear( );

		// the main menu: the game's next picture, and another one every slide_seconds, each with a drift. true: publish.
		bool start_slideshow( GamePictures& pictures );

		// ends the slideshow and the drift (the screen closes). true: publish.
		bool stop( );

		// seconds since the last frame; true when the model needs publishing.
		bool tick( float seconds );

		// what shows: a chamber's map, or a picture's file or source, empty for none.
		const char* shown( ) const noexcept {
			return m_shown;
		}

		// whether a layer has this picture, also while it fades out, or it is the next one.
		bool holds( const char* source ) const noexcept;

		// whether any screen's backdrop does, open or closed.
		static bool held_by_any( const char* source ) noexcept;

		bool cycling( ) const noexcept {
			return m_pictures != nullptr;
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
		bool apply( const char* picture, bool force );

		// has a layer show the picture, or nothing for an empty one, and frees the one it had.
		void fill( layer_t& layer, const char* picture );

		// the selected picture, once it is due and its file is read; false until then.
		bool show_pending( );

		// whether it shows without a wait: a layer of any backdrop has it, or it is on the graphics card.
		bool loaded( const char* picture ) const;

		// whether a layer of this one has it.
		bool draws( const char* source ) const noexcept;

		// every backdrop, each with the next one.
		static ChamberBackdrop* m_first;
		ChamberBackdrop*        m_next;

		// bound values.
		std::array< layer_t, 2 > m_layers{ { { "", "none", 0 }, { "", "none", 0 } } };
		std::int32_t             m_front{ };     // the layer shown, 0 or 1
		bool                     m_pictured{ };  // it has a picture, so the shade over it shows

		// what shows, and what was selected and waits until the selection settles.
		char  m_shown[ 64 ]{ };
		char  m_pending[ 64 ]{ };
		bool  m_has_pending{ };
		bool  m_at_once{ };               // it was selected after a quiet moment, so it needn't settle
		float m_quiet{ settle_seconds };  // since the selection last changed

		// the slideshow, while it runs.
		GamePictures* m_pictures{ };
		float         m_slide{ };
	};
}
