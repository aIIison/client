#pragma once

#include "engine_signatures.h"
#include "interface.h"

namespace p2sr::sdk {

	struct glyph_metrics_t {
		float advance{ };
		float before{ };
		float after{ };
	};

	// IClientPanel: the game-side object behind a VGUI panel.
	class IClientPanel final : public Interface {
	public:
		static constexpr std::size_t paint_traverse_slot{ 3 };
		static constexpr std::size_t repaint_slot{ 4 };

		void PaintTraverse( bool repaint, bool allow_force ) {
			call_virtual< void, bool, bool >( this, paint_traverse_slot, repaint, allow_force );
		}

		void Repaint( ) {
			call_virtual< void >( this, repaint_slot );
		}
	};

	// VPANEL: vgui2's panel handle (VPanel), which owns its client panel.
	class VPanel final : public Interface {
	public:
		static constexpr std::size_t client_slot{ 39 };

		IClientPanel* Client( ) {
			return call_virtual< IClientPanel* >( this, client_slot );
		}
	};

	// a panel's handle, as IPanel's methods take it (the public SDK's VPANEL).
	using VPANEL = std::uintptr_t;

	// VGUI_Panel009 (vgui2): a panel tree's methods by handle. GCC gives its virtual destructor two
	// slots, so its slots are in engine_signatures_t (docs/re/frontend.md).
	class IPanel final : public Interface {
	public:
		static constexpr const char* version{ "VGUI_Panel009" };

		void SetVisible( VPANEL panel, bool visible ) {
			call_virtual< void, VPANEL, bool >( this, game::portal2_engine_signatures( ).panel_set_visible_slot, panel, visible );
		}

		bool IsVisible( VPANEL panel ) {
			return call_virtual< bool, VPANEL >( this, game::portal2_engine_signatures( ).panel_is_visible_slot, panel );
		}

		int GetChildCount( VPANEL panel ) {
			return call_virtual< int, VPANEL >( this, game::portal2_engine_signatures( ).panel_get_child_count_slot, panel );
		}

		VPANEL GetChild( VPANEL panel, int index ) {
			return call_virtual< VPANEL, VPANEL, int >( this, game::portal2_engine_signatures( ).panel_get_child_slot, panel, index );
		}

		const char* GetName( VPANEL panel ) {
			return call_virtual< const char*, VPANEL >( this, game::portal2_engine_signatures( ).panel_get_name_slot, panel );
		}
	};

	// VGUI_Surface031 owns the final text layout and material-backed paint pass.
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
		static constexpr std::size_t paint_traverse_ex_slot{ 117 };
		static constexpr std::size_t get_kerned_char_width_slot{ 147 };
		static constexpr std::size_t draw_colored_text_slot{ 160 };
		// IMatSystemSurface::DrawPanelIn3DSpace: how C_VGuiScreen::DrawModel paints.
		static constexpr std::size_t draw_panel_in_3d_space_slot{ 164 };

		void DrawSetColor( int red, int green, int blue, int alpha ) {
			call_virtual< void, int, int, int, int >( this, draw_set_color_slot, red, green, blue, alpha );
		}

		void DrawSetTexture( int id ) {
			call_virtual< void, int >( this, draw_set_texture_slot, id );
		}

		int CreateNewTextureID( bool procedural ) {
			return call_virtual< int, bool >( this, create_new_texture_id_slot, procedural );
		}

		// lay out a panel tree before it paints.
		void SolveTraverse( VPanel* panel, bool force_apply_scheme ) {
			call_virtual< void, void*, bool >( this, solve_traverse_slot, panel, force_apply_scheme );
		}

		void DrawTexturedSubRect( int x0, int y0, int x1, int y1, float u0, float v0, float u1, float v1 ) {
			call_virtual< void, int, int, int, int, float, float, float, float >( this, draw_textured_sub_rect_slot, x0, y0, x1, y1, u0, v0, u1, v1 );
		}

		// IMatSystemSurface::DrawSetTextureMaterial.
		void DrawSetTextureMaterial( int id, void* material ) {
			call_virtual< void, int, void* >( this, draw_set_texture_material_slot, id, material );
		}

		int GetFontTall( unsigned long font ) {
			return call_virtual< int, unsigned long >( this, get_font_tall_slot, font );
		}

		glyph_metrics_t GetKernedCharWidth( unsigned long font, wchar_t character, wchar_t previous, wchar_t next ) {
			glyph_metrics_t result;
			call_virtual< void, unsigned long, wchar_t, wchar_t, wchar_t, float&, float&, float& >( this, get_kerned_char_width_slot, font, character, previous, next, result.advance, result.before, result.after );
			return result;
		}

		int DrawColoredText( unsigned long font, int x, int y, int red, int green, int blue, int alpha, const char* text ) {
			using function_t = int( P2SR_CDECL* )( void*, unsigned long, int, int, int, int, int, int, const char*, ... );
			auto target      = DrawColoredTextAddress( ).as< function_t >( );
			return target( this, font, x, y, red, green, blue, alpha, "%s", text );
		}

		Address PaintTraverseExAddress( ) const noexcept {
			return method( paint_traverse_ex_slot );
		}

		Address DrawPanelIn3DSpaceAddress( ) const noexcept {
			return method( draw_panel_in_3d_space_slot );
		}

		void** DrawPanelIn3DSpaceSlot( ) noexcept {
			return method_slot( draw_panel_in_3d_space_slot );
		}

		Address DrawColoredTextAddress( ) const noexcept {
			return method( draw_colored_text_slot );
		}

		Address GetKernedCharWidthAddress( ) const noexcept {
			return method( get_kerned_char_width_slot );
		}

		Address GetFontTallAddress( ) const noexcept {
			return method( get_font_tall_slot );
		}
	};

}
