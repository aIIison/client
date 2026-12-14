#include "raw_input.h"

// Linux has no raw input thread yet: the game reads the mouse through SDL
// there, without a window message per report (#1162, docs/re/raw_mouse.md).
// start always fails, so the row stays unavailable.
namespace p2sr::os {
	struct RawInputThread::impl_t {
	};

	RawInputThread::RawInputThread( ) = default;

	RawInputThread::~RawInputThread( ) = default;

	bool RawInputThread::start( void*, RawMouseDeltas* ) {
		return false;
	}

	void RawInputThread::stop( ) {
	}

	bool RawInputThread::running( ) const noexcept {
		return false;
	}

	void RawInputThread::set_game_capture( bool ) noexcept {
	}

	void RawInputThread::reclaim( ) noexcept {
	}

	bool RawInputThread::legacy_off( ) const noexcept {
		return false;
	}

	std::uint64_t RawInputThread::reports( ) const noexcept {
		return 0;
	}

	std::uint64_t RawInputThread::batches( ) const noexcept {
		return 0;
	}

	std::uint64_t RawInputThread::reclaims( ) const noexcept {
		return 0;
	}

	const char* RawInputThread::problem( ) const noexcept {
		return "not ported to this OS yet";
	}

	bool RawInputThread::game_registered( ) const noexcept {
		return false;
	}

	std::uint32_t RawInputThread::game_flags( ) const noexcept {
		return 0;
	}
}
