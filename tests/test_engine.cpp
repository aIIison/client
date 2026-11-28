#include "tests.h"

#include "abi.h"
#include "console_commands.h"
#include "engine_signatures.h"
#include "functor.h"
#include "game_profile.h"
#include "interfaces.h"
#include "pattern.h"
#include "tier1.h"
#include "vmt.h"

#include <cstring>

namespace p2sr::tests {
	namespace {
		// the interface slots and console ABI other areas rely on, and a base
		// game profile whose signatures parse. a null field is unavailable on
		// this OS (Linux has none yet, #36), so only filled fields are checked.
		bool test_interface_abi_contract( ) {
			static_assert( sdk::IVEngineClient::get_screen_size_slot == 5 );
			static_assert( sdk::IVEngineClient::get_max_clients_slot == 20 );
			static_assert( sdk::IEngineVGui::paint_slot == 14 );
			static_assert( sdk::ISurface::get_font_tall_slot == 72 );
			static_assert( sdk::ISurface::get_kerned_char_width_slot == 147 );
			static_assert( sdk::ISurface::draw_colored_text_slot == 160 );
			static_assert( sdk::ICvar::register_command_slot == 9 );
			static_assert( sdk::ICvar::unregister_command_slot == 10 );
			static_assert( sdk::ICvar::find_command_slot == 13 );
			static_assert( sizeof( utl_list_node_t< int > ) == 8 );

			const auto& portal2 = game::portal2( );
			if( !portal2.name || !portal2.name[ 0 ] || !portal2.engine || !portal2.platform || !portal2.fixes || !portal2.frontend )
				return false;

			const game::engine_signatures_t& engine = *portal2.engine;
			const char* const                names[]{ engine.engine_module, engine.input_system_module, engine.client_module,
			                                          engine.material_system_module, engine.surface_module, engine.vgui_module,
			                                          engine.shader_api_module, engine.dxvk_d3d9_module, engine.vulkan_module,
			                                          engine.vstdlib_module, engine.tier0_module, engine.con_color_msg_export };
			for( const char* name : names ) {
				if( name && !name[ 0 ] )
					return false;
			}

			// the client path uses '/' on every OS; os/ converts.
			if( engine.client_path && ( !engine.client_path[ 0 ] || std::strchr( engine.client_path, '\\' ) ) )
				return false;

			return !engine.dxvk_device || !pattern::parse( engine.dxvk_device ).empty( );
		}

		// the engine drives a functor only through vtable slots 0 (AddRef),
		// 1 (Release), and 3 (Run); the last Release must destroy it.
		bool test_functor_abi( ) {
			struct probe_t final : sdk::Functor< probe_t > {
				probe_t( int* runs, int* destroyed ) noexcept
				    : m_runs{ runs }, m_destroyed{ destroyed } {
				}
				~probe_t( ) {
					++*m_destroyed;
				}
				void Run( ) override {
					++*m_runs;
				}
				int* m_runs;
				int* m_destroyed;
			};
			using int_fn_t  = int( P2SR_THISCALL* )( void* );
			using void_fn_t = void( P2SR_THISCALL* )( void* );

			int   runs = 0, destroyed = 0;
			auto* probe = new probe_t( &runs, &destroyed );
			if( vfunc< int_fn_t >( probe, 0 )( probe ) != 2 )
				return false;
			vfunc< void_fn_t >( probe, 3 )( probe );
			if( vfunc< int_fn_t >( probe, 1 )( probe ) != 1 || destroyed != 0 )
				return false;
			return runs == 1 && vfunc< int_fn_t >( probe, 1 )( probe ) == 0 && destroyed == 1;
		}

		constexpr test_t tests[]{
		    { "interface_abi", test_interface_abi_contract },
		    { "functor_abi", test_functor_abi },
		};
	}

	test_table_t engine_tests( ) noexcept {
		return make_table( tests );
	}
}
