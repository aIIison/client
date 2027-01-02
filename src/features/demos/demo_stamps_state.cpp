#include "demo_stamps.h"

#include "callback.h"
#include "client.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "game_options/portal_funnel.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "setting_stamps.h"
#include "settings/feature_settings.h"
#include "settings/values_by_place.h"
#include "text.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

// the client's state in a demo: all of it at a file's start, then each change of the mode, the rows, the settings, the
// modpacks and what the mods show.
namespace p2sr::demos {
	// -- what a message says --

	namespace {
		const char* feature_state( const stamp_feature_t& feature ) noexcept {
			if( !feature.m_available )
				return "unavailable";

			return feature.m_active ? "active" : "off";
		}

		bool same_feature( const stamp_feature_t& now, const stamp_feature_t& before ) noexcept {
			if( now.m_value != before.m_value || now.m_available != before.m_available )
				return false;

			return now.m_active == before.m_active && now.m_run_allowed == before.m_run_allowed;
		}
	}

	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept {
		const char*        state  = feature_state( feature );
		const run_status_t status = feature.m_run_allowed ? run_status_t::allowed : feature_info( which ).m_run_status;

		std::snprintf( out, size, "%d %s %s", feature.m_value, state, run_status_name( status ) );
	}

	std::string badge_reasons( std::uint32_t reasons ) {
		constexpr auto count = static_cast< std::uint32_t >( run_mode::reason_t::count );
		std::string    text;

		for( std::uint32_t reason = 0; reason < count; ++reason ) {
			if( ( reasons >> reason & 1u ) == 0 )
				continue;

			if( !text.empty( ) )
				text += "; ";

			text += run_mode::reason_text( static_cast< run_mode::reason_t >( reason ) );
		}

		return text.empty( ) ? "none" : text;
	}

	// -- the mode, the badge and the feature rows --

	// a feature's value, the HUD's or the mode.
	void DemoStamps::follow( ) {
		content_hud_changed( );
		state_changed( );
	}

	stamp_state_t DemoStamps::state_now( ) const {
		const Client& client = this->client( );

		stamp_state_t state{ };
		state.m_mode       = client.mode( );
		state.m_run_status = client.run_status( );
		state.m_badge      = get< run_mode::RunMode >( ).badge( );

		// each row: its value, whether it installed and whether it acts now.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto row = static_cast< feature_t >( index );

			state.m_features[ index ] = { client.feature( row ), client.feature_available( row ), client.feature_active( row ) };
		}

		// the funnel row also acts in a challenge mode run, as the rules allow.
		const auto       funnel_row = static_cast< std::size_t >( game_options::PortalFunnel::which( ) );
		const bool       challenge  = client.game_state( ).m_challenge_mode;
		stamp_feature_t& funnel     = state.m_features[ funnel_row ];

		funnel.m_run_allowed = state.m_mode == run_mode_t::run && game_options::funnel_run_allowed( challenge );

		if( funnel.m_run_allowed && funnel.m_value != 0 )
			funnel.m_active = true;

