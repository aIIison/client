#pragma once

#include "routes.h"

#include <string>
#include <vector>

// srconfigs' viewsnap.cfg read into routes (docs/viewsnaps-plan.md, "Data model"): the lines that
// define a map's __viewsnap_1, __viewsnap_2... become one route per place. Only the meaning is
// srconfigs'; the reading is our own.
namespace p2sr::viewsnaps {
	// the base set's credit, in each of its files (THIRD_PARTY_NOTICES.md),
	// naming the srconfigs commit it was converted from.
	std::string srconfigs_credit( const std::string& commit );

	std::vector< snap_route_t > parse_srconfigs_routes( const std::string& text );
}
