#include "timeline_element.h"

#include "graph_element.h"
#include "length_motion.h"
#include "line_mesh.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		// -- its looks, sizes in dp --

		// the handle: a square above the curve on a line down to its bottom.
		constexpr float handle_size{ 16.0f };
		constexpr float handle_width{ 3.0f };

		// the curve's line, its soft edge, and the line it stands on.
		constexpr float line_width{ 1.75f };
		constexpr float edge_width{ 0.75f };
		constexpr float base_height{ 1.0f };

		// a mark's dashed line.
		constexpr float mark_width{ 1.0f };
		constexpr float dash_length{ 3.0f };
		constexpr float dash_step{ 7.0f };

		// the theme's colours.
		const Rml::Colourb white{ 0xF2, 0xF4, 0xF5 };
		const Rml::Colourb grey{ 0xAE, 0xB6, 0xBC };
		const Rml::Colourb blue{ 0x1C, 0x86, 0xE0 };

		const Rml::Colourb skipped_area{ 0xFF, 0xFF, 0xFF, 0x29 };
		const Rml::Colourb played_area{ 0xFF, 0xFF, 0xFF, 0x57 };
		const Rml::Colourb base_line{ 0xFF, 0xFF, 0xFF, 0x59 };
		const Rml::Colourb mark_line{ 0xF2, 0xF4, 0xF5, 0x99 };

		// as long as a slider's knob takes.
		constexpr double glide_seconds{ 0.12 };

		class TimelineElement final : public Rml::Element {
		public:
			explicit TimelineElement( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				m_moved = m_moved || changed.count( "place" ) || changed.count( "watched-from" ) ||
				          changed.count( "watched-to" );

				if( changed.count( "curve" ) ) {
					m_curve = GetAttribute< Rml::String >( "curve", "" );
					m_dirty = true;
				}

				if( changed.count( "marks" ) ) {
					read_marks( GetAttribute< Rml::String >( "marks", "" ) );
					m_dirty = true;
				}
			}

			void OnPropertyChange( const Rml::PropertyIdSet& changed ) override {
				Rml::Element::OnPropertyChange( changed );

				if( changed.Contains( Rml::PropertyId::Opacity ) )
					m_dirty = true;
			}

			void OnResize( ) override {
				m_dirty = true;
			}

			void OnDpRatioChange( ) override {
				m_dirty = true;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( m_moved )
					move( );

				if( !m_place.moving( ) && !m_from.moving( ) && !m_to.moving( ) )
					return;

				m_place.advance( );
				m_from.advance( );
				m_to.advance( );
				m_dirty = true;
				GetContext( )->RequestNextUpdate( 0.0 );
			}

			void OnRender( ) override {
				if( m_dirty )
					build( );

				m_geometry.Render( GetAbsoluteOffset( Rml::BoxArea::Content ) );
			}

			void ProcessDefaultAction( Rml::Event& event ) override {
				Rml::Element::ProcessDefaultAction( event );

				switch( event.GetId( ) ) {
				case Rml::EventId::Mousedown:
					if( event.GetParameter< int >( "button", 0 ) == 0 )
						slide( event );

					break;

				case Rml::EventId::Dragstart:
					m_dragging = true;
					break;

				case Rml::EventId::Drag:
					slide( event );
					break;

				case Rml::EventId::Dragend:
					m_dragging = false;
					break;

				default:
					break;
				}
			}

		private:
			// -- what it shows --

			void read_marks( const Rml::String& places ) {
				const char* text = places.c_str( );
				char*       end{ };
				m_marks.clear( );

				for( float place = std::strtof( text, &end ); end != text; place = std::strtof( text, &end ) ) {
					m_marks.push_back( place );
					text = end;
				}
			}

			// the place under the mouse to the model. a tilted panel's point is another one than the screen's.
			void slide( Rml::Event& event ) {
				const float   width = GetClientWidth( );
				Rml::Vector2f at{ event.GetParameter< float >( "mouse_x", 0.0f ),
				                  event.GetParameter< float >( "mouse_y", 0.0f ) };

				if( width <= 0.0f || !Project( at ) )
					return;

				const float place = std::clamp( ( at.x - GetAbsoluteLeft( ) ) / width, 0.0f, 1.0f );
				DispatchEvent( "slide", { { "place", Rml::Variant( place ) } } );
			}

			// one that just showed is where it belongs at once, and one that is dragged stays under the mouse.
			void move( ) {
				const bool at_once = m_dragging || !m_shown || !IsVisible( true );

				set( m_place, "place", at_once );
				set( m_from, "watched-from", at_once );
				set( m_to, "watched-to", at_once );

				m_moved = false;
				m_shown = true;
				m_dirty = true;
			}

			void set( LengthMotion& motion, const char* attribute, bool at_once ) {
				const float to = std::clamp( GetAttribute< float >( attribute, 0.0f ), 0.0f, 1.0f );

				if( at_once )
					motion.stay( to );
				else if( to != motion.to( ) )
					motion.go( to );
			}

			// -- drawing it --

			// everything, into the mesh the last build used (its storage is kept).
			void build( ) {
				m_dirty = false;

				Rml::RenderManager* render = GetRenderManager( );
				if( !render )
					return;

				Rml::Mesh mesh = m_geometry.Release( Rml::Geometry::ReleaseMode::ClearMesh );

				m_size    = GetBox( ).GetSize( Rml::BoxArea::Content );
				m_dp      = Rml::ElementUtilities::GetDensityIndependentPixelRatio( this );
				m_opacity = GetComputedValues( ).opacity( );

				if( m_curve.size( ) >= 2 && m_size.x > 0.0f && m_size.y > 0.0f ) {
					add_part( mesh, 0.0f, m_from.shown( ), skipped_area, grey );
					add_part( mesh, m_from.shown( ), m_to.shown( ), blue, blue );
					add_part( mesh, m_to.shown( ), 1.0f, played_area, white );

					add_box( mesh, { 0.0f, m_size.y - base_height * m_dp }, m_size, shade( base_line ) );
					add_marks( mesh );
					add_handle( mesh );
				}

				m_geometry = render->MakeGeometry( std::move( mesh ) );
			}

			Rml::ColourbPremultiplied shade( Rml::Colourb colour ) const {
				return colour.ToPremultiplied( m_opacity );
			}

			// where the curve is at a place, between two of its points too.
			Rml::Vector2f curve_at( float place ) const {
				const float       along = place * static_cast< float >( m_curve.size( ) - 1 );
				const std::size_t index = std::min( static_cast< std::size_t >( along ), m_curve.size( ) - 2 );
				const float       part  = along - static_cast< float >( index );
				const float       from  = std::max( graph_fraction( m_curve[ index ] ), 0.0f );
				const float       to    = std::max( graph_fraction( m_curve[ index + 1 ] ), 0.0f );

				// the handle's square has the room above it.
				const float top = handle_size * m_dp;
				return { place * m_size.x, m_size.y - ( m_size.y - top ) * ( from + ( to - from ) * part ) };
			}

			// the curve from one place to another: its area and its line.
			void add_part( Rml::Mesh& mesh, float from, float to, Rml::Colourb area, Rml::Colourb line ) {
				if( to <= from )
					return;

				const float step = 1.0f / static_cast< float >( m_curve.size( ) - 1 );
				m_points.clear( );
				m_points.push_back( curve_at( from ) );

				// the curve's own points between the two.
				for( std::size_t index = static_cast< std::size_t >( from / step ) + 1; index < m_curve.size( ); ++index ) {
					const float place = static_cast< float >( index ) * step;
					if( place >= to )
						break;

					m_points.push_back( curve_at( place ) );
				}

				m_points.push_back( curve_at( to ) );

				const line_look_t look{ shade( line ), line_width * m_dp * 0.5f, edge_width * m_dp };
				add_area( mesh, m_points.data( ), m_points.size( ), m_size.y, shade( area ) );
				add_line( mesh, m_points.data( ), m_points.size( ), look );
			}

			// a dashed line for each, from the curve's top to its bottom.
			void add_marks( Rml::Mesh& mesh ) {
				for( const float place : m_marks ) {
					for( float y = handle_size * m_dp; y < m_size.y; y += dash_step * m_dp )
						add_upright( mesh, place, mark_width, y, std::min( y + dash_length * m_dp, m_size.y ), mark_line );
				}
			}

			void add_handle( Rml::Mesh& mesh ) {
				const float place = m_place.shown( );
				add_upright( mesh, place, handle_width, handle_size * m_dp, m_size.y, white );
				add_upright( mesh, place, handle_size, 0.0f, handle_size * m_dp, white );
			}

			// a box around a place, so wide, from one height to another.
			void add_upright( Rml::Mesh& mesh, float place, float width, float top, float bottom, Rml::Colourb colour ) {
				const float middle = place * m_size.x;
				const float half   = width * m_dp * 0.5f;
				add_box( mesh, { middle - half, top }, { middle + half, bottom }, shade( colour ) );
			}

			// the speeds, as the model gave them, and the places of what happens.
			Rml::String          m_curve;
			std::vector< float > m_marks;

			// the handle's place, and the part the player watches.
			LengthMotion m_place{ glide_seconds };
			LengthMotion m_from{ glide_seconds };
			LengthMotion m_to{ glide_seconds };

			bool m_moved{ };  // the model put one of them elsewhere
			bool m_shown{ };  // they were shown before
			bool m_dragging{ };

			// what the last build drew.
			Rml::Geometry                m_geometry;
			std::vector< Rml::Vector2f > m_points;  // one part's; kept for its storage
			Rml::Vector2f                m_size;
			float                        m_dp{ 1.0f };
			float                        m_opacity{ 1.0f };
			bool                         m_dirty{ true };
		};
	}

	void register_timeline_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< TimelineElement >;
		Rml::Factory::RegisterElementInstancer( "timeline", instancer );
	}
}
