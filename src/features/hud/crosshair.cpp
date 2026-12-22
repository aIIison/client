#include "crosshair.h"

#include "console.h"
#include "crosshair_migration.h"
#include "shell.h"
#include "render/ui_images.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <system_error>
#include <vector>

namespace p2sr::crosshair {
	namespace {
		// the shapes each style lists first, then the pictures.
		constexpr setting_choice_t crosshair_styles[]{
		    { "classic", "Classic" },
		    { "classic_dot", "Classic with a centre dot" },
		    { "t", "T" },
		    { "t_dot", "T with a centre dot" },
		    { "dot", "Dot" },
		};

		constexpr setting_choice_t quickhud_styles[]{
		    { "brackets", "Brackets" },
		    { "bars", "Bars" },
		    { "squares", "Squares" },
		    { hidden_choice, "Hidden" },
		};

		constexpr setting_choice_t scalings[]{
		    { smooth_choice, "Smooth" },
		    { point_choice, "Point (crisp)" },
		};

		constexpr const char* default_colour{ "#FFFFFF" };
		constexpr const char* default_blue{ "#40A0FF" };
		constexpr const char* default_orange{ "#FFA020" };

		// the two names the preview alternates between: the renderer keeps
		// a texture per source, so a changed picture gets the name not shown.
		constexpr const char* preview_names[]{ "crosshair_preview_a", "crosshair_preview_b" };

		// how often the folder is listed again while Settings is open.
		constexpr double scan_interval{ 1.0 };

		// the options but the two styles, whose lists are the Crosshair's
		// own (install adds those). The layout (settings_layout.cpp) puts
		// them in their groups.
		const setting_info_t option_settings[ option_count - 2 ]{
		    { size_setting, "client", section, "Arm length",
		      "How long each arm of the crosshair is, in pixels; fractions such as 2.5 are drawn smoothly.",
		      setting_type_t::decimal, 6.0, 0.0, 64.0, nullptr },
		    { gap_setting, "client", section, "Gap", "How far the arms keep from the centre, in pixels.",
		      setting_type_t::decimal, 3.0, 0.0, 64.0, nullptr },
		    { thickness_setting, "client", section, "Thickness", "How thick the arms and the dot are, in pixels.",
		      setting_type_t::decimal, 2.0, thickness_step, 16.0, nullptr },
		    { outline_setting, "client", section, "Outline",
		      "A black border round the crosshair this many pixels wide, so it shows on any wall; 0 for none. A "
		      "picture gets it too.",
		      setting_type_t::decimal, 1.0, 0.0, 4.0, nullptr },
		    { resolution_setting, "client", section, "Scale with resolution",
		      "Off: every size here is exact screen pixels. On: every size is in 1080p pixels, scaled with the "
		      "window's height, so it looks the same at any resolution.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { scaling_setting, "client", section, "Scaling",
		      "Smooth draws fractions of a pixel with soft edges and scales pictures smoothly. Point keeps every edge "
		      "on a whole pixel and scales pictures pixel by pixel.",
		      setting_type_t::choice, 0.0, 0.0, 0.0, smooth_choice, scalings, std::size( scalings ) },
		    { colour_setting, "client", section, "Colour",
		      "The crosshair's colour as #RRGGBB, or #RRGGBBAA with its opacity: #00FF0080 is half-seen green. It "
		      "tints a picture; white keeps the picture's own colours.",
		      setting_type_t::text, 0.0, 0.0, 0.0, default_colour },
		    { blue_setting, "client", section, "Blue portal colour",
		      "The blue portal's side of the indicator, as #RRGGBB or #RRGGBBAA.", setting_type_t::text, 0.0, 0.0, 0.0,
		      default_blue },
		    { orange_setting, "client", section, "Orange portal colour",
		      "The orange portal's side of the indicator, as #RRGGBB or #RRGGBBAA.", setting_type_t::text, 0.0, 0.0,
		      0.0, default_orange },
		};

