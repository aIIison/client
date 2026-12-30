#include "fold_motion.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>

namespace p2sr {
	namespace {
		const Rml::String swap_class{ "swap" };
		const Rml::String hidden_class{ "hidden" };
		const Rml::String turned_class{ "turned" };

		// a box that is laid out alone (third_party/rmlui/P2SR_PATCHES.md).
		const Rml::String boundary_attribute{ "p2sr-layout-boundary" };

		// a part that every page of one screen-group has in the same place: it moves on while they cross over.
		const Rml::String shared_part_attribute{ "shared-part" };

		using display_t = Rml::Style::Display;

		bool flex_box( const Rml::Element& element ) {
			const display_t display = element.GetComputedValues( ).display( );
			return display == display_t::Flex || display == display_t::InlineFlex;
		}

		// side by side with its neighbours.
		bool in_row( const Rml::Element& parent ) {
			using direction_t = Rml::Style::FlexDirection;

			const direction_t direction = parent.GetComputedValues( ).flex_direction( );
			return flex_box( parent ) && ( direction == direction_t::Row || direction == direction_t::RowReverse );
		}

		// a box in a line of text, which takes room in it as in a row.
		bool inline_box( const Rml::Element& element ) {
			const display_t display = element.GetComputedValues( ).display( );
			return display == display_t::InlineBlock || display == display_t::InlineFlex;
		}

		// the gap its flex parent leaves after it, which goes with it.
		float gap_after( const Rml::Element& parent, bool row ) {
			if( !flex_box( parent ) )
				return 0.0f;

			const Rml::ComputedValues&         style = parent.GetComputedValues( );
			const Rml::Style::LengthPercentage gap   = row ? style.column_gap( ) : style.row_gap( );
			const Rml::Vector2f                room  = const_cast< Rml::Element& >( parent ).GetBox( ).GetSize( );

			return Rml::ResolveValue( gap, row ? room.x : room.y );
		}

		bool lies_in( const Rml::Element& element, const Rml::Element& box ) {
			for( const Rml::Element* parent = element.GetParentNode( ); parent; parent = parent->GetParentNode( ) ) {
				if( parent == &box )
					return true;
			}

			return false;
		}

		// a row of a long board: laid out alone, and placed by its number.
		bool scrolled_row( const Rml::Element& element ) {
			return element.HasAttribute( boundary_attribute ) &&
			       element.GetComputedValues( ).position( ) == Rml::Style::Position::Absolute;
		}

		bool in_shared_part( const Rml::Element& element ) {
			for( const Rml::Element* part = &element; part; part = part->GetParentNode( ) ) {
				if( part->HasAttribute( shared_part_attribute ) )
					return true;
			}

			return false;
		}

		// shares out the room left in its flex parent, as a tab's page does, so it has no size of its own to close.
		bool page_of_tab( const Rml::Element& element ) {
			const Rml::Element* const parent = element.GetParentNode( );
			return parent && flex_box( *parent ) && element.GetComputedValues( ).flex_grow( ) > 0.0f;
		}

		// an element with a place in the layout that others follow.
		bool takes_space( const Rml::Element& element ) {
			const Rml::ComputedValues& style  = element.GetComputedValues( );
			const Rml::Element* const  parent = element.GetParentNode( );

			using position_t  = Rml::Style::Position;
			const bool placed = style.position( ) == position_t::Absolute || style.position( ) == position_t::Fixed;

			if( !parent || placed || style.float_( ) != Rml::Style::Float::None )
				return false;

			if( flex_box( *parent ) )
				return !page_of_tab( element );

			return style.display( ) == display_t::Block || style.display( ) == display_t::Flex || inline_box( element );
		}
	}

