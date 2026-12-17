#pragma once

#include "routes.h"

#include <string>
#include <vector>

// srconfigs' viewsnap.cfg read into routes (docs/viewsnaps-plan.md, "Data
// model"): each map's sar_on_load lines that define __viewsnap_1,
// __viewsnap_2... become one route per place, with the steps' viewsnap,
// sens_horiz_only_snap or set_sens and their __viewsnap_setnext hints. The
// place comes from cond (through the SAR import's condition reader),
// cm_only, non_cm_only, cat_only and non_cat_only; a cond on one of
// srconfigs' choice svars (?viewsnap_crazy_box=easy) names the route's
// variant. The section's title comment names it. Lines with no map, and
// steps that only reset_sens, are left out. Only the meaning is srconfigs';
// the reading is our own. tools/viewsnaps_import converts it once into the
// shipped base set; the client never reads srconfigs at runtime.
namespace p2sr::viewsnaps {
	// the base set's credit, in each of its files (THIRD_PARTY_NOTICES.md).
	inline constexpr const char* srconfigs_credit{
	    "Converted from srconfigs' viewsnap.cfg (https://github.com/p2sr/srconfigs, commit e27e63b) by tools/viewsnaps_import. srconfigs is released under the "
	    "Unlicense; thanks to its authors and the runners who found these snaps." };

	std::vector< snap_route_t > parse_srconfigs_routes( const std::string& text );
}
