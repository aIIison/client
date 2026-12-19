#pragma once

#include "engine_signatures.h"
#include "game_state.h"
#include "interface.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// what the client draws an entity's alpha through, as in the public SDK.
	class IClientAlphaProperty final : public Interface {
	public:
		static constexpr std::size_t set_alpha_modulation_slot{ 1 };
		static constexpr std::size_t set_render_fx_slot{ 2 };

		void SetAlphaModulation( std::uint8_t alpha ) {
			call_virtual< void, std::uint8_t >( this, set_alpha_modulation_slot, alpha );
		}

		void SetRenderFX( int effect, int render_mode, float start, float duration ) {
			call_virtual< void, int, int, float, float >( this, set_render_fx_slot, effect, render_mode, start, duration );
		}
	};

	// the render modes of the public SDK's RenderMode_t that the client sets.
	// the normal one ignores alpha; the see-through one doesn't.
	inline constexpr int render_normal{ 0 };
	inline constexpr int render_trans_texture{ 2 };

	// any client entity, as the public SDK's IClientUnknown: a temporary
	// model or a networked entity (docs/re/ghost.md, docs/re/coop_campaign.md).
	class IClientUnknown : public Interface {
	public:
		IClientAlphaProperty* GetClientAlphaProperty( ) {
			return call_virtual< IClientAlphaProperty* >( this, game::portal2_engine_signatures( ).client_unknown_alpha_property_slot );
		}
	};

	// one of the client's temporary models (docs/re/ghost.md).
	class C_LocalTempEntity final : public IClientUnknown {
	public:
		// when the game takes it away.
		float& die( ) noexcept {
			return field< float >( game::portal2_engine_signatures( ).temp_model_die );
		}
	};

	// the client's temporary models.
	class CTempEnts final : public Interface {
	public:
		static constexpr std::ptrdiff_t temp_ents_offset{ 52 };

		C_LocalTempEntity* SpawnTempModel( const void* model, const vector_t& origin, const vector_t& angles, const vector_t& velocity, float lifetime, int flags ) {
			return call_virtual< C_LocalTempEntity*, const void*, const vector_t*, const vector_t*, const vector_t*, float, int >(
			    this, game::portal2_engine_signatures( ).temp_models_spawn_slot, model, &origin, &angles, &velocity, lifetime, flags );
		}

		// a list of C_LocalTempEntity*.
		const utl_linked_list_t& m_TempEnts( ) noexcept {
			return field< utl_linked_list_t >( temp_ents_offset );
		}
	};

}