	FoldMotion::moved_t FoldMotion::moved_in( const Rml::Element& box, bool beside ) const {
		const Rml::PropertyId margin = beside ? Rml::PropertyId::MarginRight : Rml::PropertyId::MarginBottom;

		moved_t moved{ };

		for( const fold_t& fold : m_folds ) {
			const bool counts = fold.m_element && !fold.m_carried && fold.m_margin == margin;
			if( counts && lies_in( *fold.m_element.get( ), box ) )
				( fold.m_moved < 0.0f ? moved.m_closed : moved.m_opened ) += fold.m_moved;
		}

		return moved;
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
			m_turned.push_back( element );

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

		if( !parent || !document || !parent->IsVisible( true ) )
			return false;

		if( !m_steady( m_context, document ) && !in_shared_part( *parent ) )
			return false;

		// a row that scrolls shows another entry then, and nothing around it moves.
		for( const Rml::Element* row = parent; row; row = row->GetParentNode( ) ) {
			if( scrolled_row( *row ) )
				return false;
		}

		const auto around = [ &element ]( const Rml::Element* page ) { return lies_in( element, *page ); };
		return std::none_of( m_turned.begin( ), m_turned.end( ), around );
	}

	bool FoldMotion::carried( const Rml::Element& element, bool closing ) const {
		for( const fold_t& fold : m_folds ) {
			if( !fold.m_element || fold.m_closing != closing || fold.m_carried )
				continue;

			// one that opens carries until its own size is known.
			const bool moves = closing || !fold.m_measured;
			if( moves && lies_in( element, *fold.m_element.get( ) ) )
				return true;
		}

		return false;
	}