		// the settings before #1415 and #1484, hidden: only folded into the
		// ones above (crosshair_migration.h), then reset. The pictures and the
		// size mode as text, so a value no longer offered still reads; the
		// thickness and the window height in their old ranges.
		const setting_info_t old_settings[]{
		    { old_thickness_setting, "client", section, "Thickness", "Folded into the thickness, in its steps.",
		      setting_type_t::decimal, 2.0, 0.25, 16.0, nullptr },
		    { size_mode_setting, "client", section, "Size mode", "Folded into Scale with resolution.",
		      setting_type_t::text, 0.0, 0.0, 0.0, nullptr },
		    { scale_row, "client", section, "Window height", "Folded into the crosshair size.", setting_type_t::integer,
		      0.0, 0.0, 4320.0, nullptr },
		    { alpha_setting, "client", section, "Opacity", "Folded into the colour.", setting_type_t::integer, 255.0,
		      0.0, 255.0, nullptr },
		    { centre_dot_setting, "client", section, "Centre dot", "Folded into the style.", setting_type_t::toggle,
		      0.0, 0.0, 0.0, nullptr },
		    { hidden_setting, "client", section, "Hide the portal indicator", "Folded into the portal indicator style.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { picture_setting, "client", section, "Crosshair picture", "Folded into the style.", setting_type_t::text,
		      0.0, 0.0, 0.0, shapes_choice },
		    { quickhud_picture_setting, "client", section, "Portal indicator pictures",
		      "Folded into the portal indicator style.", setting_type_t::text, 0.0, 0.0, 0.0, shapes_choice },
		    { settings_version_setting, "client", section, "Crosshair settings version",
		      "How far the old settings are folded in.", setting_type_t::integer, 0.0, 0.0, 1000.0, nullptr },
		};

