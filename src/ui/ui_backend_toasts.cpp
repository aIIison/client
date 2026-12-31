#include "ui_backend.h"

#include "toast_stack.h"
#include "ui_backend_documents.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <iterator>

// the UiBackend's toasts: the stack in the bottom-right corner, over every
// screen (toast_stack.h has its numbers).

namespace p2sr {
	namespace {
		// the toast container, styled by the theme's .toasts and .toast, and what Ui::progress shows. its z-index keeps toasts above the
		// screens, which come to the front as they open. its width is toast_stack::width_dp.
		constexpr const char* toast_rml{
		    "<rml><head><link type=\"text/rcss\" href=\"theme/theme.rcss\"/><link type=\"text/rcss\" "
		    "href=\"theme/components.rcss\"/>"
		    "<style>body { background-color: transparent; pointer-events: none; z-index: 1000; } #toasts { width: "
		    "420dp; } .toast-text { flex: 0 1 auto; }</style></head>"
		    "<body class=\"hud\"><div id=\"toasts\" class=\"toasts\"/>"
		    "<div id=\"progress\" class=\"progress-tab\"><span id=\"progress-text\"/><div class=\"meter\"><div "
		    "id=\"progress-fill\" class=\"meter-fill\"/></div></div></body></rml>" };

		constexpr const char* toast_classes[]{ "toast", "toast success", "toast warning", "toast error" };

		const Rml::Tween toast_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };

		// grows or folds a slot to a height in pixels, from the one it has unless start says another.
		void tween_height( Rml::Element* slot, float height, const Rml::Property* start = nullptr ) {
			slot->Animate( Rml::PropertyId::Height, Rml::Property( height, Rml::Unit::PX ), toast_stack::move_seconds,
			               toast_tween, 1, false, 0.0f, start );
		}

