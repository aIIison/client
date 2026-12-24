#include "fold_motion.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Tween.h>

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		const Rml::String swap_class{ "swap" };
		const Rml::String hidden_class{ "hidden" };
		const Rml::String turned_class{ "turned" };

		constexpr float  fold_seconds{ 0.2f };
		const Rml::Tween fold_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };

		// two lengths closer than this are the same.
		constexpr float settled_px{ 0.01f };

		using display_t = Rml::Style::Display;

		bool is_flex( const Rml::Element& element ) {
			const display_t display = element.GetComputedValues( ).display( );
			return display == display_t::Flex || display == display_t::InlineFlex;
		}

		// side by side with its neighbours.
		bool in_row( const Rml::Element& parent ) {
			using direction_t = Rml::Style::FlexDirection;

			const direction_t direction = parent.GetComputedValues( ).flex_direction( );
			return is_flex( parent ) && ( direction == direction_t::Row || direction == direction_t::RowReverse );
		}

		// the gap its flex parent leaves after it, which goes with it.
		float gap_after( const Rml::Element& parent, bool row ) {
			if( !is_flex( parent ) )
				return 0.0f;

			const Rml::ComputedValues&         style = parent.GetComputedValues( );
			const Rml::Style::LengthPercentage gap   = row ? style.column_gap( ) : style.row_gap( );
			const Rml::Vector2f                room  = const_cast< Rml::Element& >( parent ).GetBox( ).GetSize( );

			return Rml::ResolveValue( gap, row ? room.x : room.y );
		}

		// an element with a place in the layout that others follow. one that shares out the room left (flex-grow)
		// has no size of its own to close.
		bool takes_space( const Rml::Element& element ) {
			const Rml::ComputedValues& style  = element.GetComputedValues( );
			const Rml::Element* const  parent = element.GetParentNode( );

			using position_t  = Rml::Style::Position;
			const bool placed = style.position( ) == position_t::Absolute || style.position( ) == position_t::Fixed;

			if( !parent || placed || style.float_( ) != Rml::Style::Float::None )
				return false;

			if( is_flex( *parent ) )
				return style.flex_grow( ) == 0.0f;

			return style.display( ) == display_t::Block || style.display( ) == display_t::Flex;
		}
	}

	void FoldMotion::start( steady_fn_t steady, void* context ) {
		m_steady  = steady;
		m_context = context;
		Rml::RegisterPlugin( this );
	}

	int FoldMotion::GetEventClasses( ) {
		return EVT_BASIC | EVT_CLASS;
	}

	void FoldMotion::OnShutdown( ) {
		m_folds.clear( );
	}

	void FoldMotion::OnElementClass( Rml::Element* element, const Rml::String& name, bool set ) {
		if( name == turned_class )
			m_turned = element->GetObserverPtr( );

		if( name != hidden_class || !element->IsClassSet( swap_class ) )
			return;

		if( set )
			close( *element );
		else
			open( *element );
	}

	FoldMotion::fold_t* FoldMotion::find( const Rml::Element& element ) noexcept {
		for( fold_t& fold : m_folds ) {
			if( fold.m_element.get( ) == &element )
				return &fold;
		}

		return nullptr;
	}

	bool FoldMotion::seen( Rml::Element& element ) const {
		const Rml::Element* const         parent   = element.GetParentNode( );
		const Rml::ElementDocument* const document = element.GetOwnerDocument( );

		if( !parent || !document || !parent->IsVisible( true ) || !m_steady( m_context, document ) )
			return false;

		return !m_turned || !m_turned->Contains( &element );
	}

	// its size is known once it is laid out (update( )).
	void FoldMotion::open( Rml::Element& element ) {
		if( fold_t* const fold = find( element ) ) {
			fold->m_closing = false;
			tween( *fold );
		}
		else if( seen( element ) ) {
			fold_t opening{ };
			opening.m_element = element.GetObserverPtr( );
			m_folds.push_back( std::move( opening ) );
		}
	}

	void FoldMotion::close( Rml::Element& element ) {
		fold_t* fold = find( element );

		// gone again before it was ever drawn.
		if( fold && !fold->m_measured ) {
			m_folds.erase( m_folds.begin( ) + ( fold - m_folds.data( ) ) );
			return;
		}

		if( !fold ) {
			if( !element.IsVisible( ) || !takes_space( element ) || !seen( element ) )
				return;

			fold_t closing{ };
			closing.m_element = element.GetObserverPtr( );
			closing.m_closing = true;
			measure( closing );
			m_folds.push_back( std::move( closing ) );
			fold = &m_folds.back( );
		}

		// .hidden takes it out of the layout: it stays until it has closed, as large as it was.
		set( *fold, Rml::PropertyId::Display, Rml::Property( element.GetComputedValues( ).display( ) ) );
		hold_size( *fold );
		fold->m_closing = true;
		tween( *fold );
	}

	void FoldMotion::set( fold_t& fold, Rml::PropertyId id, const Rml::Property& value ) {
		const auto same = [ id ]( const auto& own ) { return own.first == id; };

		if( std::none_of( fold.m_own.begin( ), fold.m_own.end( ), same ) ) {
			const Rml::PropertyMap& styled = fold.m_element->GetLocalStyleProperties( );
			const auto              own    = styled.find( id );
			fold.m_own.emplace_back( id, own != styled.end( ) ? std::optional{ own->second } : std::nullopt );
		}

		fold.m_element->SetProperty( id, value );
	}

	// its text is often cleared as it goes: the space it closes stays the one that was measured.
	void FoldMotion::hold_size( fold_t& fold ) {
		const bool          row  = fold.m_margin == Rml::PropertyId::MarginRight;
		const Rml::Vector2f size = fold.m_element->GetBox( ).GetSize( Rml::BoxArea::Border );

		set( fold, Rml::PropertyId::BoxSizing, Rml::Property( Rml::Style::BoxSizing::BorderBox ) );
		set( fold, row ? Rml::PropertyId::Width : Rml::PropertyId::Height,
		     Rml::Property( row ? size.x : size.y, Rml::Unit::PX ) );
	}

	void FoldMotion::measure( fold_t& fold ) {
		Rml::Element&       element = *fold.m_element.get( );
		const Rml::Element& parent  = *element.GetParentNode( );
		const bool          row     = in_row( parent );

		const Rml::Vector2f size   = element.GetBox( ).GetSize( Rml::BoxArea::Margin );
		const Rml::BoxEdge  edge   = row ? Rml::BoxEdge::Right : Rml::BoxEdge::Bottom;
		const float         length = ( row ? size.x : size.y ) + gap_after( parent, row );

		fold.m_margin   = row ? Rml::PropertyId::MarginRight : Rml::PropertyId::MarginBottom;
		fold.m_open     = element.GetBox( ).GetEdge( Rml::BoxArea::Margin, edge );
		fold.m_closed   = fold.m_open - length;
		fold.m_measured = true;

		// where it starts from.
		const float from = fold.m_closing ? fold.m_open : fold.m_closed;
		set( fold, fold.m_margin, Rml::Property( from, Rml::Unit::PX ) );
	}

	// from where the margin is now, so a change halfway turns around.
	void FoldMotion::tween( const fold_t& fold ) {
		if( !fold.m_measured )
			return;

		const float to = fold.m_closing ? fold.m_closed : fold.m_open;
		fold.m_element->Animate( fold.m_margin, Rml::Property( to, Rml::Unit::PX ), fold_seconds, fold_tween );
	}

	bool FoldMotion::arrived( const fold_t& fold ) {
		const Rml::ElementDocument* const document = fold.m_element->GetOwnerDocument( );
		if( !document || !document->IsVisible( ) )
			return true;

		const Rml::Property* const margin = fold.m_element->GetLocalProperty( fold.m_margin );
		const float                to     = fold.m_closing ? fold.m_closed : fold.m_open;

		return !margin || std::fabs( margin->Get< float >( ) - to ) < settled_px;
	}

	// the document's own style counts again.
	void FoldMotion::finish( const fold_t& fold ) {
		for( const auto& [ id, own ] : fold.m_own ) {
			if( own )
				fold.m_element->SetProperty( id, *own );
			else
				fold.m_element->RemoveProperty( id );
		}
	}

	bool FoldMotion::update( ) {
		m_turned.reset( );

		if( m_folds.empty( ) )
			return false;

		bool        changed{ };
		std::size_t kept{ };

		for( fold_t& fold : m_folds ) {
			if( !fold.m_element )
				continue;

			// new, and laid out for the first time: it starts closed.
			if( !fold.m_measured ) {
				if( !takes_space( *fold.m_element.get( ) ) )
					continue;

				measure( fold );
				tween( fold );
				changed = true;
			}
			else if( arrived( fold ) ) {
				finish( fold );
				changed = true;
				continue;
			}

			if( &m_folds[ kept ] != &fold )
				m_folds[ kept ] = std::move( fold );

			++kept;
		}

		m_folds.erase( m_folds.begin( ) + static_cast< std::ptrdiff_t >( kept ), m_folds.end( ) );
		return changed;
	}
}