		return state;
	}

	// all of it, or what changed since the last time.
	void DemoStamps::write_state( bool all ) {
		const stamp_state_t state = state_now( );

		// a change is something the player or the client did.
		const stream_t stream = all ? stream_t::changes : stream_t::actions;

		// the mode and the run status.
		if( all || state.m_mode != m_state.m_mode )
			write( stamp::text_message( stamp::message_mode, run_mode_name( state.m_mode ) ), stream );

		if( all || state.m_run_status != m_state.m_run_status )
			write( stamp::text_message( stamp::message_run_status, run_status_name( state.m_run_status ) ), stream );

		// the badge, with its reasons.
		const bool badge_changed = state.m_badge.m_level != m_badge_level || state.m_badge.m_reasons != m_badge_reasons;

		if( all || !m_badge_written || badge_changed )
			write_badge( state.m_badge );

		// a row per feature.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const stamp_feature_t& now = state.m_features[ index ];

			if( !all && same_feature( now, m_state.m_features[ index ] ) )
				continue;

			char value[ 64 ]{ };
			feature_text( value, sizeof( value ), static_cast< feature_t >( index ), now );
			write( stamp::pair_message( stamp::message_feature, feature_rows( )[ index ].m_name, value ), stream );
		}

		m_state = state;
	}

	void DemoStamps::write_badge( const run_mode::badge_t& badge ) {
		m_badge_written = true;
		m_badge_level   = badge.m_level;
		m_badge_reasons = badge.m_reasons;

		const std::string reasons = badge_reasons( m_badge_reasons );
		write( stamp::pair_message( stamp::message_badge, run_mode::level_class( m_badge_level ), reasons.c_str( ) ),
		       stream_t::changes );
	}

	void DemoStamps::state_changed( ) {
		if( !works( ) )
			return;

		write_state( false );
		write_reports( false );
	}

	// -- what each piece really does --

	// what each piece of the client is really doing: all of it, or what changed since the last time.
	void DemoStamps::write_reports( bool all ) {
		if( !m_stamping || m_ended )
			return;

		if( all )
			m_report.forget( );

		m_reported_tick = m_tick;
		m_report.start( member_callback< &DemoStamps::write_report >, this );
		client( ).report( m_report );
		m_report.finish( );

		if( const std::uint32_t cut = m_report.cut_states( ) )
			m_held.lose( stream_t::states, "no room for all values", cut, now( ) );
	}

	void DemoStamps::write_report( const char* name, const char* text ) {
		put( stamp::pair_message( stamp::message_state, name, text ), stream_t::states );
	}

	// -- the settings --

	void DemoStamps::write_variable( const char* name, const char* value ) {
		write( stamp::variable( name, value ), stream_t::changes );
	}

	// every recorded client setting, with the pictures they draw.
	void DemoStamps::write_settings( ) {
		for( const stamp::MessageWriter& message : all_setting_messages( client( ) ) )
			write( message, stream_t::changes );
	}

	void DemoStamps::on_setting( setting_id_t setting ) {
		if( m_recording && setting_recorded( config( ), setting ) )
			write( setting_message( config( ), setting ), stream_t::changes );
	}

	void DemoStamps::write_pictures( const char* setting ) {
		if( !m_recording )
			return;

		for( const stamp::MessageWriter& message : picture_messages( get< crosshair::Crosshair >( ), setting ) )
			write( message, stream_t::changes );
	}

	// the values by place holding as the file starts, set before it too.
	void DemoStamps::write_places( ) {
		Config&                    config = this->config( );
		settings::FeatureSettings& rows   = get< settings::FeatureSettings >( );

		for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
			if( const settings::exception_t* place = rows.holding_here( setting ) )
				write( stamp::place( settings::ValuesByPlace::stamp( config, rows, setting, place, "holding at the start" ) ),
				       stream_t::changes );
		}
	}

	void DemoStamps::place_changed( const stamp::place_t& change ) {
		write( stamp::place( change ), stream_t::actions );
	}

	// -- the modpacks and the content mods --

	namespace {
		void add_modpack( void* packs, const std::string& name, const std::string& manifest_hash ) {
			stamp::modpack_t pack{ };
			pack.m_name = name;
			parse_hex( manifest_hash.c_str( ), manifest_hash.size( ), pack.m_manifest.data( ),
			           pack.m_manifest.size( ) );

			static_cast< std::vector< stamp::modpack_t >* >( packs )->push_back( std::move( pack ) );
		}

		// where the element is on the screen.
		stamp::content_element_t shown( const mods::content_element_t& element ) {
			char place[ 64 ];
			std::snprintf( place, sizeof( place ), "%s at %.4f %.4f", hud::anchor_name( element.m_anchor ),
			               static_cast< double >( element.m_x ), static_cast< double >( element.m_y ) );

			return { element.m_id, place };
		}
	}

	// the mounted modpacks, each with its manifest's hash, when they changed (or always).
	void DemoStamps::write_modpacks( bool always ) {
		std::vector< stamp::modpack_t > packs;
		get< modpacks::Modpacks >( ).visit_mounted( &add_modpack, &packs );

		if( !always && packs == m_modpacks )
			return;

		m_modpacks = std::move( packs );

		for( const stamp::MessageWriter& message : stamp::modpacks( m_modpacks ) )
			write( message, stream_t::changes );
	}

	void DemoStamps::modpacks_changed( ) {
		if( m_recording )
			write_modpacks( false );

		mounts_changed( );
	}

	// each with its files' hash. mods load only at start, so each file says it once.
	void DemoStamps::write_content_mods( ) {
		std::vector< stamp::content_mod_t > content;

		for( const mods::content_mod_t& mod : get< mods::ModLoader >( ).content_mods( ) ) {
			stamp::content_mod_t stamp{ mod.m_id, mod.m_approved };
			parse_hex( mod.m_hash.c_str( ), mod.m_hash.size( ), stamp.m_hash.data( ), stamp.m_hash.size( ) );
			content.push_back( std::move( stamp ) );
		}

		for( const stamp::MessageWriter& message : stamp::content_mods( content ) )
			write( message, stream_t::changes );
	}

	// what they show on the HUD, when it changed (or always). nothing while the HUD is off.
	void DemoStamps::write_content_hud( bool always ) {
		std::vector< stamp::content_element_t > showing;

		if( get< hud::Hud >( ).on( ) ) {
			for( const mods::content_element_t& element : get< mods::ModLoader >( ).content_elements( ) )
				showing.push_back( shown( element ) );
		}

		if( !always && showing == m_content_hud )
			return;

		m_content_hud = std::move( showing );

		for( const stamp::MessageWriter& message : stamp::content_hud( m_content_hud ) )
			write( message, stream_t::changes );
	}

	void DemoStamps::content_hud_changed( ) {
		if( m_recording )
			write_content_hud( false );
	}

	// -- the custom actions --

	// those that could run now.
	void DemoStamps::write_ready_actions( ) {
		for( const custom_actions::ready_action_t& action : get< custom_actions::CustomActions >( ).ready( ) )
			write( stamp::custom_action( action.m_id, action.m_text ), stream_t::changes );
	}
}
