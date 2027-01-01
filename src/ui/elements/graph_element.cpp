#include "graph_element.h"

#include "line_mesh.h"

#include <RmlUi/Core.h>

#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		// the line's width and its soft edge, in dp.
		constexpr float line_width{ 1.5f };
		constexpr float edge_width{ 0.75f };

		// one build of a graph: its values over its box, and how the line looks.
		struct plot_t {
			const Rml::String* m_values{ };  // null without any
			Rml::Vector2f      m_size;
			line_look_t        m_look;

			std::size_t count( ) const noexcept {
				return m_values ? m_values->size( ) : 0;
			}

			bool shows( std::size_t index ) const noexcept {
				return graph_fraction( ( *m_values )[ index ] ) >= 0.0f;
			}

			// where a point is drawn: the line stays inside the box at the top and the bottom.
			Rml::Vector2f point( std::size_t index ) const noexcept {
				const float inset    = m_look.m_half + m_look.m_edge;
				const float step     = m_size.x / static_cast< float >( count( ) - 1 );
				const float fraction = graph_fraction( ( *m_values )[ index ] );

				return { step * static_cast< float >( index ),
				         inset + ( m_size.y - 2.0f * inset ) * ( 1.0f - fraction ) };
			}
		};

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

			// the line, into the mesh the last build used (its storage is kept).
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
				plot.m_values = values( );
				plot.m_size   = GetBox( ).GetSize( Rml::BoxArea::Content );
				plot.m_look   = { computed.color( ).ToPremultiplied( computed.opacity( ) ), line_width * dp * 0.5f,
				                  edge_width * dp };

				if( plot.m_size.x <= 0.0f || plot.m_size.y <= 0.0f )
					return;

				add_runs( mesh, plot );

				m_geometry = render->MakeGeometry( std::move( mesh ) );
			}

			// the line of every run of points; a point alone draws nothing.
			void add_runs( Rml::Mesh& mesh, const plot_t& plot ) {
				m_points.clear( );

				for( std::size_t index = 0; index < plot.count( ); ++index ) {
					if( plot.shows( index ) ) {
						m_points.push_back( plot.point( index ) );
						continue;
					}

					// one is missing: the line breaks there.
					add_line( mesh, m_points.data( ), m_points.size( ), plot.m_look );
					m_points.clear( );
				}

				add_line( mesh, m_points.data( ), m_points.size( ), plot.m_look );
			}

			Rml::Geometry                m_geometry;
			std::vector< Rml::Vector2f > m_points;  // one run's; kept for its storage
			bool                         m_dirty{ true };
		};
	}

	void register_graph_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< GraphElement >;
		Rml::Factory::RegisterElementInstancer( "graph", instancer );
	}
}