	// its size is known once it is laid out (update( )).
	void FoldMotion::open( Rml::Element& element ) {
		fold_t* const fold = find( element );

		// it only stayed in sight: it is there again.
		if( fold && fold->m_carried ) {
			fold->m_held.restore( element );
			m_folds.erase( m_folds.begin( ) + ( fold - m_folds.data( ) ) );
		}
		else if( fold ) {
			fold->m_closing = false;
			set_out( *fold );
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

		if( element.IsVisible( ) && page_of_tab( element ) )
			m_paged.push_back( element.GetParentNode( ) );

		if( !fold ) {
			// one that was never laid out, as in a new row of a list, was never on the screen.
			if( !element.IsVisible( ) || !element.GetOffsetParent( ) || !seen( element ) )
				return;

			// text in a line has no space to close, and neither has what is in something that closes.
			const bool text = element.GetComputedValues( ).display( ) == display_t::Inline &&
			                  !flex_box( *element.GetParentNode( ) );
			const bool stay = text || carried( element, true );
			if( !stay && !takes_space( element ) )
				return;

			fold_t closing{ };
			closing.m_element  = element.GetObserverPtr( );
			closing.m_closing  = true;
			closing.m_carried  = stay;
			closing.m_text     = text;
			closing.m_measured = stay;

			if( !stay )
				measure( closing );

			m_folds.push_back( std::move( closing ) );
			fold = &m_folds.back( );
		}

		// .hidden takes it out of the layout: it stays until it has closed, as large as it was.
		fold->m_held.set( element, Rml::PropertyId::Display, Rml::Property( element.GetComputedValues( ).display( ) ) );
		fold->m_closing = true;
		if( fold->m_carried )
			return;

		hold_size( *fold );
		set_out( *fold );
	}

	// its text is often cleared as it goes: the space it closes stays the one that was measured.
	void FoldMotion::hold_size( fold_t& fold ) {
		Rml::Element&       element = *fold.m_element.get( );
		const Rml::Vector2f size    = element.GetBox( ).GetSize( Rml::BoxArea::Border );

		fold.m_held.set( element, Rml::PropertyId::BoxSizing, Rml::Property( Rml::Style::BoxSizing::BorderBox ) );
		fold.m_held.set( element, Rml::PropertyId::Width, Rml::Property( size.x, Rml::Unit::PX ) );
		fold.m_held.set( element, Rml::PropertyId::Height, Rml::Property( size.y, Rml::Unit::PX ) );
	}

	void FoldMotion::measure( fold_t& fold ) {
		Rml::Element&       element = *fold.m_element.get( );
		const Rml::Element& parent  = *element.GetParentNode( );
		const bool          row     = in_row( parent ) || ( !flex_box( parent ) && inline_box( element ) );

		const Rml::Vector2f size   = element.GetBox( ).GetSize( Rml::BoxArea::Margin );
		const Rml::BoxEdge  edge   = row ? Rml::BoxEdge::Right : Rml::BoxEdge::Bottom;
		const float         length = ( row ? size.x : size.y ) + gap_after( parent, row );

		fold.m_margin   = row ? Rml::PropertyId::MarginRight : Rml::PropertyId::MarginBottom;
		fold.m_open     = element.GetBox( ).GetEdge( Rml::BoxArea::Margin, edge );
		fold.m_closed   = fold.m_open - length;
		fold.m_measured = true;

		// where it starts from.
		fold.m_set = fold.m_closing ? fold.m_open : fold.m_closed;
		fold.m_length.stay( fold.m_set );
		fold.m_held.set( element, fold.m_margin, Rml::Property( fold.m_set, Rml::Unit::PX ) );
	}

	// from where the margin is now, so a change halfway turns around.
	void FoldMotion::set_out( fold_t& fold ) {
		fold.m_length.go( fold.m_closing ? fold.m_closed : fold.m_open );
	}

	void FoldMotion::advance( ) {
		m_stepped = false;

		for( fold_t& fold : m_folds ) {
			fold.m_moved = 0.0f;
			if( !fold.m_element || !fold.m_length.moving( ) )
				continue;

			const float now = fold.m_length.advance_by_pixels( );
			if( now == fold.m_set )
				continue;

			fold.m_moved = now - fold.m_set;
			fold.m_set   = now;
			m_stepped    = true;
			fold.m_held.set( *fold.m_element.get( ), fold.m_margin, Rml::Property( now, Rml::Unit::PX ) );
		}
	}

	bool FoldMotion::arrived( const fold_t& fold ) const {
		const Rml::ElementDocument* const document = fold.m_element->GetOwnerDocument( );
		if( !document || !document->IsVisible( ) )
			return true;

		// what it is in has closed, or its text has faded.
		if( fold.m_carried ) {
			const bool faded = fold.m_element->GetComputedValues( ).opacity( ) <= 0.0f;
			return !carried( *fold.m_element.get( ), true ) && ( faded || !fold.m_text );
		}

		return !fold.m_length.moving( );
	}

	bool FoldMotion::beside_page( const fold_t& fold ) const {
		const Rml::Element* const parent = fold.m_element ? fold.m_element->GetParentNode( ) : nullptr;
		return std::find( m_paged.begin( ), m_paged.end( ), parent ) != m_paged.end( );
	}

	// what moves beside a page ends now.
	void FoldMotion::end_with_page( ) {
		for( fold_t& fold : m_folds ) {
			if( fold.m_element && beside_page( fold ) )
				fold.m_held.restore( *fold.m_element.get( ) );
		}

		const auto beside = [ this ]( const fold_t& fold ) { return beside_page( fold ); };
		m_folds.erase( std::remove_if( m_folds.begin( ), m_folds.end( ), beside ), m_folds.end( ) );
	}

	bool FoldMotion::update( ) {
		m_turned.clear( );

		for( const fold_t& fold : m_folds ) {
			if( fold.m_element && !fold.m_measured && page_of_tab( *fold.m_element.get( ) ) )
				m_paged.push_back( fold.m_element->GetParentNode( ) );
		}

		const bool paged = !m_paged.empty( ) && !m_folds.empty( );
		if( paged )
			end_with_page( );

		m_paged.clear( );

		if( m_folds.empty( ) )
			return paged;

		// what opens in something that opens too is there from the start.
		const auto inner = [ this ]( const fold_t& fold ) {
			return !fold.m_measured && fold.m_element && carried( *fold.m_element.get( ), false );
		};

		for( fold_t& fold : m_folds )
			fold.m_carried = fold.m_carried || inner( fold );

		const auto is_inner = []( const fold_t& fold ) { return fold.m_carried && !fold.m_closing; };
		m_folds.erase( std::remove_if( m_folds.begin( ), m_folds.end( ), is_inner ), m_folds.end( ) );

		bool        changed{ paged };
		std::size_t kept{ };

		for( fold_t& fold : m_folds ) {
			if( !fold.m_element )
				continue;

			// new, and laid out for the first time: it starts closed.
			if( !fold.m_measured ) {
				if( !takes_space( *fold.m_element.get( ) ) )
					continue;

				measure( fold );
				set_out( fold );
				changed = true;
			}
			else if( arrived( fold ) ) {
				fold.m_held.restore( *fold.m_element.get( ) );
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
