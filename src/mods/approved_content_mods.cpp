// the approved content mods: a run with any other one loaded is unverified. an entry is the mod's id and its hash
// (content_files.h), which the log says when it loads.
#include "first_party_mods.h"

namespace p2sr::mods {
	const approved_content_t* approved_content_mods( ) noexcept {
		static const approved_content_t list[]{
		    // the SDK's example, as p2sr_add_mod lays it out.
		    { "hud_theme", "7f26017ee38dffa6262034f83e4c5f6a3dde16bfc05fa49f17c074815043819f" },
		    { nullptr, nullptr },
		};

		return list;
	}

	bool approved_content( const approved_content_t* list, const std::string& id, const std::string& hash ) noexcept {
		if( hash.empty( ) )
			return false;

		for( const approved_content_t* entry = list; entry && entry->m_id; ++entry ) {
			if( id == entry->m_id && hash == entry->m_hash )
				return true;
		}

		return false;
	}
}
