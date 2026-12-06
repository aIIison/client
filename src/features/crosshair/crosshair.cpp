#include "crosshair.h"

#include "console.h"
#include "ui_images.h"

#include <cstring>
#include <iterator>
#include <vector>

namespace p2sr::crosshair {
	namespace {
		constexpr setting_choice_t crosshair_styles[]{
		    { "classic", "Classic" },
		    { "t", "T" },
		    { "dot", "Dot" },
		};

		constexpr setting_choice_t quickhud_styles[]{
		    { "brackets", "Brackets" },
		    { "bars", "Bars" },
		    { "squares", "Squares" },
		};

		constexpr const char* default_colour{ "#FFFFFF" };
		constexpr const char* default_blue{ "#40A0FF" };
		constexpr const char* default_orange{ "#FFA020" };

		// the two names the preview alternates between: the renderer keeps
		// a texture per source, so a changed picture gets the name not shown.
		constexpr const char* preview_names[]{ "crosshair_preview_a", "crosshair_preview_b" };

		// the options, in the order the section lists them.
		const setting_info_t option_settings[ option_count ]{
		    { style_setting, "client", section, "Crosshair style", "Four arms round a gap, the same without the top arm, or a dot.", setting_type_t::choice, 0.0, 0.0, 0.0,
		      "classic", crosshair_styles, std::size( crosshair_styles ) },
		    { size_setting, "client", section, "Arm length", "How long each arm of the crosshair is, in pixels.", setting_type_t::integer, 6.0, 0.0, 64.0, nullptr },
		    { gap_setting, "client", section, "Gap", "How far the arms keep from the centre, in pixels.", setting_type_t::integer, 3.0, 0.0, 64.0, nullptr },
		    { thickness_setting, "client", section, "Thickness", "How thick the arms and the dot are, in pixels.", setting_type_t::integer, 2.0, 1.0, 16.0, nullptr },
		    { outline_setting, "client", section, "Outline", "A black border round the crosshair this many pixels wide, so it shows on any wall; 0 for none.",
		      setting_type_t::integer, 1.0, 0.0, 4.0, nullptr },
		    { colour_setting, "client", section, "Colour", "The crosshair's colour as #RRGGBB, for example #00FF00 for green.", setting_type_t::text, 0.0, 0.0, 0.0, default_colour },
		    { alpha_setting, "client", section, "Opacity", "How opaque the crosshair is, from 0 (unseen) to 255 (solid).", setting_type_t::integer, 255.0, 0.0, 255.0, nullptr },
		    { centre_dot_setting, "client", section, "Centre dot", "A dot on the centre as well as the arms.", setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { quickhud_style_setting, "client", section, "Portal indicator style",
		      "How the portal indicator shows each portal: brackets like the game's, bars or squares. Filled while the portal is placed.", setting_type_t::choice, 0.0, 0.0,
		      0.0, "brackets", quickhud_styles, std::size( quickhud_styles ) },
		    { blue_setting, "client", section, "Blue portal colour", "The blue portal's side of the indicator, as #RRGGBB.", setting_type_t::text, 0.0, 0.0, 0.0, default_blue },
		    { orange_setting, "client", section, "Orange portal colour", "The orange portal's side of the indicator, as #RRGGBB.", setting_type_t::text, 0.0, 0.0, 0.0,
		      default_orange },
		};

		std::int32_t integer_or( const Config& config, const char* name, std::int32_t fallback ) noexcept {
			const setting_id_t setting = config.find( name );
			return setting == invalid_setting ? fallback : config.integer( setting );
		}

		const char* text_or( const Config& config, const char* name, const char* fallback ) noexcept {
			const setting_id_t setting = config.find( name );
			return setting == invalid_setting ? fallback : config.text( setting );
		}

		std::uint32_t colour_or( const Config& config, const char* name, const char* fallback ) noexcept {
			std::uint32_t colour{ };
			if( !parse_colour( text_or( config, name, fallback ), colour ) )
				parse_colour( fallback, colour );
			return colour;
		}
	}

