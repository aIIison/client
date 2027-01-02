#pragma once

namespace p2sr::tests {
	// a private member, for what a test can't see from outside, so that src has no getter for it: as check.*g_version, after
	//     namespace { std::string UpdateCheck::* g_version{ }; }
	//     template struct private_member_t< g_version, &UpdateCheck::m_version >;
	template < auto& pointer, auto member >
	struct private_member_t {
		static inline const bool filled_in = ( pointer = member, true );
	};
}
