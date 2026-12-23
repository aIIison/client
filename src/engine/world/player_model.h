#pragma once

#include "abi.h"
#include "game_state.h"
#include "interfaces/entity_field.h"
#include "portal2_context.h"
#include "robot.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		struct ClientClass;
		class C_LocalTempEntity;
		class CTempEnts;
		class IMaterial;
		class IMaterialSystem;
		class IVModelInfoClient;
		class IVModelRender;
	}

	// what a player model does. the game's own player models share these animations (docs/re/ghost.md).
	enum class player_animation_t : std::uint8_t {
		stand,
		run,
		crouch,
		crouch_walk,
		air,
		count,
	};

	struct player_pose_t {
		vector_t           m_position;  // the feet
		float              m_yaw;       // where the body faces, in degrees
		player_animation_t m_animation;
		float              m_cycle;   // how far through the animation, 0 to 1
		float              m_move_x;  // which way it moves: forward 1, back -1
		float              m_move_y;  // and sideways
		std::uint32_t      m_colour;  // 0xAARRGGBB: the tint, and how solid it is
	};

	// the game's own model of a player: Chell, or the coop robot's.
	const char* default_player_model( robot_t robot ) noexcept;

	// one player model that only this client draws: one of the game's temporary models, which it uses for shells and
	// gibs. neither the server nor a partner knows of it, and it has no input, physics or collisions.
	//
	// it is made when first shown and then moved, so showing it allocates nothing per frame. the engine bridge owns it;
	// game thread only.
	class PlayerModel {
	public:
		// what the client gives it, besides its own modules and signatures.
		struct sources_t {
			const sdk::ClientClass* m_classes{ };
			sdk::IVModelInfoClient* m_model_info{ };
			sdk::IVModelRender*     m_model_render{ };
			sdk::IMaterialSystem*   m_material_system{ };
		};

		// false, with problem set, when a piece isn't known on this OS or isn't found.
		bool install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
		              const sources_t& sources, const char*& problem );
		void remove( );

		bool installed( ) const noexcept {
			return m_temp_models != nullptr;
		}

		// draws the model of a player entity, so a modded player keeps its look, or the robot's own when there is none
		// to read. false when no model is there to draw.
		bool show( const player_pose_t& pose, const void* player, robot_t robot );
		void hide( );

		// the model shown is the robot's own, not read from a player.
		bool uses_default( ) const noexcept {
			return m_entity && m_default;
		}

	private:
		using colour_t             = std::array< std::uint8_t, 4 >;
		using pose_parameters_t    = std::array< float, 24 >;
		using set_vector_fn_t      = void( P2SR_THISCALL* )( void* self, const vector_t& value );
		using lookup_sequence_fn_t = int( P2SR_THISCALL* )( void* self, const char* name );
		using set_sequence_fn_t    = void( P2SR_THISCALL* )( void* self, int sequence );
		using set_cycle_fn_t       = void( P2SR_THISCALL* )( void* self, float cycle );

		// the most renderable slots copied; the game's has 45.
		static constexpr std::size_t max_renderable_words{ 64 };

		// the steps of install( ): false when a piece isn't there.
		bool find_calls( const Module& client, Address pose_entity, const game::engine_signatures_t& signatures );
		bool find_fields( const sdk::ClientClass* classes );
		bool find_renderable( const game::engine_signatures_t& signatures ) noexcept;

		// the game still has our model: a level change takes them all away.
		bool        alive( ) const noexcept;
		const void* model_for( const void* player, robot_t robot );

		// the steps of show( ).
		bool spawn( const void* model, const vector_t& position, const vector_t& angles );
		void find_sequences( );
		void tint( std::uint32_t colour );

		// gives m_entity our copy of its renderable vtable, or the game's own back. the first is false when its
		// vtable isn't the one copied.
		bool    make_untextured( );
		void    make_textured( );
		void**& renderable_vtable( ) const noexcept;

		sdk::IVModelInfoClient*                  m_model_info{ };
		sdk::CTempEnts**                         m_temp_models{ };  // the game's pointer to them
		sdk::entity_field_t< std::int16_t >      m_model_index;
		sdk::entity_field_t< colour_t >          m_render_colour;
		sdk::entity_field_t< pose_parameters_t > m_pose_parameters;

		set_vector_fn_t      m_set_origin{ };
		set_vector_fn_t      m_set_angles{ };
		lookup_sequence_fn_t m_lookup_sequence{ };
		set_sequence_fn_t    m_set_sequence{ };
		set_cycle_fn_t       m_set_cycle{ };

		sdk::IMaterial* m_material{ };  // what it is drawn in, referenced
		std::ptrdiff_t  m_renderable{ };
		std::size_t     m_renderable_slots{ };
		std::size_t     m_renderable_prefix{ };
		std::size_t     m_draw_model_slot{ };
		std::size_t     m_model_renderable_slot{ };
		void**          m_game_renderable{ };  // the game's vtable, as copied
		void*           m_renderable_copy[ max_renderable_words ]{ };

		sdk::C_LocalTempEntity* m_entity{ };
		const void*             m_model{ };  // what m_entity shows
		int                     m_sequences[ static_cast< std::size_t >( player_animation_t::count ) ]{ };
		bool                    m_default{ };
	};

}
