#pragma once

#include "config.h"
#include "routes.h"
#include "upstream.h"

#include <string>
#include <vector>

// the viewsnap base set in user data, as the trigger base sets are
// (docs/viewsnaps-plan.md, "Data model"): <user data>/viewsnaps/base/ is
// installed from the shipped set (<core folder>/viewsnaps/base) on a
// worker and, once a day, replaced by a newer srconfigs commit's
// viewsnap.cfg converted by parse_srconfigs_routes. Only the converted
// snap data is kept; srconfigs itself is never shipped or kept.
// viewsnaps/user/ is never touched.
namespace p2sr::viewsnaps {
	// the repository the base set is converted from, and its file with the snaps.
	inline constexpr const char* base_upstream{ "p2sr/srconfigs" };
	inline constexpr const char* upstream_cfg{ "srconfigs/viewsnap.cfg" };

	// <user data>/viewsnaps/base.
	std::string installed_base( const char* user_data );

	// the base folder to read at start: the installed one unless the shipped
	// set is from a later commit or none is installed yet (the first start,
	// before the worker copied it), then the shipped one.
	std::string base_to_read( const char* shipped, const char* user_data );

	// routes into folder as one <map>.viewsnaps.json per map, crediting
	// commit, plus upstream::manifest_file. tools/viewsnaps_import and the
	// online update both write the base set this way.
	bool write_base( const std::vector< snap_route_t >& routes, const upstream::commit_t& commit,
	                 const std::string& folder );

	// brings <user data>/viewsnaps/base/ up to the shipped set in shipped:
	// when it differs (another commit, a file missing, changed or extra) it
	// is replaced as a whole by a copy. when the installed set came online
	// from a later commit than the shipped one, nothing changes. false when
	// anything couldn't be read or written; result says what.
	bool install_base( const char* shipped, const char* user_data, upstream::install_t& result );

	// upstream::update for <user data>/viewsnaps and base_upstream: a later
	// commit's upstream_cfg converted with parse_srconfigs_routes replaces
	// <user data>/viewsnaps/base/ as a whole. any failure leaves the
	// installed set as it was. blocking: call it on a worker.
	bool update_base( const char* user_data, const upstream::options_t& options, upstream::result_t& result );

	// whether the online update is on: the "viewsnaps_base_updates" setting,
	// on by default, added to config when it isn't there yet.
	bool base_updates_enabled( Config& config );

	// runs install_base once on a worker, then update_base when given options.
	class BaseInstaller : public upstream::Installer {
	public:
		// update is copied; null makes no network request.
		bool start( const char* shipped, const char* user_data, const upstream::options_t* update = nullptr ) {
			return Installer::start( &install_base, &update_base, shipped, user_data, update );
		}
	};
}
