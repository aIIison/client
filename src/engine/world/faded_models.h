#pragma once

#include "client/renderable.h"
#include "module.h"
#include "tier1/functor.h"
#include "typed_hook.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	class ModelBackdrop;

	namespace sdk {
		class C_BaseEntity;
		class IMaterialSystem;
		class IVRenderView;
	}

	// draws the game's own models partly see-through (docs/re/coop_campaign.md, "How a player's model is faded"). in
	// render mode 2 the shader multiplies the alpha by the texture's, a shine mask on the robots, so such a model is
	// drawn solid here and the picture behind it laid over it. game thread, but for the queued calls.
	class FadedModels {
	public:
		struct sources_t {
			Module                m_client;  // the models' own methods are in it
			sdk::IVRenderView*    m_render_view{ };
			sdk::IMaterialSystem* m_materials{ };
			ModelBackdrop*        m_backdrop{ };
		};

		~FadedModels( );
		FadedModels( )                               = default;
		FadedModels( const FadedModels& )            = delete;
		FadedModels& operator=( const FadedModels& ) = delete;

		// false when one of them is missing, or another object has it already.
		bool install( const sources_t& sources ) noexcept;

		// once give_back( ) was called for every model.
		void remove( ) noexcept;

		// each frame: forgets every model, then add( ) says which are faded in it. one that isn't is drawn as the game
		// draws it.
		void begin( ) noexcept {
			m_count = 0;
		}

		// how much of it is shown: its alpha property has the alpha for that, and its shadow goes halfway through.
		// false when it can't be drawn so: by its alpha alone the game would show it gone at once.
		bool add( sdk::C_BaseEntity& entity, float shown ) noexcept;

		// no model is faded any more: the copy of the picture isn't kept for nothing.
		void end( ) noexcept;

		// the entity has the game's own method table again.
		void give_back( sdk::C_BaseEntity& entity ) noexcept;

	private:
		// a renderable's method table with the type data in front of it.
		static constexpr std::size_t type_words{ sdk::IClientRenderable::words_before_table( ) };
		static constexpr std::size_t renderable_words{ type_words + sdk::IClientRenderable::slot_count };

		// our copy of one class's table: the players', the guns', their clones' and the wearables', and some to spare.
		struct table_t {
			void**                                                                  m_game{ };
			std::array< void*, renderable_words >                                   m_words{ };
			Hook< int( sdk::IClientRenderable*, int flags, const void* instance ) > m_DrawModel;
			Hook< void*( sdk::IClientRenderable* ) >                                m_GetClientModelRenderable;

			void** ours( ) noexcept {
				return m_words.data( ) + type_words;
			}
		};

		static constexpr std::size_t table_count{ 6 };

		// both players, each with a gun, its clone and as many things worn as the fade takes.
		static constexpr std::size_t model_count{ 22 };

		struct model_t {
			sdk::IClientRenderable* m_renderable{ };
			float                   m_shown{ };
		};

		enum class step_t : std::uint8_t {
			keep,   // the picture, before the model
			cover,  // the model with it, after
			drop,   // the copy, once nothing is faded
		};

		// what the render thread does before and after such a model. kept, never deleted.
		class BackdropCall final : public sdk::Functor< BackdropCall > {
		public:
			// false while it is still queued.
			bool take( ) noexcept;
			void arm( ModelBackdrop* backdrop, step_t step, float covered ) noexcept;
			void Run( ) override;
			void Released( ) noexcept;

		private:
			std::atomic_bool m_taken{ };
			ModelBackdrop*   m_backdrop{ };
			step_t           m_step{ };
			float            m_covered{ };
		};

		// enough for both players, their guns and hats in each view of two frames.
		static constexpr std::size_t call_count{ 256 };

		static int   DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance );
		static void* GetClientModelRenderable( sdk::IClientRenderable* renderable );

		// the one the table belongs to; null when it isn't one of our copies.
		static table_t* table_of( sdk::IClientRenderable* renderable ) noexcept;
		table_t*        copy_table( void** game, sdk::IClientRenderable& renderable );

		const model_t* model_of( const sdk::IClientRenderable* renderable ) const noexcept;
		int            draw( const table_t& table, sdk::IClientRenderable* renderable, int flags, const void* instance );
		BackdropCall*  free_call( ) noexcept;
		void           queue( BackdropCall& call, step_t step, float covered ) noexcept;

		static FadedModels*                       m_instance;
		static std::array< table_t, table_count > m_tables;

		sources_t                              m_sources{ };
		std::array< model_t, model_count >     m_models{ };
		std::size_t                            m_count{ };
		std::array< BackdropCall, call_count > m_calls;
		std::size_t                            m_next_call{ };
	};

}
