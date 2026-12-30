#pragma once

#include "held_style.h"
#include "length_motion.h"

#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi/Core/Plugin.h>
#include <RmlUi/Core/Property.h>

#include <vector>

// an element with the theme's .swap class opens and closes the space it takes when its .hidden class changes, so what
// follows it slides: a margin after it tweens between none and minus its own size, and the theme fades it.
// where nobody would see it move, and on a page that turns, it changes at once (seen( )).
namespace p2sr {
	class FoldMotion final : public Rml::Plugin {
	public:
		// whether what changes in a document is seen.
		using steady_fn_t = bool ( * )( void* context, const Rml::ElementDocument* document );

		FoldMotion( )                              = default;
		FoldMotion( const FoldMotion& )            = delete;
		FoldMotion& operator=( const FoldMotion& ) = delete;

		// once, after Rml::Initialise; Rml::Shutdown ends it.
		void start( steady_fn_t steady, void* context );

		// before the contexts' update: every space that opens or closes takes the size it has by now.
		void advance( );

		// after the contexts' update, which laid out what changed: true when they have to be updated again before
		// anything is drawn. costs nothing while nothing moves.
		bool update( );

		bool moving( ) const noexcept {
			return !m_folds.empty( );
		}

		// whether advance( ) changed a space in this frame.
		bool stepped( ) const noexcept {
			return m_stepped;
		}

		// how much what opens and what closes in this box moved it in this frame, one under another or (beside) one
		// next to another.
		struct moved_t {
			float m_opened{ };
			float m_closed{ };  // below zero
		};

		moved_t moved_in( const Rml::Element& box, bool beside ) const;

	private:
		struct fold_t {
			Rml::ObserverPtr< Rml::Element > m_element;

			Rml::PropertyId m_margin{ };  // the margin that tweens: below it, or to its right in a row
			float           m_open{ };    // that margin while the element is there
			float           m_closed{ };  // and once it takes no space
			LengthMotion    m_length;     // and where it is now
			float           m_set{ };     // what the element was given of it, in whole pixels on the way
			float           m_moved{ };   // how far it went in this frame
			bool            m_closing{ };
			bool            m_measured{ };  // m_open and m_closed are known
			bool            m_carried{ };   // it only stays in sight while what it is in closes, or while its text fades
			bool            m_text{ };      // in a line of text

			HeldStyle m_held;
		};

		int  GetEventClasses( ) override;
		void OnShutdown( ) override;
		void OnElementClass( Rml::Element* element, const Rml::String& name, bool set ) override;

		bool beside_page( const fold_t& fold ) const;
		void end_with_page( );

		// it goes with what it is in, which opens or closes at the same time.
		bool carried( const Rml::Element& element, bool closing ) const;

		void open( Rml::Element& element );
		void close( Rml::Element& element );

		fold_t* find( const Rml::Element& element ) noexcept;
		bool    seen( Rml::Element& element ) const;

		static void measure( fold_t& fold );
		static void hold_size( fold_t& fold );
		static void set_out( fold_t& fold );
		bool        arrived( const fold_t& fold ) const;

		steady_fn_t           m_steady{ };
		void*                 m_context{ };
		std::vector< fold_t > m_folds;
		bool                  m_stepped{ };

		// the parents with a page that came or went in this update. a page takes the room of everything beside it, so
		// all of that changes at once under the page's fade.
		std::vector< const Rml::Element* > m_paged;

		// what turned its page in this update (.page-turn): what is in it is something else now, so it changes at once.
		std::vector< const Rml::Element* > m_turned;
	};
}
