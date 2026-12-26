#include "jump_check.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <unordered_set>
#include <utility>

namespace p2sr::sandbox {
	namespace {
		// frames for a screen to open and settle, and for one press to play out.
		constexpr int warmup_frames{ 60 };
		constexpr int press_frames{ 20 };

		// a screen without switches is watched for this long.
		constexpr int watched_frames{ 900 };

		// a move of fewer pixels than this in a frame isn't seen as a jump.
		constexpr float seen_px{ 6.0f };

		// an element shown or gone at more than this opacity pops.
		constexpr float seen_opacity{ 0.5f };

		// every motion has ended this long after the last press.
		constexpr double settle_seconds{ 0.5 };

		constexpr std::size_t printed_per_press{ 6 };

		// what a motion sets on an element while it runs and takes back at its end (fold_motion.h).
		constexpr Rml::PropertyId motion_properties[]{ Rml::PropertyId::MarginRight, Rml::PropertyId::MarginBottom };

		// what a player flips on a screen without leaving it.
		constexpr const char* switch_classes[]{ "toggle", "segment", "setting", "fold-arrow",
		                                        "labelled-toggle", "pick-row", "review-head",
		                                        "chapter", "nav-page", "nav-section" };

		bool flips( const Rml::Element& element ) {
			const auto set = [ &element ]( const char* name ) { return element.IsClassSet( name ); };
			return element.HasAttribute( "data-event-click" ) &&
			       std::any_of( std::begin( switch_classes ), std::end( switch_classes ), set );
		}

		// it has a background or a border of its own.
		bool drawn( const Rml::Element& element ) {
			const Rml::ComputedValues& style = element.GetComputedValues( );
			return style.background_color( ).alpha > 0 || style.border_top_width( ) > 0 ||
			       style.border_bottom_width( ) > 0;
		}

		// A list can add or drop rows entirely outside its clip, as the console does above its top.
		bool clipped_out( Rml::Element& element, Rml::Vector2f size ) {
			Rml::Rectanglei clip;
			if( !Rml::ElementUtilities::GetClippingRegion( &element, clip ) )
				return false;

			const auto box = Rml::Rectanglef::FromPositionSize( element.GetAbsoluteOffset( Rml::BoxArea::Border ), size );
			return !box.Intersects( Rml::Rectanglef( clip ) );
		}

		// a page that turns fades in as a whole (.page-turn), and so does a document (its body's filter).
		bool fades_as_a_whole( Rml::Element& element ) {
			return element.GetProperty( Rml::PropertyId::Filter ) != nullptr &&
			       element.GetComputedValues( ).has_filter( );
		}

		// margins its screen gives it, not a motion. RmlUi sets a document's.
		bool sets_margins( Rml::Element& element ) {
			return element.GetOwnerDocument( ) == &element ||
			       element.GetAttribute< Rml::String >( "style", "" ).find( "margin" ) != Rml::String::npos;
		}

		// from one frame to the next by far more than in the frames around it: no tween does that.
		bool jumped( float earlier, float before, float now, float after ) {
			const float moved = std::fabs( now - before );
			const float most  = std::max( std::fabs( before - earlier ), std::fabs( after - now ) );
			return moved > seen_px + most * 2.5f;
		}
	}

	void JumpCheck::collect( Rml::Element& element, float opacity, places_t& places ) {
		if( !element.IsVisible( ) )
			return;

		opacity = fades_as_a_whole( element ) ? 0.0f : opacity * element.GetComputedValues( ).opacity( );

		const Rml::Vector2f size   = element.GetBox( ).GetSize( Rml::BoxArea::Border );
		Rml::Element* const parent = element.GetParentNode( );
		places[ &element ]         = { element.GetAddress( false, false ),
                               parent ? parent->GetAddress( false, false ) : "",
		                               parent,
		                               element.GetOffsetLeft( ),
		                               element.GetOffsetTop( ),
		                               size.x,
		                               size.y,
		                               opacity,
		                               drawn( element ),
		                               clipped_out( element, size ) };

		for( int index = 0; index < element.GetNumChildren( ); ++index )
			collect( *element.GetChild( index ), opacity, places );
	}

	void JumpCheck::collect_switches( Rml::Element& element, std::vector< Rml::Element* >& switches ) {
		if( !element.IsVisible( ) )
			return;

		if( flips( element ) && !element.IsClassSet( "disabled" ) )
			switches.push_back( &element );

		for( int index = 0; index < element.GetNumChildren( ); ++index )
			collect_switches( *element.GetChild( index ), switches );
	}

	bool JumpCheck::frame( bool clicks ) {
		// this frame takes the oldest one's place at the end.
		std::rotate( m_places.begin( ), m_places.begin( ) + 1, m_places.end( ) );
		m_places.back( ).clear( );

		for( int index = 0; index < Rml::GetNumContexts( ); ++index )
			collect( *Rml::GetContext( index )->GetRootElement( ), 1.0f, m_places.back( ) );

		if( ++m_frames <= warmup_frames )
			return true;

		compare( );

		if( m_pressed_all )
			return !settled( );

		if( clicks && m_frames % press_frames == 0 )
			m_pressed_all = !press_next( );

		return true;
	}

	// long enough after the last press, it also looks for what the motions left behind.
	bool JumpCheck::settled( ) {
		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );
		if( now - m_pressed_at < settle_seconds )
			return false;

		for( int index = 0; index < Rml::GetNumContexts( ); ++index )
			find_leftovers( *Rml::GetContext( index )->GetRootElement( ) );

