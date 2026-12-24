#pragma once

#include "held_style.h"

#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi/Core/Plugin.h>
#include <RmlUi/Core/Types.h>

#include <vector>

// a box with the theme's .glide class is as large as what is in it, and when that changes it grows or shrinks to its
// new size instead of taking it at once: a HUD panel whose text got longer, a settings row whose note wraps. what opens
// or closes in it by itself (fold_motion.h) carries it along.
// it takes its size at once in a document that is hidden or still fading in.
namespace p2sr {
	class FoldMotion;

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

		// before the contexts' update: a box on its way is laid out in its own size, so where it goes is known.
		void release( );

		// after the update, and after FoldMotion's: true when the contexts have to be updated again before anything is
		// drawn. while nothing moves it only compares each box's size with its last.
		bool update( );

		bool moving( ) const noexcept {
			return m_moving;
		}

	private:
		struct glide_t {
			Rml::ObserverPtr< Rml::Element > m_element;

			Rml::Vector2f m_shown;    // the size it is drawn in
			Rml::Vector2f m_from;     // where it set out from
			Rml::Vector2f m_natural;  // its own size, where it goes
			double        m_started{ };
			bool          m_known{ };  // it was seen before, in m_shown
			bool          m_moving{ };
			HeldStyle     m_held;
		};

		int  GetEventClasses( ) override;
		void OnShutdown( ) override;
		void OnElementCreate( Rml::Element* element ) override;

		void follow( glide_t& glide, double now );

		const FoldMotion&      m_folds;
		steady_fn_t            m_steady{ };
		void*                  m_context{ };
		std::vector< glide_t > m_glides;
		bool                   m_moving{ };
	};
}
