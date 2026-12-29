#pragma once

// how a message names the coop partner: by name, or as "your partner" while the name isn't known.
namespace p2sr::coop {
	// at the start of a sentence.
	inline const char* partner_at_start( const char* name ) noexcept {
		return name[ 0 ] ? name : "Your partner";
	}

	// inside one.
	inline const char* partner_inside( const char* name ) noexcept {
		return name[ 0 ] ? name : "your partner";
	}
}
