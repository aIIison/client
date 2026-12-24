#pragma once

namespace p2sr {

	// what differs on Linux, beside the Windows value in a declaration; one without it holds on both. there are two:
	// a signature, and a slot as in Virtual< void( ), 1, on_linux( 0 ) >.
	struct linux_signature_t {
		const char* m_text;
	};

	constexpr linux_signature_t on_linux( const char* signature ) noexcept {
		return { signature };
	}

	constexpr int on_linux( int slot ) noexcept {
		return slot;
	}

}