	crosshair_options_t crosshair_options( const Config& config ) noexcept {
		crosshair_options_t options{ };
		const char*         style = text_or( config, style_setting, "classic" );
		options.m_style           = std::strcmp( style, "t" ) == 0     ? crosshair_style_t::t_shape
		                            : std::strcmp( style, "dot" ) == 0 ? crosshair_style_t::dot
		                                                               : crosshair_style_t::classic;
		options.m_size            = integer_or( config, size_setting, options.m_size );
		options.m_gap             = integer_or( config, gap_setting, options.m_gap );
		options.m_thickness       = integer_or( config, thickness_setting, options.m_thickness );
		options.m_outline         = integer_or( config, outline_setting, options.m_outline );
		const setting_id_t dot    = config.find( centre_dot_setting );
		options.m_centre_dot      = dot != invalid_setting && config.toggle( dot );
		options.m_colour          = with_alpha( colour_or( config, colour_setting, default_colour ), integer_or( config, alpha_setting, 255 ) );
		return options;
	}

	quickhud_options_t quickhud_options( const Config& config ) noexcept {
		quickhud_options_t options{ };
		const char*        style = text_or( config, quickhud_style_setting, "brackets" );
		options.m_style          = std::strcmp( style, "bars" ) == 0      ? quickhud_style_t::bars
		                           : std::strcmp( style, "squares" ) == 0 ? quickhud_style_t::squares
		                                                                  : quickhud_style_t::brackets;
		options.m_blue           = colour_or( config, blue_setting, default_blue );
		options.m_orange         = colour_or( config, orange_setting, default_orange );
		return options;
	}

	Crosshair::~Crosshair( ) {
		remove( );
	}

	setting_id_t Crosshair::add_setting( const setting_info_t& info ) {
		const setting_id_t existing = m_sources.m_config->find( info.m_name );
		return existing != invalid_setting ? existing : m_sources.m_config->add( info );
	}

	bool Crosshair::install( const crosshair_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_config || !sources.m_draw || !sources.m_portal_gun || !sources.m_scale )
			return false;

		m_sources = sources;
		bool ok   = true;
		for( std::size_t index = 0; index < m_settings.size( ); ++index ) {
			m_settings[ index ] = add_setting( option_settings[ index ] );
			ok                  = ok && m_settings[ index ] != invalid_setting;
		}
		m_listening = sources.m_config->add_listener( &on_setting, this );
		ok          = ok && m_listening && sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		m_installed = true;
		if( !ok ) {
			remove( );
			return false;
		}

		read_options( );
		build_preview( );
		return true;
	}

	void Crosshair::remove( ) {
		if( !m_installed )
			return;

		if( m_shown )
			m_sources.m_draw->clear( draw_layer_t::crosshair );
		m_sources.m_events->remove_listeners( this );
		if( m_listening )
			m_sources.m_config->remove_listener( &on_setting, this );
		// the heading lets go of the picture before it goes.
		if( m_preview >= 0 && m_sources.m_set_preview )
			m_sources.m_set_preview( m_sources.m_context, "" );
		for( const char* name : preview_names )
			remove_ui_image( name );

		m_installed = false;
		m_listening = false;
		m_shown     = false;
		m_preview   = -1;
		m_sources   = { };
	}

	void Crosshair::set_enabled( bool crosshair, bool quickhud ) {
		if( crosshair == m_crosshair && quickhud == m_quickhud )
			return;
		m_crosshair = crosshair;
		m_quickhud  = quickhud;
		m_state     = { };
		m_dirty     = true;
	}

	void Crosshair::read_options( ) {
		m_options          = crosshair_options( *m_sources.m_config );
		m_quickhud_options = quickhud_options( *m_sources.m_config );
	}

	void Crosshair::on_setting( void* context, setting_id_t setting ) {
		auto* self = static_cast< Crosshair* >( context );
		for( const setting_id_t option : self->m_settings ) {
			if( option == setting ) {
				self->read_options( );
				self->m_dirty = true;
				self->build_preview( );
				return;
			}
		}
	}