		const ui_field_t picture_fields[]{
		    { "source", ui_value_t::text, offsetof( Crosshair::picture_row_view_t, m_source ),
		      sizeof( Crosshair::picture_row_view_t::m_source ) },
		    { "colour", ui_value_t::text, offsetof( Crosshair::picture_row_view_t, m_colour ),
		      sizeof( Crosshair::picture_row_view_t::m_colour ) },
		    { "left", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_left ), 0 },
		    { "top", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_top ), 0 },
		    { "width", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_width ), 0 },
		    { "height", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_height ), 0 },
		};

		float decimal_or( const Config& config, const char* name, float fallback ) noexcept {
			const setting_id_t setting = config.find( name );
			return setting == invalid_setting ? fallback : config.decimal( setting );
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

		scaling_t scaling_of( const Config& config ) noexcept {
			return std::strcmp( text_or( config, scaling_setting, smooth_choice ), point_choice ) == 0
			           ? scaling_t::point
			           : scaling_t::smooth;
		}

		bool starts_with( const char* text, const char* prefix ) noexcept {
			return std::strncmp( text, prefix, std::strlen( prefix ) ) == 0;
		}

		double seconds( ) noexcept {
			return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
		}
	}

	crosshair_options_t crosshair_options( const Config& config ) noexcept {
		crosshair_options_t options{ };
		// a picture's style draws the picture; the shapes under it aren't drawn.
		const char* style         = text_or( config, style_setting, "classic" );
		options.m_style           = std::strcmp( style, "t" ) == 0 || std::strcmp( style, "t_dot" ) == 0
		                                ? crosshair_style_t::t_shape
		                            : std::strcmp( style, "dot" ) == 0 ? crosshair_style_t::dot
		                                                               : crosshair_style_t::classic;
		options.m_centre_dot      = std::strcmp( style, "classic_dot" ) == 0 || std::strcmp( style, "t_dot" ) == 0;
		options.m_size            = decimal_or( config, size_setting, options.m_size );
		options.m_gap             = decimal_or( config, gap_setting, options.m_gap );
		options.m_thickness       = decimal_or( config, thickness_setting, options.m_thickness );
		options.m_outline         = decimal_or( config, outline_setting, options.m_outline );
		options.m_colour          = colour_or( config, colour_setting, default_colour );
		options.m_scaling         = scaling_of( config );
		const setting_id_t pixels = config.find( pixels_row );
		options.m_pixels          = pixels == invalid_setting ? 0.0f : static_cast< float >( config.integer( pixels ) );
		return options;
	}

	quickhud_options_t quickhud_options( const Config& config ) noexcept {
		quickhud_options_t options{ };
		const char*        style = text_or( config, quickhud_style_setting, "brackets" );
		options.m_hidden         = std::strcmp( style, hidden_choice ) == 0;
		options.m_style          = std::strcmp( style, "bars" ) == 0      ? quickhud_style_t::bars
		                           : std::strcmp( style, "squares" ) == 0 ? quickhud_style_t::squares
		                                                                  : quickhud_style_t::brackets;
		options.m_blue           = colour_or( config, blue_setting, default_blue );
		options.m_orange         = colour_or( config, orange_setting, default_orange );
		options.m_scaling        = scaling_of( config );
		return options;
	}

	const char* chosen_picture( const Config& config ) noexcept {
		const char* style = text_or( config, style_setting, "" );
		return starts_with( style, picture_prefix ) ? style + std::strlen( picture_prefix ) : "";
	}

	const char* chosen_set( const Config& config ) noexcept {
		const char* style = text_or( config, quickhud_style_setting, "" );
		return starts_with( style, set_prefix ) ? style + std::strlen( set_prefix ) : "";
	}

	bool resolution_mode( const Config& config ) noexcept {
		const setting_id_t setting = config.find( resolution_setting );
		return setting != invalid_setting && config.toggle( setting );
	}

	float resolution_scale( bool resolution, float height ) noexcept {
		return resolution && height > 0.0f ? height / resolution_height : 1.0f;
	}

	float snapped_thickness( double thickness ) noexcept {
		return thickness_step * static_cast< float >( std::max( 1.0, std::round( thickness / thickness_step ) ) );
	}

	Crosshair::~Crosshair( ) {
		remove( );
	}

	setting_id_t Crosshair::add_setting( const setting_info_t& info ) {
		const setting_id_t existing = m_sources.m_config->find( info.m_name );
		return existing != invalid_setting ? existing : m_sources.m_config->add( info );
	}

	// a style's list: its shapes, then the pictures as prefix and name,
	// labelled with what they are, then a null id.
	void Crosshair::fill_choices( picture_choices_t& out, const setting_choice_t* shapes, std::size_t shape_count,
	                              const picture_names_t& names, const char* prefix, const char* kind ) noexcept {
		std::size_t count = 0;
		for( std::size_t index = 0; index < shape_count; ++index )
			out.m_choices[ count++ ] = shapes[ index ];
		for( std::size_t index = 0; index < names.m_count; ++index ) {
			std::snprintf( out.m_ids[ index ].data( ), out.m_ids[ index ].size( ), "%s%s", prefix,
			               names.m_names[ index ].data( ) );
			std::snprintf( out.m_labels[ index ].data( ), out.m_labels[ index ].size( ), "%s (%s)",
			               names.m_names[ index ].data( ), kind );
			out.m_choices[ count++ ] = { out.m_ids[ index ].data( ), out.m_labels[ index ].data( ) };
		}
		while( count < out.m_choices.size( ) )
			out.m_choices[ count++ ] = { nullptr, nullptr };
	}

	void Crosshair::fill_lists( ) noexcept {
		fill_choices( m_style_choices, crosshair_styles, std::size( crosshair_styles ), m_files, picture_prefix,
		              "picture" );
		fill_choices( m_quickhud_choices, quickhud_styles, std::size( quickhud_styles ), m_sets, set_prefix,
		              "pictures" );
	}

	bool Crosshair::install( const crosshair_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_config || !sources.m_draw || !sources.m_portal_gun ||
		    !sources.m_window_height )
			return false;

		m_sources = sources;
		m_folder  = sources.m_user_data && sources.m_user_data[ 0 ]
		                ? std::string( sources.m_user_data ) + "/" + pictures_folder
		                : std::string( );
		fill_lists( );
		if( m_sources.m_ui && !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
			scan( );
		}

		// the styles list the folder's pictures and picture sets after their
		// shapes; without the UI only the shapes.
		const setting_info_t style_info{
		    style_setting,
		    "client",
		    section,
		    "Crosshair style",
		    "Four arms round a gap, with or without a centre dot; the same without the top arm; a dot; or a PNG "
		    "picture from the crosshairs folder (Open folder shows it).",
		    setting_type_t::choice,
		    0.0,
		    0.0,
		    0.0,
		    "classic",
		    m_style_choices.m_choices.data( ),
		    m_style_choices.m_choices.size( ) };
		const setting_info_t quickhud_info{
		    quickhud_style_setting,
		    "client",
		    section,
		    "Portal indicator style",
		    "Brackets like the game's, bars or squares, filled while the portal is placed; a picture set; or Hidden, "
		    "which hides the game's too. Needs Custom portal indicator on.",
		    setting_type_t::choice,
		    0.0,
		    0.0,
		    0.0,
		    "brackets",
		    m_quickhud_choices.m_choices.data( ),
		    m_quickhud_choices.m_choices.size( ) };

		bool        ok   = true;
		std::size_t slot = 0;
		const auto  add  = [ & ]( const setting_info_t& info ) {
            m_settings[ slot ] = add_setting( info );
            ok                 = ok && m_settings[ slot ] != invalid_setting;
            ++slot;
		};
		add( style_info );
		add( quickhud_info );
		for( const setting_info_t& info : option_settings )
			add( info );
		// the size row sizes a crosshair picture; the client adds it first.
		m_settings[ slot ] = sources.m_config->find( pixels_row );
		// the old settings, hidden, folded in once.
		for( setting_info_t info : old_settings ) {
			info.m_store = setting_store_t::state;
			ok           = ok && add_setting( info ) != invalid_setting;
		}
		// a crosshair picture keeps the width it was drawn at.
		const auto picture_width = []( void* context, const char* name ) {
			const auto& folder = static_cast< const Crosshair* >( context )->m_folder;
			image_t     image{ };
			return folder.empty( ) || load_picture( folder + "/" + name + ".png", image ) != picture_error_t::none
			           ? 0
			           : image.m_width;
		};
		if( ok && migrate_settings( *sources.m_config, picture_width, this ) )
			console_print( "[p2sr] custom_crosshair: the crosshair settings were folded into the new set\n" );
		m_listening = sources.m_config->add_listener( &on_setting, this );
		ok          = ok && m_listening && sources.m_events->add_listener< frame_event_t >( &on_frame, this ) &&
		     sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		     sources.m_events->add_listener< level_end_event_t >( &on_level_end, this );
		m_installed = true;
		if( !ok ) {
			remove( );
			return false;
		}

		read_options( );
		install_pictures( );
		load_pictures( true );
		build_preview( );
		return true;
	}

	// the HUD document that draws the pictures, hidden until one shows.
	void Crosshair::install_pictures( ) {
		// the UI queues these until its backend attaches.
		Ui* ui = m_sources.m_ui;
		if( !ui )
			return;

		m_model = ui->create_model( pictures_element );
		if( m_model == invalid_model )
			return;
		if( !ui->bind_list( m_model, "pictures", picture_fields, std::size( picture_fields ), m_rows.data( ),
		                    sizeof( picture_row_view_t ), &m_row_count ) ||
		    !ui->add_hud_element( pictures_element, pictures_document ) ) {
			ui->destroy_model( m_model );
			m_model = invalid_model;
			return;
		}
		// the element has no size of its own: its top-left corner is the
		// screen's centre, and the pictures are placed from there.
		ui->set_hud_element_anchor( pictures_element, 0.0f, 0.0f );
		ui->set_hud_element_position( pictures_element, 0.5f, 0.5f );
		ui->set_hud_element_visible( pictures_element, false );
		m_element       = true;
		m_element_shown = false;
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
		// the document lets go of the pictures before they go.
		if( m_element ) {
			m_row_count = 0;
			m_sources.m_ui->remove_hud_element( pictures_element );
		}
		if( m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );
		drop( m_picture );
		for( auto& side : m_set )
			for( picture_t& picture : side )
				drop( picture );
		flush_retired( );

		m_installed      = false;
		m_listening      = false;
		m_in_map         = false;
		m_shown          = false;
		m_preview        = -1;
		m_element        = false;
		m_element_shown  = false;
		m_model          = invalid_model;
		m_picture_choice = { };
		m_set_choice     = { };
		m_sources        = { };
	}

	void Crosshair::set_enabled( bool crosshair, bool quickhud ) {
		if( crosshair == m_crosshair && quickhud == m_quickhud )
			return;
		m_crosshair = crosshair;
		m_quickhud  = quickhud;
		m_dirty     = true;
		for( quickhud_state_t& state : m_states )
			state = { };
	}

	bool Crosshair::open_folder( ) {
		if( m_folder.empty( ) )
			return false;
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
		const bool shown = os::open_folder( m_folder.c_str( ) );
		if( m_installed && !m_in_map && scan( ) )
			load_pictures( true );
		return shown;
	}

	void Crosshair::read_options( ) {
		m_options          = crosshair_options( *m_sources.m_config );
		m_quickhud_options = quickhud_options( *m_sources.m_config );
		m_resolution       = resolution_mode( *m_sources.m_config );
	}

	bool Crosshair::scan( ) {
		m_last_scan = seconds( );
		if( m_folder.empty( ) || !m_sources.m_ui )
			return false;

		picture_names_t files{ };
		picture_names_t sets{ };
		scan_pictures( m_folder, files, sets );
		if( files == m_files && sets == m_sets )
			return false;

		m_files = files;
		m_sets  = sets;
		fill_lists( );
		return true;
	}

	void Crosshair::load_pictures( bool toast ) {
		// Point scaling draws them nearest pixel: loaded again when it changes.
		const bool nearest  = m_options.m_scaling == scaling_t::point;
		const bool resample = nearest != m_nearest;
		m_nearest           = nearest;

		const char* chosen = chosen_picture( *m_sources.m_config );
		if( m_picture_choice != chosen || ( resample && !m_picture_choice.empty( ) ) ) {
			m_picture_choice = chosen;
			drop( m_picture );
			if( !m_picture_choice.empty( ) && m_element )
				load_one( m_folder + "/" + m_picture_choice + ".png", m_picture_choice.c_str( ), 0, m_picture, toast );
			m_dirty = true;
		}

		const char* set = chosen_set( *m_sources.m_config );
		if( m_set_choice != set || ( resample && !m_set_choice.empty( ) ) ) {
			m_set_choice = set;
			for( auto& side : m_set )
				for( picture_t& picture : side )
					drop( picture );
			if( !m_set_choice.empty( ) && m_element ) {
				// all four, or none: the shapes stay.
				bool loaded = true;
				for( int side = 0; side < 2 && loaded; ++side ) {
					for( int placed = 0; placed < 2 && loaded; ++placed )
						loaded = load_one( m_folder + "/" + m_set_choice + "/" + set_files[ side ][ placed ],
						                   m_set_choice.c_str( ), 1 + side * 2 + placed, m_set[ side ][ placed ],
						                   toast );
				}
				if( !loaded ) {
					for( auto& side : m_set )
						for( picture_t& picture : side )
							drop( picture );
				}
			}
			m_dirty = true;
		}
	}

	bool Crosshair::load_one( const std::string& path, const char* label, int slot, picture_t& out, bool toast ) {
		image_t               image{ };
		const picture_error_t error = load_picture( path, image );
		char                  name[ 32 ]{ };
		std::snprintf( name, sizeof( name ), "crosshair_picture_%u", static_cast< unsigned >( ++m_generation ) );
		if( error == picture_error_t::none &&
		    add_ui_image( name, image.m_width, image.m_height, image.m_pixels.data( ), m_nearest ) &&
		    ui_image_source( name, out.m_source, sizeof( out.m_source ) ) ) {
			std::snprintf( out.m_name, sizeof( out.m_name ), "%s", name );
			out.m_width  = image.m_width;
			out.m_height = image.m_height;
			out.m_pixels = std::move( image.m_pixels );
			console_detail( "[p2sr] custom_crosshair: picture %s (%s) is %dx%d\n", label,
			                slot == 0 ? "crosshair" : "portal indicator", static_cast< int >( out.m_width ),
			                static_cast< int >( out.m_height ) );
			return true;
		}

		remove_ui_image( name );
		out = { };
		char        text[ 192 ]{ };
		const char* what = slot == 0 ? "the crosshair" : "the portal indicator";
		std::snprintf( text, sizeof( text ), "Can't use %s as %s: %s. The shapes are drawn instead.", label, what,
		               error == picture_error_t::none ? "it couldn't be added" : picture_error_text( error ) );
		console_print( "[p2sr] custom_crosshair: %s\n", text );
		if( toast && m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::warning );
		return false;
	}

	// a picture goes once no row shows it (flush_retired).
	void Crosshair::drop( picture_t& picture ) {
		if( picture.m_name[ 0 ] != '\0' ) {
			if( m_retired_count < m_retired.size( ) )
				std::snprintf( m_retired[ m_retired_count++ ].data( ), m_retired[ 0 ].size( ), "%s", picture.m_name );
			else
				remove_ui_image( picture.m_name );
		}
		picture = { };
	}

	void Crosshair::flush_retired( ) {
		for( std::size_t index = 0; index < m_retired_count; ++index )
			remove_ui_image( m_retired[ index ].data( ) );
		m_retired_count = 0;
	}

	void Crosshair::show_rows( std::size_t count ) {
		m_row_count = count;
		if( !m_element )
			return;
		m_sources.m_ui->dirty( m_model, "pictures" );
		const bool shown = count != 0;
		if( shown != m_element_shown ) {
			m_element_shown = shown;
			m_sources.m_ui->set_hud_element_visible( pictures_element, shown );
		}
	}

	void Crosshair::on_setting( void* context, setting_id_t setting ) {
		auto* self = static_cast< Crosshair* >( context );
		for( const setting_id_t option : self->m_settings ) {
			if( option == setting ) {
				const bool hiding     = self->hiding_brackets( );
				const bool hidden     = self->quickhud_hidden( );
				const bool resolution = self->m_resolution;
				self->read_options( );
				if( ( self->hiding_brackets( ) != hiding || self->m_resolution != resolution ) &&
				    self->m_sources.m_stock_changed )
					self->m_sources.m_stock_changed( self->m_sources.m_context );
				// one line when it is hidden or shown; the game tests read it.
				if( self->quickhud_hidden( ) != hidden )
					console_detail( "[p2sr] custom_quickhud: the portal indicator is %s\n",
					                self->quickhud_hidden( ) ? "hidden" : "shown" );
				self->load_pictures( true );
				self->m_dirty = true;
				self->build_preview( );
				return;
			}
		}
	}

	void Crosshair::on_map_loaded( void* context, const map_loaded_event_t& ) {
		static_cast< Crosshair* >( context )->m_in_map = true;
	}

	void Crosshair::on_level_end( void* context, const level_end_event_t& ) {
		static_cast< Crosshair* >( context )->m_in_map = false;
	}

	void Crosshair::on_frame( void* context, const frame_event_t& event ) {
		auto* self = static_cast< Crosshair* >( context );
		// both off, or the crosshair off and the portal indicator hidden:
		// this branch is the whole cost, after one frame that takes the
		// shapes away.
		const bool quickhud = self->quickhud_drawn( );
		if( !self->m_crosshair && !quickhud && !self->m_shown )
			return;

		// a picture put in the folder shows in Settings' lists within a
		// second while Settings is open, from the main menu only.
		if( ( self->m_crosshair || quickhud ) && !self->m_in_map && self->m_sources.m_settings_open &&
		    self->m_sources.m_settings_open( self->m_sources.m_context ) &&
		    seconds( ) - self->m_last_scan >= scan_interval && self->scan( ) ) {
			self->load_pictures( true );
			self->build_preview( );
		}

		// in a map, and where the game would draw its own crosshair:
		// its own check says yes, and the game isn't paused, as in the pause
		// menu, where that check still says yes. In split screen each slot's
		// HUD answers for its own view.
		const game_state_t& state    = *event.m_state;
		const bool          in_level = state.m_map[ 0 ] && !state.m_loading;
		const bool          split    = state.m_splitscreen;
		if( split != self->m_split ) {
			self->m_split           = split;
			self->m_states[ 1 ]     = { };
			self->m_slot_draws[ 1 ] = true;
			self->m_dirty           = true;
		}
		const std::size_t slots      = split ? split_slots : 1;
		bool              game_draws = false;
		for( std::size_t slot = 0; slot < slots; ++slot ) {
			const bool draws = !in_level || ( !state.m_paused &&
			                                  ( !self->m_sources.m_game_draws ||
			                                    self->m_sources.m_game_draws( self->m_sources.m_context,
			                                                                  static_cast< std::int32_t >( slot ) ) ) );
			game_draws       = game_draws || draws;
			if( draws == self->m_slot_draws[ slot ] )
				continue;
			self->m_slot_draws[ slot ] = draws;
			self->m_dirty              = true;
			// one line when a view's answer changes; the game tests read it.
			if( split )
				console_detail( "[p2sr] custom_crosshair: slot %d: the game %s its crosshair\n",
				                static_cast< int >( slot ), draws ? "draws" : "hides" );
		}
		if( game_draws != self->m_game_draws ) {
			self->m_game_draws = game_draws;
			// one line when it changes; the game tests read it.
			console_detail( "[p2sr] custom_crosshair: the game %s its crosshair\n", game_draws ? "draws" : "hides" );
		}
		if( !in_level || !game_draws || ( !self->m_crosshair && !quickhud ) ) {
			if( self->m_shown ) {
				self->m_sources.m_draw->clear( draw_layer_t::crosshair );
				self->show_rows( 0 );
				self->flush_retired( );
				self->m_shown = false;
				self->m_dirty = true;
			}
			return;
		}

		// the sizes as they are, or with Scale with resolution with the window.
		const float scale = resolution_scale(
		    self->m_resolution,
		    self->m_resolution ? self->m_sources.m_window_height( self->m_sources.m_context ) : 0.0f );
		if( scale != self->m_scale ) {
			self->m_scale = scale;
			self->m_dirty = true;
		}
		if( split ) {
			// the views on the screen and their centres, for the pictures;
			// none known: the controlled robot's, at the screen's centre.
			bool         shown[ split_slots ]{ };
			std::int32_t centres[ split_slots ][ 2 ]{ };
			for( std::size_t slot = 0; slot < split_slots; ++slot ) {
				shown[ slot ] = self->m_sources.m_view_centre &&
				                self->m_sources.m_view_centre( self->m_sources.m_context,
				                                               static_cast< std::int32_t >( slot ),
				                                               centres[ slot ][ 0 ], centres[ slot ][ 1 ] );
				if( !shown[ slot ] )
					centres[ slot ][ 0 ] = centres[ slot ][ 1 ] = 0;
			}
			if( !shown[ 0 ] && !shown[ 1 ] )
				shown[ self->m_sources.m_controlled_slot &&
				               self->m_sources.m_controlled_slot( self->m_sources.m_context ) == 1
				           ? 1
				           : 0 ] = true;
			for( std::size_t slot = 0; slot < split_slots; ++slot ) {
				if( shown[ slot ] == self->m_views_shown[ slot ] &&
				    centres[ slot ][ 0 ] == self->m_centres[ slot ][ 0 ] &&
				    centres[ slot ][ 1 ] == self->m_centres[ slot ][ 1 ] )
					continue;
				self->m_views_shown[ slot ]  = shown[ slot ];
				self->m_centres[ slot ][ 0 ] = centres[ slot ][ 0 ];
				self->m_centres[ slot ][ 1 ] = centres[ slot ][ 1 ];
				self->m_dirty                = self->m_dirty || ( self->m_crosshair && self->crosshair_picture( ) ) ||
				                ( quickhud && self->quickhud_pictures( ) );
			}
		}
		if( quickhud ) {
			// each robot's view shows its own gun.
			// hud_quickinfo 0: the game draws no brackets, so no side shows.
			const bool quickinfo = !self->m_sources.m_quickinfo ||
			                       self->m_sources.m_quickinfo( self->m_sources.m_context );
			for( std::size_t slot = 0; slot < slots; ++slot ) {
				quickhud_state_t gun{ };
				if( !quickinfo || !self->m_sources.m_portal_gun( self->m_sources.m_context,
				                                                 static_cast< std::int32_t >( slot ), gun ) )
					gun = { };
				if( gun == self->m_states[ slot ] )
					continue;
				self->m_states[ slot ] = gun;
				self->m_dirty          = true;
				// one line when the portals change; the game tests read it.
				constexpr const char* slot_names[]{ "slot 0: ", "slot 1: " };
				console_detail( "[p2sr] custom_quickhud: %sgun %s, blue %s, orange %s\n",
				                split ? slot_names[ slot ] : "", gun.m_held ? "held" : "not held",
				                !gun.m_can_fire[ 0 ] ? "can't fire"
				                : gun.m_placed[ 0 ]  ? "placed"
				                                     : "not placed",
				                !gun.m_can_fire[ 1 ] ? "can't fire"
				                : gun.m_placed[ 1 ]  ? "placed"
				                                     : "not placed" );
			}
		}
		if( self->m_dirty || !self->m_shown )
			self->build( );
	}

	void Crosshair::build( ) {
		WorldDraw& draw = *m_sources.m_draw;
		draw.clear( draw_layer_t::crosshair );
		std::size_t  count    = 0;
		std::size_t  pictures = 0;
		std::int32_t left     = 0;  // the view's centre from the screen's
		std::int32_t top      = 0;
		const auto   add_row  = [ & ]( const picture_t& picture, const picture_place_t& place, std::uint32_t tint ) {
            if( pictures >= m_rows.size( ) )
                return;
            picture_row_view_t& row = m_rows[ pictures++ ];
            std::snprintf( row.m_source, sizeof( row.m_source ), "%s", picture.m_source );
            std::snprintf( row.m_colour, sizeof( row.m_colour ), "#%02X%02X%02X%02X",
			                  static_cast< unsigned >( ( tint >> 16 ) & 0xFF ),
			                  static_cast< unsigned >( ( tint >> 8 ) & 0xFF ), static_cast< unsigned >( tint & 0xFF ),
			                  static_cast< unsigned >( tint >> 24 ) );
            row.m_left   = left + place.m_left;
            row.m_top    = top + place.m_top;
            row.m_width  = place.m_width;
            row.m_height = place.m_height;
		};
		const auto add_rects = [ & ]( std::uint8_t slot ) {
			for( std::size_t index = 0; index < m_rects.m_count; ++index ) {
				const rect_t& rect = m_rects.m_rects[ index ];
				count += draw.add_screen_rect( draw_layer_t::crosshair, rect.m_x, rect.m_y, rect.m_width, rect.m_height,
				                               rect.m_colour, rect.m_key, slot )
				             ? 1
				             : 0;
			}
		};

		// in split screen a set for each robot's view, kept to it and from
		// its own state; otherwise one, in every view.
		const std::size_t slots = m_split ? split_slots : 1;
		for( std::size_t slot = 0; slot < slots; ++slot ) {
			if( m_split && !m_slot_draws[ slot ] )
				continue;
			const std::uint8_t keep     = m_split ? static_cast< std::uint8_t >( slot ) : WorldDraw::every_slot;
			const bool         pictured = !m_split || m_views_shown[ slot ];
			left                        = m_split ? m_centres[ slot ][ 0 ] : 0;
			top                         = m_split ? m_centres[ slot ][ 1 ] : 0;
			if( m_crosshair ) {
				if( crosshair_picture( ) ) {
					picture_layer_t   layers[ max_picture_layers ];
					const std::size_t layer_count = pictured ? crosshair_picture_layers( m_picture.m_width,
					                                                                     m_picture.m_height, m_options,
					                                                                     m_scale, layers )
					                                         : 0;
					for( std::size_t index = 0; index < layer_count; ++index )
						add_row( m_picture, layers[ index ].m_place, layers[ index ].m_tint );
				} else {
					crosshair_rects( m_options, m_scale, m_rects );
					add_rects( keep );
				}
			}
			if( quickhud_drawn( ) ) {
				const quickhud_state_t& state = m_states[ slot ];
				if( quickhud_pictures( ) ) {
					for( int side = 0; side < 2 && state.m_held && pictured; ++side ) {
						if( !state.m_can_fire[ side ] )
							continue;
						const picture_t& picture = m_set[ side ][ state.m_placed[ side ] ? 1 : 0 ];
						add_row( picture, side_place( side, picture.m_width, picture.m_height, m_scale ), 0xFFFFFFFFu );
					}
				} else {
					quickhud_rects( m_quickhud_options, state, m_scale, m_rects );
					add_rects( keep );
				}
			}
		}
		show_rows( pictures );
		flush_retired( );
		m_shown = true;
		m_dirty = false;
		console_detail( "[p2sr] custom_crosshair: %zu shapes at %.3fx, %zu pictures\n", count, m_scale, pictures );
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
		// a hidden portal indicator: no pictures, and quickhud_rects gives no shapes.
		if( !m_quickhud_options.m_hidden && quickhud_pictures( ) ) {
			for( int side = 0; side < 2; ++side ) {
				const picture_t& picture = m_set[ side ][ example.m_placed[ side ] ? 1 : 0 ];
				draw_picture( picture.m_pixels.data( ), picture.m_width, picture.m_height,
				              side_place( side, picture.m_width, picture.m_height, preview_scale ), preview_side,
				              pixels.data( ) );
			}
		} else {
			quickhud_rects( m_quickhud_options, example, preview_scale, rects );
			rasterize( rects, preview_side, pixels.data( ) );
		}
		if( crosshair_picture( ) ) {
			picture_layer_t   layers[ max_picture_layers ];
			const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
			                                                          preview_scale, layers );
			for( std::size_t index = 0; index < layer_count; ++index )
				draw_picture( m_picture.m_pixels.data( ), m_picture.m_width, m_picture.m_height,
				              layers[ index ].m_place, preview_side, pixels.data( ), layers[ index ].m_tint );
		} else {
			crosshair_rects( m_options, preview_scale, rects );
			rasterize( rects, preview_side, pixels.data( ) );
		}

		const int   next = m_preview == 0 ? 1 : 0;
		const char* name = preview_names[ next ];
		char        source[ 64 ]{ };
		// the name not shown: its old texture goes with it.
		remove_ui_image( name );
		// Point scaling draws it nearest pixel, like the game's own crosshair.
		if( !add_ui_image( name, preview_side, preview_side, pixels.data( ),
		                   m_options.m_scaling == scaling_t::point ) ||
		    !ui_image_source( name, source, sizeof( source ) ) )
			return;
		m_sources.m_set_preview( m_sources.m_context, source );
		m_preview = next;
	}
}
