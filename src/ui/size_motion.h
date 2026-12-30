#pragma once

#include "fold_motion.h"
#include "held_style.h"
#include "length_motion.h"

#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi/Core/Plugin.h>
#include <RmlUi/Core/Types.h>

#include <vector>

// a box with the theme's .glide class grows or shrinks to its new size when what is in it changes: a HUD panel whose
// text got longer, a settings row whose note wraps. what opens or closes in it (fold_motion.h) carries it along.
// in a document that is hidden or still fading in it takes its size at once.
namespace p2sr {
	class SizeMotion final : public Rml::Plugin {
	public:
		// whether what changes in a document is seen.
		using steady_fn_t = bool ( * )( void* context, const Rml::ElementDocument* document );

		explicit SizeMotion( const FoldMotion& folds ) noexcept : m_folds( folds ) {
		}

		SizeMotion( const SizeMotion& )            = delete;
		SizeMotion& operator=( const SizeMotion& ) = delete;

		// once, after Rml::Initialise; Rml::Shutdown ends it.
		void start( steady_fn_t steady, void* context );

		// before the contexts' update. a box on its way keeps the size it was given, unless something in it opens or
		// closes: then it is laid out in its own size, so where it goes is known.
		void release( );

		// after the update: true when what is in a box on its way changed. the contexts have to be updated again, with
		// the box in its own size.
		bool content_changed( );

		// after both, and after FoldMotion's: true when the contexts have to be updated again before anything is
		// drawn. while nothing moves it only compares each box's size with its last.
		bool update( );

		bool moving( ) const noexcept {
			return m_moving;
		}

	private:
		struct glide_t {
			Rml::ObserverPtr< Rml::Element > m_element;

			LengthMotion m_width;
			LengthMotion m_height;
			bool         m_known{ };  // it was seen before
			HeldStyle    m_held;

			bool          m_holding{ };
			Rml::Vector2f m_given{ };    // the size it holds; not_given for a length that is left to the layout
			unsigned      m_layouts{ };  // how often its document was laid out before this frame

			bool moving( ) const noexcept {
				return m_width.moving( ) || m_height.moving( );
			}
		};

		int  GetEventClasses( ) override;
		void OnShutdown( ) override;
		void OnElementCreate( Rml::Element* element ) override;

		// both return whether they changed the box.
		bool        follow( glide_t& glide );
		static bool hold( glide_t& glide );
		static bool let_go( glide_t& glide );

		static void go( LengthMotion& length, float natural, const FoldMotion::moved_t& folds );

		const FoldMotion&      m_folds;
		steady_fn_t            m_steady{ };
		void*                  m_context{ };
		std::vector< glide_t > m_glides;
		bool                   m_moving{ };
	};
}
