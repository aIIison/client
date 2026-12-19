#include "modpack_approval.h"

// the modpacks the speedrun moderators approved for Run mode (#1013), by
// content: each one's files and their BLAKE3 hashes, in path order. add one only
// once the moderators approved it, from what p2sr_modpacks_manifest <name>
// prints for the approved copy, and say which moderator approved it in a
// comment above its files. none is approved yet.
namespace p2sr::modpacks {
	namespace {
		constexpr approved_pack_t approved_list[]{
		    { nullptr, nullptr, 0 },
		};
	}

	const approved_pack_t* approved_modpacks( ) noexcept {
		return approved_list;
	}
}
