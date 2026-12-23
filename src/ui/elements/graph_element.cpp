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

		void add_quad( Rml::Mesh& mesh, int a, int b, int c, int d ) {
			mesh.indices.insert( mesh.indices.end( ), { a, b, c, c, b, d } );
		}

		void add_vertex( Rml::Mesh& mesh, Rml::Vector2f position, Rml::ColourbPremultiplied colour ) {
			mesh.vertices.push_back( { position, colour, { 0.0f, 0.0f } } );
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
			// the guide, the fill and the line of every run of points, into
			// the mesh the last build used (its storage is kept).
			void build( ) {
				m_dirty                    = false;
				Rml::RenderManager* render = GetRenderManager( );
				if( !render )
					return;

				Rml::Mesh                  mesh     = m_geometry.Release( Rml::Geometry::ReleaseMode::ClearMesh );
				const Rml::ComputedValues& computed = GetComputedValues( );
				const Rml::Colourb         colour   = computed.color( );
				const float                opacity  = computed.opacity( );
				const Rml::Vector2f        size     = GetBox( ).GetSize( Rml::BoxArea::Content );
				const float                dp       = Rml::ElementUtilities::GetDensityIndependentPixelRatio( this );

				if( size.x <= 0.0f || size.y <= 0.0f )
					return;

				// the guide across the middle: one pixel, on a whole pixel.
				const float                     middle = std::floor( size.y * 0.5f );
				const Rml::ColourbPremultiplied guide  = colour.ToPremultiplied( opacity * guide_alpha );
				const int                       first  = static_cast< int >( mesh.vertices.size( ) );
				add_vertex( mesh, { 0.0f, middle }, guide );
				add_vertex( mesh, { size.x, middle }, guide );
				add_vertex( mesh, { 0.0f, middle + 1.0f }, guide );
				add_vertex( mesh, { size.x, middle + 1.0f }, guide );
				add_quad( mesh, first, first + 1, first + 2, first + 3 );

				const Rml::Variant* attribute = GetAttribute( "values" );

				const Rml::String* values = attribute && attribute->GetType( ) == Rml::Variant::STRING
				                                ? &attribute->GetReference< Rml::String >( )
				                                : nullptr;
				if( values && values->size( ) >= 2 ) {
					// the line stays inside the box at the top and the bottom.
					const float half  = line_width * dp * 0.5f;
					const float edge  = edge_width * dp;
					const float inset = half + edge;
					const float step  = size.x / static_cast< float >( values->size( ) - 1 );
					const auto  point = [ & ]( std::size_t index ) {
                        const float fraction = graph_fraction( ( *values )[ index ] );
                        return Rml::Vector2f{ step * static_cast< float >( index ),
                                              inset + ( size.y - 2.0f * inset ) * ( 1.0f - fraction ) };
					};

					std::size_t start = 0;
					while( start < values->size( ) ) {
						while( start < values->size( ) && graph_fraction( ( *values )[ start ] ) < 0.0f )
							++start;

						std::size_t end = start;
						while( end < values->size( ) && graph_fraction( ( *values )[ end ] ) >= 0.0f )
							++end;

						if( end - start >= 2 )
							add_run( mesh, point, start, end, size.y, half, edge, colour, opacity );

						start = end;
					}
				}

				m_geometry = render->MakeGeometry( std::move( mesh ) );
			}

			// one run of points, start to end: the fill from the line down to
			// the bottom, then the line over it, its two soft edges fading out.
			// the fill's strength goes with the height alone, the same in
			// every column, so a spike leaves no streak in it.
			template < typename point_fn_t >
			static void add_run( Rml::Mesh& mesh, const point_fn_t& point, std::size_t start, std::size_t end,
			                     float bottom, float half, float edge, Rml::Colourb colour, float opacity ) {
				const Rml::ColourbPremultiplied line       = colour.ToPremultiplied( opacity );
				const Rml::ColourbPremultiplied none       = colour.ToPremultiplied( 0.0f );
				const int                       fill_first = static_cast< int >( mesh.vertices.size( ) );

				for( std::size_t index = start; index < end; ++index ) {
					const Rml::Vector2f at = point( index );
					add_vertex( mesh, at,
					            colour.ToPremultiplied( opacity * fill_alpha *
					                                    std::clamp( 1.0f - at.y / bottom, 0.0f, 1.0f ) ) );
					add_vertex( mesh, { at.x, bottom }, none );

					if( index > start ) {
						const int vertex = fill_first + static_cast< int >( ( index - start ) * 2 );
						add_quad( mesh, vertex - 2, vertex, vertex - 1, vertex + 1 );
					}
				}

				// each point's offset across the line, mitred between its two
				// segments so the width stays even through a bend.
				const int line_first = static_cast< int >( mesh.vertices.size( ) );

				for( std::size_t index = start; index < end; ++index ) {
					const Rml::Vector2f at     = point( index );
					const Rml::Vector2f before = index > start ? normalized( at - point( index - 1 ) )
					                                           : normalized( point( index + 1 ) - at );
					const Rml::Vector2f after  = index + 1 < end ? normalized( point( index + 1 ) - at ) : before;
					const Rml::Vector2f across = normalized( { -( before.y + after.y ), before.x + after.x } );
					const float         cosine = std::max( std::fabs( across.x * -before.y + across.y * before.x ),
					                                       1.0f / miter_limit );
					const float         inner  = half / cosine;
					const float         outer  = ( half + edge ) / cosine;
					add_vertex( mesh, at + across * outer, none );
					add_vertex( mesh, at + across * inner, line );
					add_vertex( mesh, at - across * inner, line );
					add_vertex( mesh, at - across * outer, none );

					if( index > start ) {
						const int vertex = line_first + static_cast< int >( ( index - start ) * 4 );

						for( int strip = 0; strip < 3; ++strip )
							add_quad( mesh, vertex - 4 + strip, vertex + strip, vertex - 3 + strip,
							          vertex + 1 + strip );
					}
				}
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
