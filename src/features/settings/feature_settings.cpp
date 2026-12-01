#include "feature_settings.h"

#include "text.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace p2sr::settings {
	namespace {
		// a row's label in the settings list. every row a player switches has
		// one; the rest are left out (FeatureSettings::listed).
		struct row_label_t {
			feature_t   m_feature;
			const char* m_label;
		};

		constexpr row_label_t row_labels[]{
		    { feature_t::cm_timer, "Challenge mode timer" },
		    { feature_t::autosplitter, "Fullgame autosplitter" },
		    { feature_t::load_removal, "Load removal" },
		    { feature_t::triggers, "Split triggers" },
		    { feature_t::auto_demos, "Auto demos" },
		    { feature_t::hud, "HUD" },
		    { feature_t::pb_ghost, "PB ghost" },
		    { feature_t::auto_restart, "Restart behind PB pace" },
		    { feature_t::coop_link, "Coop link" },
		    { feature_t::leaderboards, "Leaderboards" },
		    { feature_t::hold_fov, "Keep my field of view" },

		    { feature_t::savestates, "Savestates" },
		    { feature_t::teleports, "Bookmarks" },
		    { feature_t::noclip, "Noclip" },
		    { feature_t::timescale, "Timescale" },
		    { feature_t::trigger_view, "Show triggers" },
		    { feature_t::segment_loops, "Segment loops" },
		    { feature_t::trigger_editor, "Trigger editor" },

		    { feature_t::frame_limiter, "Steadier frame limiter" },
		    { feature_t::shadow_cache, "Shadow receiver cache" },
		    { feature_t::multicore, "Keep multicore rendering" },
		    { feature_t::flashlight_flush, "Faster flashlight flush" },
		    { feature_t::xinput_throttle, "Fewer controller probes" },
		    { feature_t::occlusion_skip, "Skip empty occlusion pass" },
		    { feature_t::vgui_shadow_skip, "No shadows from in-world screens" },
		    { feature_t::shadow_depth_reuse, "Reuse shadow depth maps" },
		    { feature_t::shadow_cull, "Skip unseen shadow depth maps" },
		    { feature_t::partner_view_fps, "Partner view rate" },
		    { feature_t::shadow_depth_fps, "Shadow depth refresh rate" },
		    { feature_t::vgui_screen_fps, "In-world screen rate" },
		    { feature_t::frame_queue_depth, "Render queue depth" },
		    { feature_t::load_screen_delays, "Skip loading screen delays" },
		    { feature_t::load_progress_fps, "Loading screen repaint rate" },

		    { feature_t::hide_stock_menu, "Hide the game's main menu" },
		    { feature_t::lean_mounts, "Lean content mounts" },
		    { feature_t::loading_screen, "Client loading screen" },
		    { feature_t::hide_cm_popup, "Hide challenge mode popups" },
		    { feature_t::coop_lobby, "Client coop lobby" },
		    { feature_t::console, "Client console" },
		};

		const char* label_of( feature_t which ) noexcept {
			for( const row_label_t& row : row_labels ) {
				if( row.m_feature == which )
					return row.m_label;
			}

			return nullptr;
		}

		// the settings list's section for a group.
		const char* section_of( feature_group_t group ) noexcept {
			switch( group ) {
			case feature_group_t::client:
				return "Features";
			case feature_group_t::practice:
				return "Practice";
			case feature_group_t::performance:
				return "Performance";
			case feature_group_t::frontend:
				return "Menu";
			}

			return "Features";
		}

		// what the config keeps a pointer to for as long as it lives: the
		// setting names ("feature_<row>") and the descriptions (the row's
		// help as a sentence). static, so they outlive any Config.
		char setting_names[ feature_count ][ 48 ]{ };
		char descriptions[ feature_count ][ 256 ]{ };

		void fill_texts( std::size_t index ) noexcept {
			std::snprintf( setting_names[ index ], sizeof( setting_names[ index ] ), "feature_%s", feature_table[ index ].m_name );
			std::snprintf( descriptions[ index ], sizeof( descriptions[ index ] ), "%s.", feature_table[ index ].m_help );
			descriptions[ index ][ 0 ] = static_cast< char >( std::toupper( static_cast< unsigned char >( descriptions[ index ][ 0 ] ) ) );
		}

		// "name: text", "name unavailable: text" or "name text": the text
		// after the name.
		const char* after_prefix( const char* line, const char* name ) noexcept {
			const std::size_t length = std::strlen( name );
			if( std::strncmp( line, name, length ) != 0 || ( line[ length ] != ':' && line[ length ] != ' ' ) )
				return nullptr;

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

	FeatureSettings::~FeatureSettings( ) {
		remove( );
	}

	bool FeatureSettings::listed( feature_t which ) noexcept {
		return label_of( which ) != nullptr;
	}

	bool FeatureSettings::install( Config& config, const sources_t& sources ) {
		if( m_installed )
			return true;

		m_config  = &config;
		m_sources = sources;
		m_ids.fill( invalid_setting );
		bool ok = true;
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const auto            which = static_cast< feature_t >( index );
			const feature_info_t& row   = feature_table[ index ];
			if( !listed( which ) )
				continue;

			fill_texts( index );
			const bool     toggle = row.m_maximum <= 1;
			setting_info_t info{ setting_names[ index ],
			                     "client",
			                     section_of( row.m_group ),
			                     label_of( which ),
			                     descriptions[ index ],
			                     toggle ? setting_type_t::toggle : setting_type_t::integer,
			                     static_cast< double >( row.m_default ),
			                     0.0,
			                     toggle ? 0.0 : static_cast< double >( row.m_maximum ),
			                     nullptr,
			                     false };
			// a client started again finds its settings still there.
			m_ids[ index ] = config.find( info.m_name );
			if( m_ids[ index ] == invalid_setting )
				m_ids[ index ] = config.add( info );
			if( m_ids[ index ] == invalid_setting ) {
				ok = false;
				continue;
			}

			// the saved value, which the config applied as the setting was added.
			if( m_sources.m_apply )
				m_sources.m_apply( m_sources.m_context, which, toggle ? ( config.toggle( m_ids[ index ] ) ? 1 : 0 ) : config.integer( m_ids[ index ] ) );
		}

		ok          = config.add_listener( &on_change, this ) && ok;
		m_installed = true;
		return ok;
	}

	void FeatureSettings::remove( ) {
		if( !m_installed )
			return;

		m_config->remove_listener( &on_change, this );
		m_installed = false;
	}

	feature_t FeatureSettings::feature_of( setting_id_t setting ) const noexcept {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( m_ids[ index ] == setting && setting != invalid_setting )
				return static_cast< feature_t >( index );
		}

		return feature_t::count;
	}

	bool FeatureSettings::set( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );
		if( !m_installed || index >= feature_count || m_ids[ index ] == invalid_setting )
			return false;

		m_writing     = true;
		const bool ok = feature_table[ index ].m_maximum <= 1 ? m_config->set_toggle( m_ids[ index ], value != 0 ) : m_config->set_integer( m_ids[ index ], value );
		m_writing     = false;
		if( ok )
			m_config->save( );
		return ok;
	}

	void FeatureSettings::on_change( void* context, setting_id_t setting ) {
		auto&           self  = *static_cast< FeatureSettings* >( context );
		const feature_t which = self.feature_of( setting );
		if( self.m_writing || which == feature_t::count || !self.m_sources.m_apply )
			return;

		const bool toggle = feature_info( which ).m_maximum <= 1;
		self.m_sources.m_apply( self.m_sources.m_context, which, toggle ? ( self.m_config->toggle( setting ) ? 1 : 0 ) : self.m_config->integer( setting ) );
	}

	bool FeatureSettings::row_state( void* context, setting_id_t setting, char* note, std::size_t size ) {
		const auto&     self  = *static_cast< const FeatureSettings* >( context );
		const feature_t which = self.feature_of( setting );
		if( which == feature_t::count )
			return false;

		const sources_t& sources = self.m_sources;
		if( sources.m_available && !sources.m_available( sources.m_context, which ) ) {
			const char* reason = sources.m_reason ? sources.m_reason( sources.m_context, which ) : nullptr;
			std::snprintf( note, size, "Unavailable: %s", reason && reason[ 0 ] ? reason : "it couldn't start in this game session" );
			return true;
		}

		const run_status_t status = feature_info( which ).m_run_status;
		const run_mode_t   mode   = sources.m_mode ? sources.m_mode( sources.m_context ) : run_mode_t::run;
		if( status == run_status_t::practice_only && mode == run_mode_t::run ) {
			copy_text( note, size, "Practice mode only: switch with Run / Practice in the pause menu" );
			return true;
		}
		if( status == run_status_t::pending_approval )
			copy_text( note, size, "Not approved for runs yet: while it's on, the run badge says so" );
		return false;
	}
}
