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
		// the toast container, styled by the theme's .toasts and .toast. Its
		// z-index keeps toasts above the screens, which come to the front
		// as they open. Its width is toast_stack::width_dp.
		constexpr const char* toast_rml{
		    "<rml><head><link type=\"text/rcss\" href=\"theme/theme.rcss\"/><link type=\"text/rcss\" "
		    "href=\"theme/components.rcss\"/>"
		    "<style>body { background-color: transparent; pointer-events: none; z-index: 1000; } #toasts { width: "
		    "420dp; } .toast-text { flex: 0 1 auto; }</style></head>"
		    "<body class=\"hud\"><div id=\"toasts\" class=\"toasts\"/></body></rml>" };

		constexpr const char* toast_classes[]{ "toast", "toast success", "toast warning", "toast error" };

		const Rml::Tween toast_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };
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

		const int index = kind >= 0 && kind < 4 ? kind : 0;
		if( index == static_cast< int >( p2sr::toast_t::success ) )
			m_sounds.request( ui_sound_t::success, ui_clock( ) );
		else if( index == static_cast< int >( p2sr::toast_t::error ) )
			m_sounds.request( ui_sound_t::error, ui_clock( ) );

		// a fourth makes the oldest one still showing leave.
		const double now   = Rml::GetSystemInterface( )->GetElapsedTime( );
		std::size_t  shown = 0;

		for( const toast_t& shown_toast : m_toasts )
			shown += shown_toast.m_leaving ? 0 : 1;

		for( toast_t& old : m_toasts ) {
			if( shown < toast_stack::max_shown )
				break;

			if( !old.m_leaving ) {
				leave_toast( old, now );
				--shown;
			}
		}

		// each toast sits in a slot that grows from nothing to the toast's
		// height and folds away when it leaves, so the stack slides rather
		// than jumps. its height is measured before the first frame shows it.
		const bool    first = m_toasts.empty( );
		Rml::Element* slot  = container->AppendChild( m_toast_document->CreateElement( "div" ) );
		slot->SetClassNames( "toast-slot" );
		slot->SetProperty( Rml::PropertyId::Height, Rml::Property( 0.0f, Rml::Unit::PX ) );
		Rml::Element* toast = slot->AppendChild( m_toast_document->CreateElement( "div" ) );
		toast->SetClassNames( toast_classes[ index ] );
		Rml::Element* mark = toast->AppendChild( m_toast_document->CreateElement( "span" ) );
		mark->SetClassNames( "toast-mark" );
		Rml::Element* label = toast->AppendChild( m_toast_document->CreateElement( "span" ) );
		label->SetClassNames( "toast-text" );
		label->AppendChild( m_toast_document->CreateTextNode( text ) );
		m_toast_document->UpdateDocument( );
		const Rml::Property empty( 0.0f, Rml::Unit::PX );
		const float         grown = toast->GetBox( ).GetSize( Rml::BoxArea::Margin ).y;
		slot->Animate( Rml::PropertyId::Height, Rml::Property( grown, Rml::Unit::PX ), toast_stack::move_seconds,
		               toast_tween, 1, false, 0.0f, &empty );
		m_toasts.push_back(
		    { slot, toast, now + toast_stack::seconds( static_cast< p2sr::toast_t >( index ) ), grown, false } );

		// the first toast of a stack starts where it belongs, without moving there.
		place_toasts( first );
	}

	void UiBackend::leave_toast( toast_t& toast, double now ) {
		static_cast< Rml::Element* >( toast.m_toast )->SetClass( "leaving", true );
		static_cast< Rml::Element* >( toast.m_element )
		    ->Animate( Rml::PropertyId::Height, Rml::Property( 0.0f, Rml::Unit::PX ), toast_stack::move_seconds,
		               toast_tween, 1, false );
		toast.m_leaving = true;
		toast.m_expires = now + toast_stack::fade_seconds;
	}

	void UiBackend::expire_toasts( ) {
		if( m_toasts.empty( ) )
			return;

		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );

		for( auto it = m_toasts.begin( ); it != m_toasts.end( ); ) {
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

			auto* element = static_cast< Rml::Element* >( it->m_element );
			if( element->GetParentNode( ) )
				element->GetParentNode( )->RemoveChild( element );

			it = m_toasts.erase( it );
		}
	}

	namespace {
		// calls clear for element and each shown element under it that the toast
		// stack keeps above: a screen's .footer and .hints (its key hints), and
		// the backdrop's caption. no allocation: it walks the tree in place,
		// and the class names are made once.
		const Rml::String clear_classes[]{ "footer", "hints", "backdrop-caption" };

		template < typename clear_t >
		void clear_marked( Rml::Element* element, const clear_t& clear ) {
			if( !element->IsVisible( ) )
				return;

			if( std::any_of( std::begin( clear_classes ), std::end( clear_classes ),
			                 [ & ]( const Rml::String& name ) { return element->IsClassSet( name ); } ) ) {
				clear( element, element->GetBox( ).GetSize( Rml::BoxArea::Border ) );
				return;
			}

			for( int index = 0, count = element->GetNumChildren( ); index < count; ++index )
				clear_marked( element->GetChild( index ), clear );
		}
	}

	// while toasts show: each slot keeps its toast's height, and the
	// stack rises above the HUD's elements in the bottom-right corner and
	// what clear_marked finds on the open screens, and slides there when they
	// change. at once when jump.
	void UiBackend::place_toasts( bool jump ) {
		Rml::Element* container = m_toast_document ? m_toast_document->GetElementById( "toasts" ) : nullptr;
		if( !container || m_toasts.empty( ) )
			return;

		// a toast laid out again at a new size or dp: its slot tweens to fit,
		// so the toast is never clipped.
		for( toast_t& toast : m_toasts ) {
			const float fitted =
			    static_cast< Rml::Element* >( toast.m_toast )->GetBox( ).GetSize( Rml::BoxArea::Margin ).y;
			if( toast.m_leaving || !toast_stack::refit( toast.m_height, fitted ) )
				continue;

			toast.m_height = fitted;
			static_cast< Rml::Element* >( toast.m_element )
			    ->Animate( Rml::PropertyId::Height, Rml::Property( fitted, Rml::Unit::PX ), toast_stack::move_seconds,
			               toast_tween, 1, false );
		}

		const float dp     = m_context->GetDensityIndependentPixelRatio( );
		const float width  = static_cast< float >( m_width );
		const float height = static_cast< float >( m_height );
		float       bottom = toast_stack::margin_dp * dp;
		const auto  clear  = [ & ]( Rml::Element* element, const Rml::Vector2f& size ) {
            const Rml::Vector2f offset = element->GetAbsoluteOffset( Rml::BoxArea::Border );
            bottom = toast_stack::clear( bottom, { offset.x, offset.y, size.x, size.y }, width, height, dp );
		};

		if( m_hud_visible.load( std::memory_order_relaxed ) ) {
			for( const hud_t& element : m_hud ) {
				if( element.m_document && element.m_visible && element.m_document->IsVisible( ) )
					clear( element.m_document, content_size( element.m_document ) );
			}
		}

		for( const screen_t& screen : m_screens ) {
			if( screen.m_open && screen.m_document )
				clear_marked( screen.m_document, clear );
		}

		if( !jump && std::abs( bottom - m_toast_bottom ) < 0.5f )
			return;

		m_toast_bottom = bottom;
		const Rml::Property target( bottom, Rml::Unit::PX );

		if( jump )
			container->SetProperty( Rml::PropertyId::Bottom, target );
		else
			container->Animate( Rml::PropertyId::Bottom, target, toast_stack::move_seconds, toast_tween, 1, false );
	}
}