		// a new element at the end of parent.
		Rml::Element* add_child( Rml::Element* parent, const char* tag, const char* classes ) {
			Rml::Element* child = parent->AppendChild( parent->GetOwnerDocument( )->CreateElement( tag ) );
			child->SetClassNames( classes );

			return child;
		}
	}

	void UiBackend::load_toasts( ) {
		m_toast_document = m_context->LoadDocumentFromMemory( toast_rml, "toasts.rml" );
		if( m_toast_document )
			m_toast_document->Show( Rml::ModalFlag::None, Rml::FocusFlag::None );

		m_toast_style = adopt( m_toast_document );
	}

	void UiBackend::show_toast( const std::string& text, std::int32_t kind ) {
		Rml::Element* container = m_toast_document ? m_toast_document->GetElementById( "toasts" ) : nullptr;
		if( !container )
			return;

		// what it looks and sounds like; an unknown kind is news.
		const int  index = kind >= 0 && kind < 4 ? kind : 0;
		const auto type  = static_cast< toast_t >( index );
		if( type == toast_t::success )
			m_sounds.request( ui_sound_t::success, ui_clock( ) );
		else if( type == toast_t::error )
			m_sounds.request( ui_sound_t::error, ui_clock( ) );

		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );
		make_room( now );

		// each toast sits in a slot that grows from nothing to the toast's height and folds away when it
		// leaves, so the stack slides rather than jumps.
		const bool          first = m_toasts.empty( );
		const Rml::Property empty( 0.0f, Rml::Unit::PX );
		Rml::Element*       slot = add_child( container, "div", "toast-slot" );
		slot->SetProperty( Rml::PropertyId::Height, empty );

		// the toast: its mark and its text.
		Rml::Element* toast = add_child( slot, "div", toast_classes[ index ] );
		add_child( toast, "span", "toast-mark" );
		Rml::Element* label = add_child( toast, "span", "toast-text" );
		label->AppendChild( m_toast_document->CreateTextNode( text ) );

		// its height is measured before the first frame shows it.
		m_toast_document->UpdateDocument( );
		const float grown = toast->GetBox( ).GetSize( Rml::BoxArea::Margin ).y;
		tween_height( slot, grown, &empty );

		shown_toast_t shown{ };
		shown.m_slot    = slot;
		shown.m_toast   = toast;
		shown.m_expires = now + toast_stack::seconds( type );
		shown.m_height  = grown;
		m_toasts.push_back( shown );

		// the first toast of a stack starts where it belongs, without moving there.
		place_toasts( first );
	}

	// a fourth toast makes the oldest one still showing leave.
	void UiBackend::make_room( double now ) {
		std::size_t shown = 0;

		for( const shown_toast_t& toast : m_toasts )
			shown += toast.m_leaving ? 0 : 1;

		// the oldest are first.
		for( shown_toast_t& old : m_toasts ) {
			if( shown < toast_stack::max_shown )
				break;

			if( !old.m_leaving ) {
				leave_toast( old, now );
				--shown;
			}
		}
	}

	void UiBackend::leave_toast( shown_toast_t& toast, double now ) {
		toast.m_toast->SetClass( "leaving", true );
		tween_height( toast.m_slot, 0.0f );
		toast.m_leaving = true;
		toast.m_expires = now + toast_stack::fade_seconds;
	}

	void UiBackend::expire_toasts( ) {
		if( m_toasts.empty( ) )
			return;

		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );

		for( auto it = m_toasts.begin( ); it != m_toasts.end( ); ) {
			// not yet.
			if( it->m_expires > now ) {
				++it;
				continue;
			}

			// first it fades out and folds away, then it goes.
			if( !it->m_leaving ) {
				leave_toast( *it, now );
				++it;
				continue;
			}

			if( Rml::Element* container = it->m_slot->GetParentNode( ) )
				container->RemoveChild( it->m_slot );

			it = m_toasts.erase( it );
		}
	}

	namespace {
		// what the toast stack keeps above on a screen: its .footer and .hints (its key hints), and the
		// backdrop's caption. made once, so looking for them never allocates.
		const Rml::String clear_classes[]{ "footer", "hints", "backdrop-caption" };

		// a panel over the game; a tall one at the right moves the stack to its side.
		const Rml::String panel_class{ "tool-panel" };

		// the stack's offsets as it clears one element after another, in pixels.
		struct stack_place_t {
			float m_bottom;
			float m_right;
			float m_screen_width;
			float m_screen_height;
			float m_dp;

			static toast_stack::box_t box_of( Rml::Element* element, const Rml::Vector2f& size ) {
				const Rml::Vector2f offset = element->GetAbsoluteOffset( Rml::BoxArea::Border );
				return { offset.x, offset.y, size.x, size.y };
			}

			void clear( Rml::Element* element, const Rml::Vector2f& size ) {
				m_bottom = toast_stack::clear( m_bottom, box_of( element, size ), m_screen_width, m_screen_height, m_dp );
			}

			// false when the element isn't a tall panel at the right.
			bool stand_beside( Rml::Element* element ) {
				const toast_stack::box_t box = box_of( element, element->GetBox( ).GetSize( Rml::BoxArea::Border ) );
				if( !toast_stack::tall( box, m_screen_width, m_screen_height ) )
					return false;

				m_right = toast_stack::beside( m_right, box, m_screen_width, m_dp );
				return true;
			}
		};

		// clears element, or every shown element under it, that has one of the classes.
		void clear_marked( Rml::Element* element, stack_place_t& place ) {
			if( !element->IsVisible( ) )
				return;

			const bool marked =
			    std::any_of( std::begin( clear_classes ), std::end( clear_classes ),
			                 [ element ]( const Rml::String& name ) { return element->IsClassSet( name ); } );
			if( marked ) {
				place.clear( element, element->GetBox( ).GetSize( Rml::BoxArea::Border ) );
				return;
			}

			if( element->IsClassSet( panel_class ) && place.stand_beside( element ) )
				return;

			for( int index = 0, count = element->GetNumChildren( ); index < count; ++index )
				clear_marked( element->GetChild( index ), place );
		}

		// slides one of the stack's offsets to where it belongs, at once when jump.
		void move_stack( Rml::Element& stack, Rml::PropertyId side, LengthMotion& motion, float to, bool jump ) {
			if( jump )
				motion.stay( to );
			else if( std::abs( to - motion.to( ) ) >= 0.5f )
				motion.go( to );

			if( jump || motion.moving( ) )
				stack.SetProperty( side, Rml::Property( motion.advance( ), Rml::Unit::PX ) );
		}
	}

	// a toast laid out again at a new size or dp: its slot tweens to fit, so the toast is never clipped.
	void UiBackend::fit_slots( ) {
		for( shown_toast_t& toast : m_toasts ) {
			const float fitted = toast.m_toast->GetBox( ).GetSize( Rml::BoxArea::Margin ).y;
			if( toast.m_leaving || !toast_stack::refit( toast.m_height, fitted ) )
				continue;

			toast.m_height = fitted;
			tween_height( toast.m_slot, fitted );
		}
	}

	// while toasts show: the stack rises above the HUD's elements in the bottom-right corner and what
	// clear_marked finds on the open screens, stands beside an editor's panel, and slides when they change. at once
	// when jump.
	void UiBackend::place_toasts( bool jump ) {
		Rml::Element* container = m_toast_document ? m_toast_document->GetElementById( "toasts" ) : nullptr;
		if( !container || m_toasts.empty( ) )
			return;

		fit_slots( );

		stack_place_t place{ };
		place.m_dp            = m_context->GetDensityIndependentPixelRatio( );
		place.m_bottom        = toast_stack::margin_dp * place.m_dp;
		place.m_right         = place.m_bottom;
		place.m_screen_width  = static_cast< float >( m_width );
		place.m_screen_height = static_cast< float >( m_height );

		// above the HUD.
		if( m_hud_visible.load( std::memory_order_relaxed ) ) {
			for( const hud_t& element : m_hud ) {
				if( element.m_document && element.m_visible && element.m_document->IsVisible( ) )
					place.clear( element.m_document, content_size( element.m_document ) );
			}
		}

		// clear of the open screens' key hints and panels.
		for( const screen_t& screen : m_screens ) {
			if( screen.m_open && screen.m_document )
				clear_marked( screen.m_document, place );
		}

		move_stack( *container, Rml::PropertyId::Bottom, m_toast_bottom, place.m_bottom, jump );
		move_stack( *container, Rml::PropertyId::Right, m_toast_right, place.m_right, jump );
	}
}
