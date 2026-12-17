#include "routes.h"

namespace p2sr::viewsnaps {
	bool route_holds( const snap_route_t& route, const settings::here_t& here, const std::string& category ) noexcept {
		if( !settings::place_holds( route.m_places, here ) )
			return false;

		return route.m_category.empty( ) || ( category == route.m_category ) != route.m_not_category;
	}
}
