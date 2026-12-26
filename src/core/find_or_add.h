#pragma once

#include "config.h"

// adding a setting that may be there already.
namespace p2sr {
	// the setting with this name, added when it isn't there yet: a feature may be installed again on the same Config.
	// invalid_setting when it can't be added.
	inline setting_id_t find_or_add( Config& config, const setting_info_t& info ) {
		const setting_id_t found = config.find( info.m_name );
		return found != invalid_setting ? found : config.add( info );
	}

	// an older setting, there only so that the value a file has for it is read. it is state, so Settings leaves it out.
	inline setting_id_t find_or_add_old( Config& config, setting_info_t info ) {
		info.m_store = setting_store_t::state;
		return find_or_add( config, info );
	}
}
