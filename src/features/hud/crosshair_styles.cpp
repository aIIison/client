#include "crosshair_styles.h"

#include "crosshair.h"

#include <cstring>

namespace p2sr::crosshair {
	namespace {
		// on without the row, as it is by default.
		bool row_on( const Config& config, const char* row ) noexcept {
			const setting_id_t setting = config.find( row );
			return setting == invalid_setting || config.toggle( setting );
		}

		bool own_style( const Config& config, const char* setting ) noexcept {
			const setting_id_t style = config.find( setting );
			return style != invalid_setting && std::strcmp( config.text( style ), stock_choice ) != 0;
		}
	}

	bool crosshair_shown( const Config& config ) noexcept {
		return row_on( config, crosshair_row );
	}

	bool indicator_shown( const Config& config ) noexcept {
		return row_on( config, indicator_row );
	}

	bool own_crosshair_style( const Config& config ) noexcept {
		return own_style( config, style_setting );
	}

	bool own_indicator_style( const Config& config ) noexcept {
		return own_style( config, quickhud_style_setting );
	}

	bool crosshair_drawn( const Config& config ) noexcept {
		return crosshair_shown( config ) && own_crosshair_style( config );
	}

	bool indicator_drawn( const Config& config ) noexcept {
		return indicator_shown( config ) && own_indicator_style( config );
	}

	bool crosshair_has_shape( const Config& config ) noexcept {
		return crosshair_drawn( config ) && !chosen_picture( config )[ 0 ];
	}

	bool crosshair_has_arms( const Config& config ) noexcept {
		return crosshair_has_shape( config ) && crosshair_options( config ).m_style != crosshair_style_t::dot;
	}

	bool indicator_has_shape( const Config& config ) noexcept {
		return indicator_drawn( config ) && !chosen_set( config )[ 0 ];
	}

	bool crosshair_has_width( const Config& config ) noexcept {
		return crosshair_shown( config ) && !crosshair_has_shape( config );
	}

	bool any_shown( const Config& config ) noexcept {
		return crosshair_shown( config ) || indicator_shown( config );
	}

	bool any_drawn( const Config& config ) noexcept {
		return crosshair_drawn( config ) || indicator_drawn( config );
	}
}
