#include "latency_rows.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "console.h"
#include "settings/settings_model.h"
#include "vulkan_layer.h"

#include <cstdint>
#include <cstring>
#include <string>

// what the latency rows ask of the client's Vulkan layer. the vendor's extensions go on the game's device wherever the
// GPU has them, so the rows switch live.
namespace p2sr {
	namespace {
		// -- p2sr_latency_mode --

		// a row that isn't offered reads Off and takes nothing else.
		bool choose_row( setting_id_t row, const char* id ) {
			Config& config = g_client.config( );

			return std::strcmp( config.text( row ), id ) == 0 || config.set_text( row, id );
		}

		// client is both rows Off. false for an unknown mode, or a row that isn't offered.
		bool choose_mode( const std::string& mode, setting_id_t reflex, setting_id_t anti_lag ) {
			if( mode == "client" )
				return choose_row( reflex, "off" ) && choose_row( anti_lag, "off" );

			if( mode == "reflex" )
				return choose_row( reflex, "on" ) && choose_row( anti_lag, "off" );

			if( mode == "boost" )
				return choose_row( reflex, "boost" ) && choose_row( anti_lag, "off" );

			return mode == "anti_lag" && choose_row( reflex, "off" ) && choose_row( anti_lag, "on" );
		}

		// whether the row is on the Video page (its GPU has the path).
		const char* row_shown( setting_id_t row ) {
			const setting_info_t* info = g_client.config( ).info( row );

			return info && settings::SettingsModel::listed( *info ) ? "shown" : "hidden";
		}

		// comparisons: the two rows without the settings screen.
		void mode_command( const sdk::CCommand& command ) {
			Config&            config   = g_client.config( );
			const setting_id_t reflex   = config.find( LatencyRows::reflex_setting );
			const setting_id_t anti_lag = config.find( LatencyRows::anti_lag_setting );

			// set them when a mode is given.
			if( command.ArgC( ) == 2 && !choose_mode( command.Arg( 1 ), reflex, anti_lag ) )
				console_print( "[p2sr] p2sr_latency_mode: %s isn't offered here\n", command.Arg( 1 ) );

			// what they are now.
			console_print( "[p2sr] video_reflex %s (%s), video_anti_lag %s (%s)\n", config.text( reflex ),
			               row_shown( reflex ), config.text( anti_lag ), row_shown( anti_lag ) );
		}
	}

	void LatencyRows::install( ) {
		m_frames  = 0;
		m_offered = false;

		if( !add( config( ) ) || !config( ).add_listener( member_callback< &LatencyRows::on_change >, this ) ) {
			fail( "the config refused a row, so Low latency keeps the client's pacing" );
			return;
		}

		listen< &LatencyRows::on_frame >( );
		choose_path( );
	}

	void LatencyRows::remove( ) {
		config( ).remove_listener( member_callback< &LatencyRows::on_change >, this );
	}

	void LatencyRows::first_frame( ) {
		game( ).add_command( "p2sr_latency_mode",
		                     "Development: read or set NVIDIA Reflex and AMD Anti-Lag 2: p2sr_latency_mode "
		                     "[client|reflex|boost|anti_lag].",
		                     &mode_command );
	}

	// Low latency's pacing steps aside for a vendor's path (fixes/latency/frame_limiter.h).
	void LatencyRows::choose_path( ) {
		vulkan_layer( ).choose( chosen( config( ) ) );
		vulkan_layer( ).set_boost( boost( config( ) ) );
	}

	void LatencyRows::on_change( setting_id_t setting ) {
		if( owns( setting ) )
			choose_path( );
	}

	// only the row of the GPU's vendor stays. it changes once, on the game thread, where the settings screen reads it.
	void LatencyRows::on_frame( const frame_event_t& ) {
		if( m_offered )
			return;

		// is the vendor path known? from the layer's device, which DXVK makes at the first Present, or from the
		// probe without the layer. after a while the wait is over: neither row stays.
		constexpr std::uint32_t wait_frames{ 600 };
		latency_path_t          have = latency_path_t::client;

		if( !vulkan_layer( ).offered( have ) && ++m_frames < wait_frames )
			return;

		m_offered = true;
		offer( have );
		choose_path( );
	}
}
