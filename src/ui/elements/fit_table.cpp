#include "fit_table.h"

#include "page_turn.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

namespace p2sr {
	namespace {
		// the row heights and the gap between rows, as components.rcss sets
		// them for .table.roomy, .table and .table.dense.
		constexpr float roomy_row{ 56.0f };
		constexpr float regular_row{ 40.0f };
		constexpr float row_gap{ 2.0f };

		bool rows_fit( std::int32_t rows, float row, float height_dp ) noexcept {
			return static_cast< float >( rows ) * ( row + row_gap ) - row_gap <= height_dp;
		}

		class FitTable final : public PageTurn {
		public:
			explicit FitTable( const Rml::String& tag ) : PageTurn( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				PageTurn::OnAttributeChange( changed );

				if( changed.count( "rows" ) )
					fit( );
			}

			// the list's own height comes from the screen around it, never
			// from its rows, so a new density doesn't move it again.
			void OnResize( ) override {
				Rml::Element::OnResize( );
				fit( );
			}

		private:
			void fit( ) {
				// how tall is the list, in dp?
				Rml::Context* const context = GetContext( );
				const float         ratio   = context ? context->GetDensityIndependentPixelRatio( ) : 1.0f;
				const std::int32_t  rows    = GetAttribute< int >( "rows", 0 );
				const float         height  = GetBox( ).GetSize( Rml::BoxArea::Content ).y / ( ratio > 0.0f ? ratio : 1.0f );

				// before its first layout the list has no height: wait for it.
				if( height <= 0.0f || ( rows == m_rows && height == m_height ) )
					return;

				m_rows   = rows;
				m_height = height;

				// the theme's class for that density; regular rows have none.
				const table_density_t density = table_density( rows, height );
				SetClass( "roomy", density == table_density_t::roomy );
				SetClass( "dense", density == table_density_t::dense );
			}

			std::int32_t m_rows{ -1 };
			float        m_height{ };
		};
	}

	table_density_t table_density( std::int32_t rows, float height_dp ) noexcept {
		if( rows_fit( rows, roomy_row, height_dp ) )
			return table_density_t::roomy;

		if( rows_fit( rows, regular_row, height_dp ) )
			return table_density_t::regular;

		return table_density_t::dense;
	}

	void register_fit_table_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< FitTable >;
		Rml::Factory::RegisterElementInstancer( "fit-table", instancer );
	}
}
