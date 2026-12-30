#include "renderer_libraries.h"

#include "bundled_dxvk.h"
#include "client.h"
#include "os.h"
#include "report.h"
#include "text.h"
#include "user_data.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace p2sr {
	namespace {
		constexpr const char*      dxvk_config_name{ "DXVK_CONFIG" };
		constexpr const char*      client_dxvk_config{ "dxvk.trackPipelineLifetime = False" };
		constexpr std::string_view shader_option{ "dxvk.trackPipelineLifetime" };

		shader_request_t g_shader_request;

		// DXVK takes the first word, without its quotes, in either case.
		const char* switch_word( std::string_view value ) {
			std::string word = lowercase( std::string{ next_word( value ) } );
			word.erase( std::remove( word.begin( ), word.end( ), '"' ), word.end( ) );

			if( word == "true" )
				return "on";

			if( word == "false" )
				return "off";

			return word == "auto" ? "auto" : "unclear";
		}

		// the last entry that names the option counts, as in DXVK. those after a "[program]" may be another program's.
		const char* track_lifetime_in( std::string_view config ) {
			const char* found       = "unset";
			bool        of_programs = false;

			while( !config.empty( ) ) {
				const std::size_t      end   = std::min( config.find( ';' ), config.size( ) );
				const std::string_view entry = trimmed( config.substr( 0, end ) );
				config.remove_prefix( std::min( end + 1, config.size( ) ) );

				if( starts_with( entry, "[" ) )
					of_programs = true;

				const std::size_t equals = entry.find( '=' );
				if( equals == std::string_view::npos || trimmed( entry.substr( 0, equals ) ) != shader_option )
					continue;

				found = of_programs ? "unclear" : switch_word( entry.substr( equals + 1 ) );
			}

			return found;
		}

		// without ours the game draws through its own, and p2sr_status says why.
		void install_dxvk( Client& client ) {
			std::string problem;
			const bool  loaded = boot::load_bundled_dxvk( Client::core_folder( ), problem );

			client.require( loaded, ( "the game draws through its own, slower DXVK: " + problem ).c_str( ) );
		}

		// p2sr_status says why, and the probe finds the vendor's latency path without it.
		void leave_layer_out( const char* why ) {
			vulkan_layer( ).set_boot_problem( why );
			vulkan_layer( ).start_probe( );
		}

		// under the client's DXVK, which is loaded by now.
		void place_layer_under_dxvk( ) {
			const std::uintptr_t dxvk = os::find_module( os::dxvk_module_name );

			if( !dxvk || !vulkan_layer( ).place_under( dxvk ) )
				leave_layer_out(
				    "the client's Vulkan layer couldn't be put under DXVK in a game run as administrator" );
		}

		// the renderer makes its Vulkan instance once. the layer loads in every game, as a window's vsync and the display
		// times need it, and it measured free (docs/performance.md).
		void install_layer( const Client& client ) {
			// development: the cost measure, or a driver that minds it.
			if( os::environment_variable( "P2SR_NO_VULKAN_LAYER" ) == "1" ) {
				leave_layer_out( "the client's Vulkan layer is off for this start (P2SR_NO_VULKAN_LAYER)" );
				return;
			}

			// where the loader ignores its environment (a game run as administrator), it goes straight under DXVK
			// instead: only one of the two ways, so it never loads twice. P2SR_VULKAN_LAYER_UNDER_DXVK=1 takes that
			// way in any game (tests).
			if( os::loader_ignores_environment( ) || os::environment_variable( "P2SR_VULKAN_LAYER_UNDER_DXVK" ) == "1" ) {
				place_layer_under_dxvk( );
				return;
			}

			// the loader's environment: a manifest in the user data folder names the core library.
			const std::uintptr_t core =
			    os::module_containing( reinterpret_cast< const void* >( &VulkanLayer::negotiate ) );

			const std::string           path   = core ? os::module_path( core ) : std::string{ };
			const std::filesystem::path folder = std::filesystem::u8path( client.user_data( ) ) / "vulkan";
			std::string                 problem;

			if( path.empty( ) || !boot::install_vulkan_layer( path, folder.u8string( ), problem ) )
				leave_layer_out( "the client's Vulkan layer manifest couldn't be written" );
		}
	}

	// -- what DXVK was told --

	void shader_request_t::report( Report& report ) const noexcept {
		report.state( "dxvk_shaders", m_from );
		report.value( "track_lifetime", m_track_lifetime );
	}

	shader_request_t shader_request_in( const std::string& config ) {
		if( config.empty( ) )
			return { "failed", "unset" };

		return { config == client_dxvk_config ? "client_default" : "own_config", track_lifetime_in( config ) };
	}

	const shader_request_t& shader_request( ) noexcept {
		return g_shader_request;
	}

	// -- the start --

	void install_renderer_libraries( Client& client ) {
		// DXVK writes its log next to the game executable unless told otherwise; it reads this as it loads.
		os::set_environment_default( "DXVK_LOG_PATH", client.user_data( ) + "/logs" );

		// in a 32-bit game DXVK lets go of the shaders it made while loading, to save memory, and makes them again in the
		// frame that needs them: up to 25 ms at the first portal (docs/performance.md, "Hitches in a run"). it keeps them.
		os::set_environment_default( dxvk_config_name, client_dxvk_config );
		g_shader_request = shader_request_in( os::environment_variable( dxvk_config_name ) );

		install_dxvk( client );
		install_layer( client );
	}
}