	void Crosshair::on_frame( void* context, const frame_event_t& event ) {
		auto* self = static_cast< Crosshair* >( context );
		// both off: this branch is the whole cost, after one frame that
		// takes the shapes away.
		if( !self->m_crosshair && !self->m_quickhud && !self->m_shown )
			return;

		const game_state_t& state    = *event.m_state;
		const bool          in_level = state.m_map[ 0 ] && !state.m_loading;
		if( !in_level || ( !self->m_crosshair && !self->m_quickhud ) ) {
			if( self->m_shown ) {
				self->m_sources.m_draw->clear( draw_layer_t::crosshair );
				self->m_shown = false;
				self->m_dirty = true;
			}
			return;
		}

		const float scale = self->m_sources.m_scale( self->m_sources.m_context );
		if( scale != self->m_scale ) {
			self->m_scale = scale;
			self->m_dirty = true;
		}
		if( self->m_quickhud ) {
			quickhud_state_t gun{ };
			if( !self->m_sources.m_portal_gun( self->m_sources.m_context, gun ) )
				gun = { };
			if( gun != self->m_state ) {
				self->m_state = gun;
				self->m_dirty = true;
				// one line when the portals change; the game tests read it.
				console_print( "[p2sr] custom_quickhud: gun %s, blue %s, orange %s\n", gun.m_held ? "held" : "not held",
				               !gun.m_can_fire[ 0 ] ? "can't fire" : gun.m_placed[ 0 ] ? "placed"
				                                                                       : "not placed",
				               !gun.m_can_fire[ 1 ] ? "can't fire" : gun.m_placed[ 1 ] ? "placed"
				                                                                       : "not placed" );
			}
		}
		if( self->m_dirty || !self->m_shown )
			self->build( );
	}

	void Crosshair::build( ) {
		WorldDraw& draw = *m_sources.m_draw;
		draw.clear( draw_layer_t::crosshair );
		std::size_t count = 0;
		if( m_crosshair ) {
			crosshair_rects( m_options, m_scale, m_rects );
			for( std::size_t index = 0; index < m_rects.m_count; ++index ) {
				const rect_t& rect = m_rects.m_rects[ index ];
				count += draw.add_screen_rect( draw_layer_t::crosshair, rect.m_x, rect.m_y, rect.m_width, rect.m_height, rect.m_colour, rect.m_key ) ? 1 : 0;
			}
		}
		if( m_quickhud ) {
			quickhud_rects( m_quickhud_options, m_state, m_scale, m_rects );
			for( std::size_t index = 0; index < m_rects.m_count; ++index ) {
				const rect_t& rect = m_rects.m_rects[ index ];
				count += draw.add_screen_rect( draw_layer_t::crosshair, rect.m_x, rect.m_y, rect.m_width, rect.m_height, rect.m_colour, rect.m_key ) ? 1 : 0;
			}
		}
		m_shown = true;
		m_dirty = false;
		console_print( "[p2sr] custom_crosshair: %zu shapes at %.3fx\n", count, m_scale );
	}

	// the crosshair and an example quickhud (blue placed, orange not), as
	// they look with the options now; built on a change, never per frame.
	void Crosshair::build_preview( ) {
		if( !m_sources.m_set_preview )
			return;

		std::vector< std::uint8_t > pixels( static_cast< std::size_t >( preview_side ) * preview_side * 4, 0 );
		rect_list_t                 rects{ };
		quickhud_state_t            example{ };
		example.m_held          = true;
		example.m_can_fire[ 0 ] = example.m_can_fire[ 1 ] = true;
		example.m_placed[ 0 ]                             = true;
		quickhud_rects( m_quickhud_options, example, preview_scale, rects );
		rasterize( rects, preview_side, pixels.data( ) );
		crosshair_rects( m_options, preview_scale, rects );
		rasterize( rects, preview_side, pixels.data( ) );

		const int   next = m_preview == 0 ? 1 : 0;
		const char* name = preview_names[ next ];
		char        source[ 64 ]{ };
		// the name not shown: its old texture goes with it.
		remove_ui_image( name );
		if( !add_ui_image( name, preview_side, preview_side, pixels.data( ) ) || !ui_image_source( name, source, sizeof( source ) ) )
			return;
		m_sources.m_set_preview( m_sources.m_context, source );
		m_preview = next;
	}
}
