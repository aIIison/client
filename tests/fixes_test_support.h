#pragma once

#include "address.h"
#include "display_hooks.h"
#include "feature_table.h"
#include "json.h"
#include "pattern.h"
#include "signature.h"
#include "settings/feature_settings.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

// what the tests of the fixes and of signatures share.
namespace p2sr::tests {
	// whether this OS has a signature and it parses.
	inline bool holds( const Signature& signature ) {
		return signature.ported( ) && !pattern::parse( parse_marks( signature.text( ) ).m_bytes.c_str( ) ).empty( );
	}

	// whether a pattern matches the bytes one build recorded, at their start.
	inline bool matches_recorded( const char* bytes, const std::uint8_t* recorded, std::size_t size ) {
		return bytes && pattern::find( Address( recorded ), size, pattern::parse( bytes ) ) == Address( recorded );
	}

	// what a declaration's signature finds in the bytes one build recorded; null when it isn't in them.
	template < std::size_t size >
	found_signature_t find_recorded( const Signature& signature, const std::uint8_t ( &bytes )[ size ] ) {
		const marked_signature_t marked = parse_marks( signature.text( ) );
		const Address            place  = pattern::find( Address( bytes ), size, pattern::parse( marked.m_bytes.c_str( ) ) );

		return place ? read_marks( marked, place ) : found_signature_t{ };
	}

	// whether it matches a function's bytes, at their start. prologue is how many bytes a hook moves.
	template < std::size_t size >
	bool fits_recorded( const Signature& signature, const std::uint8_t ( &bytes )[ size ], std::size_t prologue = 0 ) {
		const found_signature_t found = find_recorded( signature, bytes );
		return found.m_address == Address( bytes ) && found.m_prologue == prologue;
	}

	// a DisplayHooks that keeps its Reset listeners as DisplayAdjustments
	// does (two slots, one per context) and runs them at reset( ).
	class TestDisplay final : public DisplayHooks {
	public:
		bool add_reset_listener( reset_listener_fn_t listener, void* context ) noexcept override {
			for( listener_t& slot : m_listeners ) {
				if( slot.m_listener )
					continue;

				slot = { listener, context };
				return true;
			}

			return false;
		}

		void remove_reset_listener( void* context ) noexcept override {
			for( listener_t& slot : m_listeners )
				if( slot.m_context == context )
					slot = { };
		}

		void finish_scaled_view( IDirect3DDevice9*, const RECT& ) override {
		}

		void reset( ) const {
			for( const listener_t& slot : m_listeners )
				if( slot.m_listener )
					slot.m_listener( slot.m_context );
		}

		std::size_t listeners( ) const noexcept {
			return static_cast< std::size_t >(
			    std::count_if( m_listeners.begin( ), m_listeners.end( ),
			                   []( const listener_t& slot ) { return slot.m_listener != nullptr; } ) );
		}

	private:
		struct listener_t {
			reset_listener_fn_t m_listener{ };
			void*               m_context{ };
		};

		std::array< listener_t, 2 > m_listeners{ };
	};

	// -- settings rows --

	// every feature is there.
	inline bool every_feature( void*, feature_t ) {
		return true;
	}

	// the client is in a run.
	inline run_mode_t in_a_run( void* ) {
		return run_mode_t::run;
	}

	// the settings rows' way to a test's client.
	inline settings::FeatureSettings::sources_t row_sources(
	    void* context, decltype( settings::FeatureSettings::sources_t::m_apply ) apply ) {
		settings::FeatureSettings::sources_t sources{ };
		sources.m_context   = context;
		sources.m_apply     = apply;
		sources.m_available = &every_feature;

		return sources;
	}
}
