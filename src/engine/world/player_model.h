#pragma once

#include "client/temp_models.h"
#include "game_state.h"
#include "robot.h"
#include "typed_hook.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace sdk {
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

	inline constexpr auto player_animation_count = static_cast< std::size_t >( player_animation_t::count );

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

	// one player model that only this client draws, one of the game's temporary models: no server or partner knows of
	// it, and it has no input, physics or collisions. it is made when first shown and then moved, so showing it
	// allocates nothing per frame. the engine bridge owns it; game thread only.
	class PlayerModel {
	public:
		// what the engine gives it.
		struct sources_t {
			sdk::IVModelInfoClient* m_model_info{ };
			sdk::IVModelRender*     m_model_render{ };
			sdk::IMaterialSystem*   m_material_system{ };
		};

		// false, with problem set, when a piece isn't found.
		bool install( const sources_t& sources, const char*& problem );
		void remove( );

		bool installed( ) const noexcept {
			return m_temp_models != nullptr;
		}

		// draws the model of a player entity, so a modded player keeps its look, or the robot's own when there is none
		// to read. false when no model is there to draw.
		bool show( const player_pose_t& pose, const sdk::C_BaseAnimating* player, robot_t robot );
		void hide( );

		// what p2sr_status adds about the model: animations it lacks, or that it isn't the player's own. empty when
		// there is nothing to say.
		const char* note( ) const noexcept;

	private:
		// a renderable's method table with the type data in front of it.
		static constexpr std::size_t type_words{ sdk::IClientRenderable::words_before_table( ) };
		static constexpr std::size_t renderable_words{ type_words + sdk::IClientRenderable::slot_count };

		// in our copy of that table: the game's own, with every material the model has replaced by ours, and no object
		// that would let the game draw the model in a batch.
		static int   DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance );
		static void* GetClientModelRenderable( sdk::IClientRenderable* renderable );

		static inline Hook< int( sdk::IClientRenderable*, int flags, const void* instance ) > m_DrawModel;
		static inline Hook< void*( sdk::IClientRenderable* ) >                                m_GetClientModelRenderable;

		// one of the numbers that a model's animations blend by, found when the model is made.
		struct pose_parameter_t {
			float* m_value{ };  // in the entity; null for a model without it

			// what the game keeps there for -1 and for 1: 0 to 1 over the model's own range.
			float m_backward{ };
			float m_forward{ };

			// from -1 to 1.
			void set( float value ) const noexcept {
				if( m_value )
					*m_value = m_backward + ( value * 0.5f + 0.5f ) * ( m_forward - m_backward );
			}
		};

		// the game still has our model: a level change takes them all away.
		bool        alive( ) const noexcept;
		const void* model_for( const sdk::C_BaseAnimating* player, robot_t robot );

		// the steps of show( ).
		bool             spawn( const void* model, const vector_t& position, const vector_t& angles );
		void             find_sequences( );
		pose_parameter_t find_pose_parameter( const char* name );
		void             tint( std::uint32_t colour );
		void             set_alpha( std::uint8_t alpha );

		// gives m_entity our copy of its renderable's method table, or the game's own back. the first is false when it
		// has another table than the one copied, or our copy can't be changed.
		bool    make_untextured( );
		void    make_textured( );
		bool    copy_table( );
		void**& renderable_table( ) const noexcept;

		sdk::IVModelInfoClient* m_model_info{ };
		sdk::CTempEnts**        m_temp_models{ };  // the game's pointer to them

		sdk::IMaterial* m_material{ };    // what it is drawn in, referenced
		void**          m_game_table{ };  // the table copied
		void*           m_table_copy[ renderable_words ]{ };

		sdk::C_LocalTempEntity* m_entity{ };
		const void*             m_model{ };    // what m_entity shows
		bool                    m_default{ };  // the robot's own, not read from a player

		int              m_sequences[ player_animation_count ]{ };
		std::size_t      m_missing{ };  // how many of them the model doesn't have
		pose_parameter_t m_move_x;
		pose_parameter_t m_move_y;
	};

}
