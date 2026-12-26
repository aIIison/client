#pragma once

#include "config.h"
#include "settings/settings_model.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <RmlUi/Core.h>

namespace p2sr::tests {
	// a clock the test moves, so that a tween or a fade is over when it is measured. what RmlUi logs isn't shown.
	struct moving_clock_t final : Rml::SystemInterface {
		double m_time{ };

		double GetElapsedTime( ) override {
			return m_time;
		}

		bool LogMessage( Rml::Log::Type, const Rml::String& ) override {
			return true;
		}
	};

	struct list_render_t final : Rml::RenderInterface {
		Rml::CompiledGeometryHandle CompileGeometry( Rml::Span< const Rml::Vertex >, Rml::Span< const int > ) override {
			return 1;
		}

		void RenderGeometry( Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle ) override {
		}

		void ReleaseGeometry( Rml::CompiledGeometryHandle ) override {
		}

		Rml::TextureHandle LoadTexture( Rml::Vector2i&, const Rml::String& ) override {
			return 0;
		}

		Rml::TextureHandle GenerateTexture( Rml::Span< const Rml::byte >, Rml::Vector2i ) override {
			return 1;
		}

		void ReleaseTexture( Rml::TextureHandle ) override {
		}

		void EnableScissorRegion( bool ) override {
		}

		void SetScissorRegion( Rml::Rectanglei ) override {
		}
	};

	// a config like a real one: two client sections, a mod registered
	// before the second client section, every type.
	inline void add_settings_fixture( Config& config ) {
		config.add( { "timer_visible", "client", "Full game timer", "Show the timer", "Shows the timer.",
		              setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
		config.add( { "zeta_enabled", "zeta", "Display", "Show zeta", "A mod setting.", setting_type_t::toggle, 0.0,
		              0.0, 0.0, nullptr } );
		config.add( { "timer_digits", "client", "Full game timer", "Decimal places", "Digits after the point.",
		              setting_type_t::integer, 3.0, 0.0, 3.0, nullptr } );
		config.add( { "sample_scale", "client", "HUD", "HUD scale", "Scales the HUD.", setting_type_t::decimal, 1.0,
		              0.5, 2.0, nullptr } );
		config.add(
		    { "demo_name", "client", "", "Demo name", "Names demos.", setting_type_t::text, 0.0, 0.0, 0.0, "run" } );
		config.add(
		    { "zeta_restart", "zeta", "Binds", "Restart", "Restarts.", setting_type_t::key, 29.0, 0.0, 0.0, nullptr } );
		config.add( { "alpha_reset", "alpha", "Binds", "Reset alpha", "Another mod.", setting_type_t::key, 29.0, 0.0,
		              0.0, nullptr } );
	}

	// rows as "kind:label" for an order check.
	inline std::string settings_outline( const settings::SettingsModel& model ) {
		std::string outline;

		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			const settings::row_t& row = model.rows( )[ index ];
			outline += std::to_string( row.m_kind ) + ":" + row.m_label + "|";
		}

		return outline;
	}

	// the screen's row of a setting; null when it isn't shown.
	inline const settings::row_t* row_of( const settings::SettingsModel& model, setting_id_t setting ) {
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			if( model.rows( )[ index ].m_id == static_cast< std::int32_t >( setting ) )
				return &model.rows( )[ index ];
		}

		return nullptr;
	}

	// search results as "kind:label|" for an order check.
	inline std::string search_outline( const settings::SettingsSearch& search ) {
		std::string outline;

		for( std::size_t index = 0; index < *search.result_count( ); ++index ) {
			const settings::search_result_t& result = search.results( )[ index ];
			outline += std::to_string( result.m_kind ) + ":" + result.m_label + "|";
		}

		return outline;
	}

	// every page of a settings list, for the search.
	inline void list_entries( void* context, settings::search_add_fn_t add, void* sink ) {
		const settings::SettingsModel& list = *static_cast< const settings::SettingsModel* >( context );

		for( std::size_t page = 0; page < list.page_count( ); ++page )
			list.search_entries( page, add, sink );
	}

	// the list's own rows as a search source: every page's, in order.
	inline settings::search_source_t list_source( const settings::SettingsModel& model ) {
		settings::search_source_t source{ };
		source.m_entries = list_entries;
		source.m_context = const_cast< settings::SettingsModel* >( &model );
		return source;
	}

	inline bool shown( void ( *format )( std::int64_t, char*, std::size_t ), std::int64_t value,
	                   const char* expected ) {
		char text[ 32 ]{ };
		format( value, text, sizeof( text ) );

		return std::strcmp( text, expected ) == 0;
	}
}
