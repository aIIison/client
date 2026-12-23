#include "graph_element.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		// the line's width and its soft edge, in dp, and how strong the fill
		// (at the graph's top, fading evenly to nothing at the bottom) and
		// the middle guide are.
		constexpr float line_width{ 1.5f };
		constexpr float edge_width{ 0.75f };
		constexpr float fill_alpha{ 0.4f };
		constexpr float guide_alpha{ 0.18f };

		// a join's offset may grow this much past half the line's width.
		constexpr float miter_limit{ 3.0f };

		Rml::Vector2f normalized( Rml::Vector2f value ) noexcept {
			const float length = std::sqrt( value.x * value.x + value.y * value.y );
			return length > 0.0f ? Rml::Vector2f{ value.x / length, value.y / length } : Rml::Vector2f{ 0.0f, -1.0f };
		}

		// two triangles over four vertices given row by row.
		void add_quad( Rml::Mesh& mesh, int a, int b, int c, int d ) {
			mesh.indices.insert( mesh.indices.end( ), { a, b, c, c, b, d } );
		}

		void add_vertex( Rml::Mesh& mesh, Rml::Vector2f position, Rml::ColourbPremultiplied colour ) {
			mesh.vertices.push_back( { position, colour, { 0.0f, 0.0f } } );
		}

		// one build of a graph: its values over its box, and how the line looks.
		struct plot_t {
			const Rml::String* m_values{ };  // null without any
			Rml::Vector2f      m_size;
			Rml::Colourb       m_colour;
			float              m_opacity{ };
			float              m_half{ };  // half the line's width, pixels
			float              m_edge{ };  // its soft edge

			std::size_t count( ) const noexcept {
				return m_values ? m_values->size( ) : 0;
			}

			bool shows( std::size_t index ) const noexcept {
				return graph_fraction( ( *m_values )[ index ] ) >= 0.0f;
			}

			// where a point is drawn: the line stays inside the box at the top and the bottom.
			Rml::Vector2f point( std::size_t index ) const noexcept {
				const float inset    = m_half + m_edge;
				const float step     = m_size.x / static_cast< float >( count( ) - 1 );
				const float fraction = graph_fraction( ( *m_values )[ index ] );

				return { step * static_cast< float >( index ),
				         inset + ( m_size.y - 2.0f * inset ) * ( 1.0f - fraction ) };
			}
		};

		// the guide across the middle: one pixel, on a whole pixel.
		void add_guide( Rml::Mesh& mesh, const plot_t& plot ) {
			const float                     middle = std::floor( plot.m_size.y * 0.5f );
			const Rml::ColourbPremultiplied guide  = plot.m_colour.ToPremultiplied( plot.m_opacity * guide_alpha );
			const int                       first  = static_cast< int >( mesh.vertices.size( ) );
			add_vertex( mesh, { 0.0f, middle }, guide );
			add_vertex( mesh, { plot.m_size.x, middle }, guide );
			add_vertex( mesh, { 0.0f, middle + 1.0f }, guide );
			add_vertex( mesh, { plot.m_size.x, middle + 1.0f }, guide );
			add_quad( mesh, first, first + 1, first + 2, first + 3 );
		}

		// the fill under a run of points, down to the bottom. its strength goes
		// with the height alone, the same in every column, so a spike leaves no
		// streak in it.
		void add_fill( Rml::Mesh& mesh, const plot_t& plot, std::size_t start, std::size_t end ) {
			const float                     bottom = plot.m_size.y;
			const Rml::ColourbPremultiplied none   = plot.m_colour.ToPremultiplied( 0.0f );
			const int                       first  = static_cast< int >( mesh.vertices.size( ) );

			for( std::size_t index = start; index < end; ++index ) {
				// a column: the line, stronger the higher it is, down to nothing at the bottom.
				const Rml::Vector2f at       = plot.point( index );
				const float         strength = std::clamp( 1.0f - at.y / bottom, 0.0f, 1.0f );
				add_vertex( mesh, at, plot.m_colour.ToPremultiplied( plot.m_opacity * fill_alpha * strength ) );
				add_vertex( mesh, { at.x, bottom }, none );

				// joined to the column before it.
				if( index > start ) {
					const int vertex = first + static_cast< int >( ( index - start ) * 2 );
					add_quad( mesh, vertex - 2, vertex, vertex - 1, vertex + 1 );
				}
			}
		}

		// the line through a run of points, its two soft edges fading out.
		void add_line( Rml::Mesh& mesh, const plot_t& plot, std::size_t start, std::size_t end ) {
			const Rml::ColourbPremultiplied line  = plot.m_colour.ToPremultiplied( plot.m_opacity );
			const Rml::ColourbPremultiplied none  = plot.m_colour.ToPremultiplied( 0.0f );
			const int                       first = static_cast< int >( mesh.vertices.size( ) );

			for( std::size_t index = start; index < end; ++index ) {
				// the directions into the point and out of it; a run's ends have only one.
				const Rml::Vector2f at     = plot.point( index );
				const Rml::Vector2f before = index > start ? normalized( at - plot.point( index - 1 ) )
				                                           : normalized( plot.point( index + 1 ) - at );
				const Rml::Vector2f after  = index + 1 < end ? normalized( plot.point( index + 1 ) - at ) : before;

				// each point's offset across the line, mitred between its two
				// segments so the width stays even through a bend.
				const Rml::Vector2f across = normalized( { -( before.y + after.y ), before.x + after.x } );
				const float         cosine = std::max( std::fabs( across.x * -before.y + across.y * before.x ),
				                                       1.0f / miter_limit );
				const float         inner  = plot.m_half / cosine;
				const float         outer  = ( plot.m_half + plot.m_edge ) / cosine;
				add_vertex( mesh, at + across * outer, none );
				add_vertex( mesh, at + across * inner, line );
				add_vertex( mesh, at - across * inner, line );
				add_vertex( mesh, at - across * outer, none );

				if( index == start )
					continue;

				// joined to the point before it: an edge, the line and an edge.
				const int vertex = first + static_cast< int >( ( index - start ) * 4 );

				for( int strip = 0; strip < 3; ++strip )
					add_quad( mesh, vertex - 4 + strip, vertex + strip, vertex - 3 + strip, vertex + 1 + strip );
			}
		}

		// the fill and the line of every run of points; a point alone draws nothing.
		void add_runs( Rml::Mesh& mesh, const plot_t& plot ) {
			std::size_t start = 0;
			while( start < plot.count( ) ) {
				// the next run, up to the first point that is missing.
				while( start < plot.count( ) && !plot.shows( start ) )
					++start;

				std::size_t end = start;
				while( end < plot.count( ) && plot.shows( end ) )
					++end;

				// a line needs two points.
				if( end - start >= 2 ) {
					add_fill( mesh, plot, start, end );
					add_line( mesh, plot, start, end );
				}

				start = end;
			}
		}

		class GraphElement final : public Rml::Element {

		public:
			explicit GraphElement( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnRender( ) override {
				if( m_dirty )
					build( );

				m_geometry.Render( GetAbsoluteOffset( Rml::BoxArea::Content ) );
			}

			void OnResize( ) override {
				m_dirty = true;
			}

			void OnDpRatioChange( ) override {
				m_dirty = true;
			}

			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.find( "values" ) != changed.end( ) )
					m_dirty = true;
			}

			void OnPropertyChange( const Rml::PropertyIdSet& changed ) override {
				Rml::Element::OnPropertyChange( changed );

				if( changed.Contains( Rml::PropertyId::Color ) || changed.Contains( Rml::PropertyId::Opacity ) )
					m_dirty = true;
			}

		private:
			// the values as the document holds them; null when they are no text.
			const Rml::String* values( ) {
				const Rml::Variant* attribute = GetAttribute( "values" );
				if( !attribute || attribute->GetType( ) != Rml::Variant::STRING )
					return nullptr;

				return &attribute->GetReference< Rml::String >( );
			}

			// the guide, the fill and the line, into the mesh the last build
			// used (its storage is kept).
			void build( ) {
				m_dirty = false;

				Rml::RenderManager* render = GetRenderManager( );
				if( !render )
					return;

				// the last mesh's storage is used again.
				Rml::Mesh                  mesh     = m_geometry.Release( Rml::Geometry::ReleaseMode::ClearMesh );
				const Rml::ComputedValues& computed = GetComputedValues( );
				const float                dp       = Rml::ElementUtilities::GetDensityIndependentPixelRatio( this );

				// what to draw, in pixels.
				plot_t plot;
				plot.m_values  = values( );
				plot.m_size    = GetBox( ).GetSize( Rml::BoxArea::Content );
				plot.m_colour  = computed.color( );
				plot.m_opacity = computed.opacity( );
				plot.m_half    = line_width * dp * 0.5f;
				plot.m_edge    = edge_width * dp;

				if( plot.m_size.x <= 0.0f || plot.m_size.y <= 0.0f )
					return;

				add_guide( mesh, plot );
				add_runs( mesh, plot );

				m_geometry = render->MakeGeometry( std::move( mesh ) );
			}

			Rml::Geometry m_geometry;
			bool          m_dirty{ true };
		};
	}

	void register_graph_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< GraphElement >;
		Rml::Factory::RegisterElementInstancer( "graph", instancer );
	}
}
