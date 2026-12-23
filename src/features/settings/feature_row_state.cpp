// what a row says and offers: why it is locked, off or different here, and its menu.
#include "feature_rows.h"
#include "game_options/cvar_rows.h"
#include "settings_layout.h"
#include "settings_model.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::settings {
	namespace {
		// what an on/off row can be bound to.
		constexpr std::uint32_t switch_binds{ row_offer::toggle_bind | row_offer::hold_binds };

		// a row's tag: its first exception as "CM: 60", and how many more (" · +2").
		std::string places_tag( const std::vector< exception_t >& exceptions, const setting_info_t& info ) {
			const exception_t& first = exceptions.front( );

			std::string tag = place_label( first.m_place, true ) + ": " +
			                  SettingsModel::value_text( info, first.m_value );
			if( exceptions.size( ) > 1 )
				tag += " \xC2\xB7 +" + std::to_string( exceptions.size( ) - 1 );

			return tag;
		}

		// a row that only acts while another is on: its setting, the row it follows and what the first says
		// while the second is off.
		struct dependent_t {
			const char* m_setting;
			const char* m_parent;
			const char* m_note;
		};

		constexpr dependent_t dependents[]{
		    { game_options::CvarRows::brightness_setting, game_options::CvarRows::fullbright_setting,
		      "Turn Fullbright on to set its brightness" },
		};

		// the funnel row in a fullgame run, which keeps the game's.
		constexpr const char funnel_note[]{
		    "A fullgame run keeps the funnel on. Challenge mode runs and Practice mode can switch it off." };

		constexpr const char pending_note[]{ "Not approved for runs yet: while it's on, the run badge says so" };

		// the settings that belong to a feature without being its on/off row: its tool row (session_rows.h)
		// and its tuning. a practice_only feature's are locked in Run mode, as its row is.
		struct owned_setting_t {
			const char* m_setting;
			feature_t   m_feature;
		};

		// in Settings' order: the first section of a page carries its note (practice_sections).
		constexpr owned_setting_t owned_settings[]{
		    { instant_savestates_row, feature_t::savestates },
		    { "instant_restart_lead", feature_t::instant_restart },
		    { "tool_noclip", feature_t::noclip },
		    { "tool_timescale", feature_t::timescale },
		    { "practice_timescale", feature_t::timescale },
		    { "savestate_slot", feature_t::savestates },
		    { "bookmark_slot", feature_t::teleports },
		    { "guest_bookmarks", feature_t::teleports },
		    { "guest_savestates", feature_t::savestates },
		    { "tool_segment_loop", feature_t::segment_loops },
		    { "tool_loop_bookmarks", feature_t::segment_loops },
		    { "split_loop_start", feature_t::segment_loops },
		    { "split_loop_end", feature_t::segment_loops },
		    { "ehm_slot", feature_t::custom_ehm },
		    { "ehm_serial", feature_t::custom_ehm },
		    { "trigger_view_every_trigger", feature_t::trigger_view },
		    { "takeover_point", feature_t::takeover },
		    { "takeover_lead_in", feature_t::takeover },
		    { "tool_recorded_partner", feature_t::recorded_partner },
		    { "recorded_partner_robot", feature_t::recorded_partner },
		    { "recorded_partner_timing", feature_t::recorded_partner },
		};

		// once on a Settings page with practice-only rows, in Run mode.
		constexpr const char practice_note[]{
		    "The greyed rows work in Practice mode. In Run mode they keep their values." };

		// a reason's length without a closing "unavailable" ("optional shadow-depth reuse unavailable"):
		// the note says it once, in front.
		std::size_t without_unavailable( const char* reason ) noexcept {
			constexpr const char  word[]{ " unavailable" };
			constexpr std::size_t length = sizeof( word ) - 1;

			const std::size_t size   = std::strlen( reason );
			const bool        closes = size > length && std::strcmp( reason + size - length, word ) == 0;
			return closes ? size - length : size;
		}

		// "name: text", "name unavailable: text" or "name text": the text after the name.
		const char* after_prefix( const char* line, const char* name ) noexcept {
			// does it start with the name?
			const std::size_t length = std::strlen( name );
			if( std::strncmp( line, name, length ) != 0 )
				return nullptr;
			if( line[ length ] != ':' && line[ length ] != ' ' )
				return nullptr;

			// what sits between it and the text.
			constexpr const char unavailable[]{ " unavailable:" };
			const char*          rest = line + length;
			if( std::strncmp( rest, unavailable, sizeof( unavailable ) - 1 ) == 0 )
				rest += sizeof( unavailable ) - 1;

			while( *rest == ':' || *rest == ' ' )
				++rest;

			return rest;
		}
	}

	const char* feature_reason( feature_t which, const std::vector< std::string >& errors ) noexcept {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count )
			return nullptr;

		// what the feature itself said.
		for( const std::string& error : errors ) {
			if( const char* rest = after_prefix( error.c_str( ), feature_table[ index ].m_name ) )
				return rest;
		}

		// a whole group that didn't install says so once.
		if( feature_table[ index ].m_group == feature_group_t::performance ) {
			for( const std::string& error : errors ) {
				if( const char* rest = after_prefix( error.c_str( ), "performance fixes" ) )
					return rest;
			}
		}

		return nullptr;
	}

	// -- what is locked --

	const char* FeatureSettings::section_lock( setting_id_t setting ) const noexcept {
		if( !m_installed || !m_locked_section || setting == invalid_setting )
			return nullptr;

		const setting_info_t* info = m_config->info( setting );
		if( !info || !info->m_section || std::strcmp( info->m_section, m_locked_section ) != 0 )
			return nullptr;

		return m_locked_note;
	}

	void FeatureSettings::heading_state( void* context, const char* section, char* note, std::size_t size ) {
		const auto& self = *static_cast< const FeatureSettings* >( context );
		if( !section )
			return;

		// the crosshair's lock covers the portal indicator, which Settings shows on its own.
		const bool crosshair = std::strcmp( section, "Crosshair" ) == 0 ||
		                       std::strcmp( section, indicator_section ) == 0;
		if( self.m_locked_section && crosshair ) {
			copy_text( note, size, self.m_locked_note );
			return;
		}

		// Run mode locks a Settings page's practice-only rows; the Session settings panel says so once at
		// its top instead.
		if( !self.m_installed || !self.run_mode( ) )
			return;

		const char*       sections[ max_practice_sections ]{ };
		const std::size_t count = self.practice_sections( sections, max_practice_sections );
		for( std::size_t index = 0; index < count; ++index ) {
			if( std::strcmp( sections[ index ], section ) == 0 )
				copy_text( note, size, practice_note );
		}
	}

	bool place_item( const std::vector< exception_t >& exceptions, const setting_info_t& info, std::size_t index,
	                 char* label, std::size_t size ) {
		if( index >= exceptions.size( ) )
			return false;

		const exception_t& exception = exceptions[ index ];
		const std::string  value     = SettingsModel::value_text( info, exception.m_value );
		copy_text( label, size, place_label( exception.m_place ) + ": " + value );

		return true;
	}

	feature_t FeatureSettings::owner_of( const char* setting ) noexcept {
		for( const owned_setting_t& owned : owned_settings ) {
			if( setting && std::strcmp( owned.m_setting, setting ) == 0 )
				return owned.m_feature;
		}

		return feature_t::count;
	}

	bool FeatureSettings::run_mode( ) const {
		return !m_sources.m_mode || m_sources.m_mode( m_sources.m_context ) == run_mode_t::run;
	}

	bool FeatureSettings::practice_locked( setting_id_t setting ) const {
		const setting_info_t* info  = m_installed ? m_config->info( setting ) : nullptr;
		const feature_t       owner = info ? owner_of( info->m_name ) : feature_t::count;
		if( owner == feature_t::count )
			return false;

		return feature_info( owner ).m_run_status == run_status_t::practice_only && run_mode( );
	}

	std::size_t FeatureSettings::practice_sections( const char** sections, std::size_t capacity ) const {
		if( !m_installed )
			return 0;

		std::size_t count{ };
		for( const owned_setting_t& owned : owned_settings ) {
			// a practice-only setting the Settings screen lists.
			const setting_id_t    setting = m_config->find( owned.m_setting );
			const setting_info_t* info    = setting != invalid_setting ? m_config->info( setting ) : nullptr;
			if( !info || feature_info( owned.m_feature ).m_run_status != run_status_t::practice_only )
				continue;
			if( panel_only( info->m_name ) )
				continue;

			// its section, unless its page has one.
			const char* section = shown_section( *info );
			bool        listed  = false;

			for( std::size_t index = 0; index < count && !listed; ++index )
				listed = section_page( sections[ index ] ) == section_page( section );

			if( !listed && count < capacity )
				sections[ count++ ] = section;
		}

		return count;
	}

	const char* FeatureSettings::section_lock( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count ? section_lock( m_ids[ index ] ) : nullptr;
	}

	// -- a row's menu --

	std::uint32_t FeatureSettings::offers( setting_id_t setting ) const {
		if( !m_installed )
			return 0;

		// a feature's row.
		const feature_t which = feature_of( setting );
		if( which != feature_t::count ) {
			if( !conditional_row( which ) )
				return 0;

			const bool toggle = feature_info( which ).m_maximum <= 1;
			return row_offer::places | ( toggle ? switch_binds : row_offer::value_bind );
		}

		// a switch over several rows has no value of its own to limit.
		if( ( setting == m_performance && setting != invalid_setting ) || group_index( setting ) != max_groups )
			return row_offer::toggle_bind;
		if( !plain_row( setting ) )
			return 0;

		// any other row, by its type.
		const setting_type_t type = m_config->info( setting )->m_type;
		if( type == setting_type_t::toggle )
			return row_offer::places | switch_binds;

		const bool number = type == setting_type_t::integer || type == setting_type_t::decimal;
		return row_offer::places | ( number ? row_offer::value_bind : 0u );
	}

	std::uint32_t FeatureSettings::row_menu( void* context, setting_id_t setting, char* tag, std::size_t size ) {
		const auto&                      self       = *static_cast< const FeatureSettings* >( context );
		const std::vector< exception_t > exceptions = self.places( setting );

		std::string shown;
		if( !exceptions.empty( ) )
			shown = places_tag( exceptions, *self.m_config->info( setting ) );
		copy_text( tag, size, shown );

		return self.offers( setting );
	}

	// -- the note under a row --

	bool FeatureSettings::row_state( void* context, setting_id_t setting, char* note, std::size_t size ) {
		const auto& self = *static_cast< const FeatureSettings* >( context );
		if( setting == self.m_performance && setting != invalid_setting )
			return self.performance_state( note, size );

		if( const std::size_t slot = self.group_index( setting ); slot != max_groups )
			return self.group_state( slot, note, size );

		const feature_t which = self.feature_of( setting );
		if( which == feature_t::count )
			return self.plain_state( setting, note, size );

		return self.feature_state( which, setting, note, size );
	}

	// the switch for all of them works while any of them does.
	bool FeatureSettings::performance_state( char* note, std::size_t size ) const {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( performance_row( which ) && m_ids[ index ] != invalid_setting && available( which ) )
				return false;
		}

		return note_unavailable( feature_t::frame_limiter, note, size );
	}

	// a group's row works while any member does, and waits for the verifiers while any member does.
	bool FeatureSettings::group_state( std::size_t slot, char* note, std::size_t size ) const {
		const group_row_t& group = group_rows[ slot ];
		bool               works{ };
		bool               pending{ };

		for( const feature_t member : group ) {
			works   = works || available( member );
			pending = pending || feature_info( member ).m_run_status == run_status_t::pending_approval;
		}

		if( !works )
			return note_unavailable( group.m_members[ 0 ], note, size );
		if( pending )
			copy_text( note, size, pending_note );

		return false;
	}

	// a row that isn't a feature's.
	bool FeatureSettings::plain_state( setting_id_t setting, char* note, std::size_t size ) const {
		// a practice-only tool's own row or tuning: locked in Run mode, keeping its value; its section or
		// panel says why once.
		if( section_lock( setting ) || practice_locked( setting ) )
			return true;

		const setting_info_t* info = m_config->info( setting );
		if( !info )
			return false;

		// a tool that can't be used where the player is, or needs something first.
		const char* lock = m_sources.m_locked ? m_sources.m_locked( m_sources.m_context, info->m_name ) : nullptr;
		if( lock ) {
			copy_text( note, size, lock );
			return true;
		}

		// the row that brings instant savestates doesn't ask for them.
		const bool brings_need = std::strcmp( info->m_name, instant_savestates_row ) == 0;
		if( !brings_need && note_need( owner_of( info->m_name ), note, size ) )
			return false;

		// a row that follows another says so while that one is off.
		for( const dependent_t& dependent : dependents ) {
			const setting_id_t parent = m_config->find( dependent.m_parent );
			if( std::strcmp( info->m_name, dependent.m_setting ) != 0 || parent == invalid_setting )
				continue;

			if( !m_config->toggle( parent ) ) {
				copy_text( note, size, dependent.m_note );
				return true;
			}
		}

		note_elsewhere( setting, note, size );
		return false;
	}

	bool FeatureSettings::feature_state( feature_t which, setting_id_t setting, char* note, std::size_t size ) const {
		if( !available( which ) )
			return note_unavailable( which, note, size );

		// does the mode allow it?
		const run_status_t status = feature_info( which ).m_run_status;
		const run_mode_t   mode   = m_sources.m_mode ? m_sources.m_mode( m_sources.m_context ) : run_mode_t::run;
		const bool run_allowed    = m_sources.m_run_allowed && m_sources.m_run_allowed( m_sources.m_context, which );

		if( status == run_status_t::practice_only && mode == run_mode_t::run && !run_allowed ) {
			// locked; the Session settings panel says why once. the funnel is a run option, so its row says it
			// itself.
			if( which == feature_t::funnel_into_portals )
				copy_text( note, size, funnel_note );

			return true;
		}

		// a locked section: the row keeps the value it has and only fades; the note is once under the
		// heading (heading_state).
		if( section_lock( setting ) )
			return true;

		if( note_need( which, note, size ) )
			return false;

		// a row that doesn't act here says so first: its value isn't used.
		if( note_elsewhere( setting, note, size ) )
			return false;

		// a rate the rules allow only from a minimum on: below it the row is off in Run mode, and the note
		// says so there.
		const int minimum = feature_info( which ).m_run_minimum;
		if( minimum > 0 && mode == run_mode_t::run ) {
			std::snprintf( note, size, "Runs allow 0 or %d and up: in Run mode 1 to %d count as off", minimum,
			               minimum - 1 );
			return false;
		}

		if( status == run_status_t::pending_approval )
			copy_text( note, size, pending_note );

		return false;
	}

	bool FeatureSettings::available( feature_t which ) const {
		return !m_sources.m_available || m_sources.m_available( m_sources.m_context, which );
	}

	bool FeatureSettings::note_unavailable( feature_t which, char* note, std::size_t size ) const {
		const char* reason = m_sources.m_reason ? m_sources.m_reason( m_sources.m_context, which ) : nullptr;
		if( !reason || !reason[ 0 ] )
			reason = "it couldn't start in this game session";

		std::snprintf( note, size, "Unavailable: %.*s", static_cast< int >( without_unavailable( reason ) ), reason );
		return true;
	}

	// where an exception holds, the row says what it is there.
	bool FeatureSettings::note_elsewhere( setting_id_t setting, char* note, std::size_t size ) const {
		const exception_t*    place = holding_here( setting );
		const setting_info_t* info  = m_config->info( setting );
		if( !place || !info )
			return false;

		const std::string value = SettingsModel::value_text( *info, place->m_value );
		copy_text( note, size, place_label( place->m_place ) + " here: " + value );

		return true;
	}

	// what a feature that works still needs.
	bool FeatureSettings::note_need( feature_t owner, char* note, std::size_t size ) const {
		if( owner == feature_t::count || !m_sources.m_need )
			return false;

		const char* need = m_sources.m_need( m_sources.m_context, owner );
		if( !need || !need[ 0 ] )
			return false;

		copy_text( note, size, need );
		return true;
	}
}
