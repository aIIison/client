// what the loader says about its mods: the Mods page, the run badge, the demos and p2sr_status.
#include "mod_instance.h"
#include "report.h"
#include "text.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::mods {
	namespace {
		// p2sr_status's line of one mod.
		std::string mod_line( const mod_status_t& mod ) {
			// why it isn't on, else its own line.
			const mod_state_t state = mod_state( mod );
			std::string       detail;
			if( state == mod_state_t::failed )
				detail = mod.m_error;
			else if( state == mod_state_t::off )
				detail = mod.m_off;
			else if( state == mod_state_t::loaded )
				detail = mod.m_status_text;

			const char* separator = detail.empty( ) ? "" : ": ";
			const char* change    = "";
			if( switch_pending( mod ) )
				change = mod.m_enabled ? " (on from the next start)" : " (off from the next start)";

			// what it is.
			const char* version = mod.m_version.empty( ) ? "-" : mod.m_version.c_str( );
			const char* kind    = mod.m_native ? "native" : "content";
			const char* warning = unverified( mod ) ? " (unverified)" : "";

			char line[ 512 ];
			std::snprintf( line, sizeof( line ), "  %-24s %-8s %-8s %s%s%s%s%s", mod.m_id.c_str( ), version, kind,
			               mod_state_name( state ), warning, separator, detail.c_str( ), change );
			return line;
		}
	}

	std::vector< mod_status_t > ModLoader::mods( ) const {
		std::vector< mod_status_t > all = m_failed;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			mod_status_t status = instance->m_status;
			status.m_active     = allowed( *instance );
			all.push_back( status );
		}

		for( mod_status_t& status : all ) {
			const Config* config   = m_services.m_config;
			const bool    switched = config && status.m_switch != invalid_setting;
			status.m_enabled       = switched ? config->toggle( status.m_switch ) : status.m_enabled_at_start;
		}

		const auto by_id = []( const mod_status_t& left, const mod_status_t& right ) { return left.m_id < right.m_id; };
		std::sort( all.begin( ), all.end( ), by_id );

		return all;
	}

	bool unverified( const mod_status_t& status ) noexcept {
		if( status.m_native )
			return !status.m_first_party;

		return status.m_error.empty( ) && !status.m_approved;
	}

	bool ModLoader::any_unverified( bool native ) const noexcept {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			const mod_status_t& status = instance->m_status;
			if( status.m_loaded && status.m_native == native && unverified( status ) )
				return true;
		}

		return false;
	}

	// a native mod draws what it likes: only of the client's own is it known.
	void ModLoader::report( Report& report ) const {
		int         native{ };
		int         allowed_now{ };
		int         elements{ };
		const char* livesplit{ };

		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			const mod_status_t& status = instance->m_status;

			if( !status.m_loaded || !status.m_native )
				continue;

			++native;
			allowed_now += allowed( *instance ) ? 1 : 0;
			elements += static_cast< int >( instance->m_hud.size( ) );

			if( status.m_first_party && status.m_id == "livesplit" )
				livesplit = instance->text_value( "status" );
		}

		const char* const known = unverified_loaded( ) ? "unknown" : "known";

		report.state( "mod_hud", native ? known : "none" );
		report.value( "native_mods", native );
		report.value( "allowed", allowed_now );
		report.value( "elements", elements );

		// the mod says itself how it is connected, without an address.
		report.state( "livesplit", livesplit ? "loaded" : "none" );
		report.value( "says", livesplit );
	}

	bool ModLoader::unverified_loaded( ) const noexcept {
		return any_unverified( true );
	}

	bool ModLoader::unapproved_content_loaded( ) const noexcept {
		return any_unverified( false );
	}

	std::vector< native_mod_t > ModLoader::native_mods( ) const {
		std::vector< native_mod_t > native;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			const mod_status_t& status = instance->m_status;
			if( status.m_loaded && status.m_native )
				native.push_back( { status.m_id, instance->m_library_path, status.m_sha256, status.m_first_party } );
		}

		return native;
	}

	std::vector< content_mod_t > ModLoader::content_mods( ) const {
		std::vector< content_mod_t > content;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			const mod_status_t& status = instance->m_status;
			if( status.m_loaded && !status.m_native )
				content.push_back( { status.m_id, status.m_content_hash, status.m_approved } );
		}

		return content;
	}

	std::vector< content_element_t > ModLoader::content_elements( ) const {
		std::vector< content_element_t > showing;
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			if( !instance->m_status.m_loaded || instance->m_status.m_native )
				continue;

			for( const mod_document_t& element : instance->m_manifest.m_hud_elements ) {
				content_element_t shown{ };
				if( content_element( *instance, element, shown ) )
					showing.push_back( shown );
			}
		}

		return showing;
	}

	// one element of a content mod; false while it is hidden or was never added.
	bool ModLoader::content_element( const instance_t& instance, const mod_document_t& element,
	                                 content_element_t& shown ) const {
		const std::vector< std::string >& added = instance.m_hud;
		shown.m_id                              = instance.prefixed( element.m_id.c_str( ) );
		if( std::find( added.begin( ), added.end( ), shown.m_id ) == added.end( ) )
			return false;

		// where the manifest puts it: the registry refuses an id too long for its settings, and that one stays there.
		hud::layout_t place{ hud::anchor_t::top_left, element.m_x, element.m_y };

		// where the player's layout has it.
		const hud::HudRegistry* registry = m_services.m_hud;
		for( std::size_t index = 0; registry && index < registry->count( ); ++index ) {
			if( registry->element( index )->m_id != shown.m_id )
				continue;

			if( !registry->drawn( index ) )
				return false;

			place = registry->layout( index );
		}

		shown.m_anchor = place.m_anchor;
		shown.m_x      = hud::screen_x( place );
		shown.m_y      = hud::screen_y( place );
		return true;
	}

	bool ModLoader::value_text( const char* mod, const char* name, std::string& text ) const {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			if( !mod || !name || instance->m_manifest.m_id != mod )
				continue;

			for( const instance_t::value_t& value : instance->m_values ) {
				if( value.m_name != name )
					continue;

				switch( value.m_type ) {
				case P2SR_VALUE_TOGGLE:
					text = value.m_toggle ? "1" : "0";
					break;

				case P2SR_VALUE_INTEGER:
					text = std::to_string( value.m_integer );
					break;

				case P2SR_VALUE_DECIMAL:
					text = std::to_string( value.m_decimal );
					break;

				default:
					text = value.m_text.data( );
					break;
				}

				return true;
			}
		}

		return false;
	}

	// a summary, then a line for each mod folder.
	std::string ModLoader::status( ) const {
		const std::vector< mod_status_t > all = mods( );
		std::size_t                       loaded{ };

		for( const mod_status_t& mod : all )
			loaded += mod.m_loaded ? 1 : 0;

		std::string text = "mods: " + std::to_string( all.size( ) ) + " found, " + std::to_string( loaded ) + " loaded";

		if( m_services.m_safe_mode )
			text += ", safe mode";

		if( unverified_loaded( ) || unapproved_content_loaded( ) )
			text += ", unverified mods loaded";

		for( const mod_status_t& mod : all )
			text += "\n" + mod_line( mod );

		return text;
	}

	// -- what a status means --

	bool first_party( const first_party_mod_t* list, const std::string& id, const std::string& sha256 ) noexcept {
		for( ; list && list->m_id; ++list ) {
			if( id == list->m_id && sha256 == list->m_sha256 )
				return true;
		}

		return false;
	}

	mod_state_t mod_state( const mod_status_t& status ) noexcept {
		if( status.m_loaded )
			return status.m_active ? mod_state_t::loaded : mod_state_t::off_in_run;

		return status.m_error.empty( ) ? mod_state_t::off : mod_state_t::failed;
	}

	const char* mod_state_name( mod_state_t state ) noexcept {
		switch( state ) {
		case mod_state_t::loaded:
			return "loaded";

		case mod_state_t::off_in_run:
			return "off in Run mode";

		case mod_state_t::off:
			return "off";

		default:
			return "error";
		}
	}

	bool switch_pending( const mod_status_t& status ) noexcept {
		return status.m_switch != invalid_setting && status.m_enabled != status.m_enabled_at_start;
	}

	setting_id_t add_switch( Config& config, const std::string& id, const std::string& name ) {
		const std::string  setting  = "mods." + id;
		const setting_id_t existing = config.find( setting.c_str( ) );
		if( existing != invalid_setting )
			return existing;

		setting_info_t info{ };
		info.m_name        = keep_text( setting );
		info.m_owner       = "client";
		info.m_section     = "Mods";
		info.m_label       = keep_text( name.empty( ) ? id : name );
		info.m_description = "Loads this mod when the client starts.";
		info.m_type        = setting_type_t::toggle;
		info.m_default     = 1.0;

		return config.add( info );
	}
}