		return true;
	}

	void JumpCheck::find_leftovers( Rml::Element& element ) {
		const Rml::PropertyMap& styled = element.GetLocalStyleProperties( );
		const bool              own    = sets_margins( element );

		for( const Rml::PropertyId property : motion_properties ) {
			const auto left = styled.find( property );
			if( left == styled.end( ) || own )
				continue;

			++m_jumps;
			std::printf( "    %s: its motion left %s: %s\n", element.GetAddress( false, false ).c_str( ),
			             Rml::StyleSheetSpecification::GetPropertyName( property ).c_str( ),
			             left->second.ToString( ).c_str( ) );
		}

		for( int index = 0; index < element.GetNumChildren( ); ++index )
			find_leftovers( *element.GetChild( index ) );
	}

	// presses the next switch, then the same one again; false after the last.
	bool JumpCheck::press_next( ) {
		std::vector< Rml::Element* > switches;
		for( int index = 0; index < Rml::GetNumContexts( ); ++index )
			collect_switches( *Rml::GetContext( index )->GetRootElement( ), switches );

		// the HUD has none: its sample run is watched instead.
		if( m_next >= switches.size( ) )
			return m_next == 0 && m_frames < watched_frames;

		Rml::Element& pressed = *switches[ m_next ];
		m_pressed             = pressed.GetAddress( false, false ) + " " +
		            pressed.GetAttribute< Rml::String >( "data-event-click", "" ) + " #" + std::to_string( m_next );
		m_reported   = 0;
		m_pressed_at = Rml::GetSystemInterface( )->GetElapsedTime( );
		pressed.Click( );

		// a segment stays where it is when pressed again.
		if( !m_again && !pressed.IsClassSet( "segment" ) && !pressed.IsClassSet( "chapter" ) )
			m_again = true;
		else {
			m_again = false;
			++m_next;
		}

		return true;
	}

	// what changed between the two frames in the middle. what is in an element that jumped went with it.
	void JumpCheck::compare( ) {
		const places_t&                                  before = m_places[ 1 ];
		const places_t&                                  now    = m_places[ 2 ];
		std::unordered_map< Rml::Element*, const char* > changes;
		std::unordered_set< Rml::Element* >              fading_in;

		for( const auto& [ element, place ] : now ) {
			const auto was = before.find( element );

			if( was == before.end( ) && place.m_opacity <= seen_opacity )
				fading_in.insert( place.m_parent );

			if( was != before.end( ) && place_jumped( element ) )
				changes[ element ] = "moves or resizes at once";
			else if( was == before.end( ) && place.m_opacity > seen_opacity && place.fills_space( ) && !place.m_clipped &&
			         before.count( place.m_parent ) != 0 )
				changes[ element ] = "appears at once";
		}

		for( const auto& [ element, place ] : before ) {
			const auto parent = now.find( place.m_parent );
			if( place.m_opacity <= seen_opacity || !place.fills_space( ) || place.m_clipped || now.count( element ) != 0 )
				continue;

			// its parent still shows, and nothing fades in there in its place.
			if( parent != now.end( ) && parent->second.m_opacity > seen_opacity &&
			    fading_in.count( place.m_parent ) == 0 )
				changes[ element ] = "goes at once";
		}

		for( const auto& [ element, what ] : changes ) {
			const auto     shown = now.find( element );
			const place_t& place = shown != now.end( ) ? shown->second : before.at( element );

			if( changes.count( place.m_parent ) == 0 )
				report( before.count( element ) != 0 ? before.at( element ) : place, place, what );
		}
	}

	bool JumpCheck::place_jumped( Rml::Element* element ) const {
		const place_t* places[ 4 ]{ };

		for( std::size_t frame = 0; frame < m_places.size( ); ++frame ) {
			const auto found = m_places[ frame ].find( element );
			if( found == m_places[ frame ].end( ) )
				return false;

			places[ frame ] = &found->second;
		}

		// too faint to be seen moving, or empty.
		if( places[ 2 ]->m_opacity < seen_opacity || !places[ 1 ]->fills_space( ) || !places[ 2 ]->fills_space( ) )
			return false;

		const auto edge_jumped = [ &places ]( float ( place_t::*edge )( ) const ) {
			return jumped( ( places[ 0 ]->*edge )( ), ( places[ 1 ]->*edge )( ), ( places[ 2 ]->*edge )( ),
			               ( places[ 3 ]->*edge )( ) );
		};

		const bool left   = edge_jumped( &place_t::left );
		const bool right  = edge_jumped( &place_t::right );
		const bool top    = edge_jumped( &place_t::top );
		const bool bottom = edge_jumped( &place_t::bottom );

		// a text that changed is as wide as its new words. only a box that is drawn is seen to change its size.
		if( places[ 2 ]->m_drawn )
			return left || right || top || bottom;

		return ( left && right ) || ( top && bottom );
	}

	void JumpCheck::report( const place_t& before, const place_t& now, const char* what ) {
		++m_jumps;

		if( ++m_reported > printed_per_press )
			return;

		if( m_reported == 1 )
			std::printf( "after %s\n", m_pressed.c_str( ) );

		std::printf( "    %s in %s: %s, from %.0f %.0f (%.0f by %.0f) to %.0f %.0f (%.0f by %.0f)\n",
		             now.m_name.c_str( ), now.m_parent_name.c_str( ), what, static_cast< double >( before.m_left ),
		             static_cast< double >( before.m_top ), static_cast< double >( before.m_width ),
		             static_cast< double >( before.m_height ), static_cast< double >( now.m_left ),
		             static_cast< double >( now.m_top ), static_cast< double >( now.m_width ),
		             static_cast< double >( now.m_height ) );
	}
}
