#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

// the interface scale (#1075): how many pixels one dp takes on the menus,
// the screens and the HUD editor's own panels. A 1080-pixel-high screen is the
// base, 1 px per dp. Above it the UI grows with the height (1440p 1.33,
// 2160p 2), so a 16:9 screen always has the same 1920 dp of width and a menu
// looks the same size at any resolution (#1087); the screens keep their side
// panels and content at fixed widths, so a wider screen doesn't stretch them.
// Below it the UI shrinks with the height down to 0.8 and the layouts make
// room instead of the text getting smaller. The player's
// Interface scale (Settings > General) picks a fixed 80% to 150% in place
// of Auto. Either way a screen keeps at least the 900 dp of height the
// layouts are built for. The HUD keeps its own scale (ui_hud_dp_ratio), so
// the layouts and sizes players tuned stay as they were. Portable, no state
// but the player's choice.
namespace p2sr {
	inline constexpr float ui_base_height{ 1080.0f };
	inline constexpr float ui_min_scale{ 0.8f };
	inline constexpr float ui_layout_height{ 900.0f };

	// the player's Interface scale in percent; 0 for Auto. Set on the game
	// thread, read by the UI's frame.
	inline std::atomic< std::int32_t > ui_scale_percent{ 0 };

	// the scale for a screen this high, for that choice.
	inline float ui_scale_for( float height, std::int32_t percent ) noexcept {
		if( height <= 0.0f )
			return 1.0f;

		const float ratio = height / ui_base_height;
		const float scale = percent > 0 ? static_cast< float >( percent ) / 100.0f : std::max( ui_min_scale, ratio );
		return std::min( scale, height / ui_layout_height );
	}

	// the RmlUi context's dp ratio on a screen this high: pixels per dp.
	inline float ui_dp_ratio( float height ) noexcept {
		return ui_scale_for( height, ui_scale_percent.load( std::memory_order_relaxed ) );
	}

	// the HUD's dp ratio, in its own RmlUi context: the screen height / 900
	// it has always had, whatever the Interface scale, so a player's HUD
	// elements and the HUD editor's frames over them never change size.
	inline float ui_hud_dp_ratio( float height ) noexcept {
		return height > 0.0f ? height / ui_layout_height : 1.0f;
	}
}
