#pragma once

#include "engine_signatures.h"
#include "interface.h"

namespace p2sr::sdk {

	// the game's own object behind a VGUI panel.
	class IClientPanel final : public Interface {
	public:
		static constexpr std::size_t paint_traverse_slot{ 3 };
		static constexpr std::size_t repaint_slot{ 4 };
	};

	// vgui2's panel behind a handle, which owns its client panel.
	class VPanel final : public Interface {
	public:
		static constexpr std::size_t client_slot{ 39 };
	};

	// a panel's handle, as IPanel's methods take it.
	using VPANEL = std::uintptr_t;

	// VGUI_Panel009 (vgui2): a panel tree's methods by handle. GCC gives its virtual destructor two slots, so
	// its slots are in engine_signatures_t (docs/re/frontend.md).
	class IPanel final : public Interface {
	public:
		static constexpr const char* version{ "VGUI_Panel009" };

		void SetVisible( VPANEL panel, bool visible ) {
			call_virtual< void, VPANEL, bool >( this, game::portal2_engine_signatures( ).panel_set_visible_slot, panel,
			                                    visible );
		}

		bool IsVisible( VPANEL panel ) {
			return call_virtual< bool, VPANEL >( this, game::portal2_engine_signatures( ).panel_is_visible_slot,
			                                     panel );
		}

		int GetChildCount( VPANEL panel ) {
			return call_virtual< int, VPANEL >( this, game::portal2_engine_signatures( ).panel_get_child_count_slot,
			                                    panel );
		}

		VPANEL GetChild( VPANEL panel, int index ) {
			return call_virtual< VPANEL, VPANEL, int >( this, game::portal2_engine_signatures( ).panel_get_child_slot,
			                                            panel, index );
		}

		const char* GetName( VPANEL panel ) {
			return call_virtual< const char*, VPANEL >( this, game::portal2_engine_signatures( ).panel_get_name_slot,
			                                            panel );
		}
	};

	// VGUI_Surface031 (vguimatsurface): draws the VGUI panels' text and textures.
	class ISurface final : public Interface {
	public:
		static constexpr const char* version{ "VGUI_Surface031" };
		static constexpr std::size_t draw_set_color_slot{ 14 };
		static constexpr std::size_t draw_set_texture_slot{ 37 };
		static constexpr std::size_t create_new_texture_id_slot{ 41 };
		static constexpr std::size_t solve_traverse_slot{ 89 };
		static constexpr std::size_t draw_textured_sub_rect_slot{ 103 };
		static constexpr std::size_t draw_set_texture_material_slot{ 165 };
		static constexpr std::size_t get_font_tall_slot{ 72 };
		static constexpr std::size_t get_kerned_char_width_slot{ 147 };
		static constexpr std::size_t draw_colored_text_slot{ 160 };
	};

}
