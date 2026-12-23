#include "crosshair.h"

#include "callback.h"
#include "find_or_add.h"
#include "console.h"
#include "crosshair_migration.h"
#include "render/ui_images.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <vector>

namespace p2sr::crosshair {
	namespace {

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

		// the settings before the one compact set, hidden: only folded into the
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

		// a picture's style reads as the classic shape, which isn't drawn then.
		crosshair_style_t crosshair_style_of( const char* style ) noexcept {
			if( std::strcmp( style, "t" ) == 0 || std::strcmp( style, "t_dot" ) == 0 )
				return crosshair_style_t::t_shape;

			if( std::strcmp( style, "dot" ) == 0 )
				return crosshair_style_t::dot;

			return crosshair_style_t::classic;
		}

		quickhud_style_t quickhud_style_of( const char* style ) noexcept {
			if( std::strcmp( style, "bars" ) == 0 )
				return quickhud_style_t::bars;

			if( std::strcmp( style, "squares" ) == 0 )
				return quickhud_style_t::squares;

			return quickhud_style_t::brackets;
		}

		// how a portal of the held gun reads in the log.
		const char* portal_text( const quickhud_state_t& gun, int side ) noexcept {
			if( !gun.m_can_fire[ side ] )
				return "can't fire";

			return gun.m_placed[ side ] ? "placed" : "not placed";
		}
	}

	crosshair_options_t crosshair_options( const Config& config ) noexcept {
		crosshair_options_t options{ };

		// the style, and whether it has a dot.
		const char* style    = text_or( config, style_setting, "classic" );
		options.m_style      = crosshair_style_of( style );
		options.m_centre_dot = std::strcmp( style, "classic_dot" ) == 0 || std::strcmp( style, "t_dot" ) == 0;

		// the sizes.
		options.m_size      = decimal_or( config, size_setting, options.m_size );
		options.m_gap       = decimal_or( config, gap_setting, options.m_gap );
		options.m_thickness = decimal_or( config, thickness_setting, options.m_thickness );
		options.m_outline   = decimal_or( config, outline_setting, options.m_outline );

		// how it is drawn.
		options.m_colour  = colour_or( config, colour_setting, default_colour );
		options.m_scaling = scaling_of( config );

		// how wide a picture is.
		const setting_id_t pixels = config.find( pixels_row );
		if( pixels != invalid_setting )
			options.m_pixels = static_cast< float >( config.integer( pixels ) );

		return options;
	}

	quickhud_options_t quickhud_options( const Config& config ) noexcept {
		quickhud_options_t options{ };

		const char* style = text_or( config, quickhud_style_setting, "brackets" );
		options.m_hidden  = std::strcmp( style, hidden_choice ) == 0;
		options.m_style   = quickhud_style_of( style );

		options.m_blue    = colour_or( config, blue_setting, default_blue );
		options.m_orange  = colour_or( config, orange_setting, default_orange );
		options.m_scaling = scaling_of( config );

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

	bool Crosshair::install( const crosshair_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_config || !sources.m_draw )
			return false;

		if( !sources.m_portal_gun || !sources.m_window_height )
			return false;

		m_sources = sources;

		// the pictures folder, listed into the styles; without the UI only the shapes.
		const bool user_data = sources.m_user_data && sources.m_user_data[ 0 ];
		m_folder             = user_data ? std::string( sources.m_user_data ) + "/" + pictures_folder : std::string( );
		fill_lists( );

		if( m_sources.m_ui && !m_folder.empty( ) ) {
			make_folder( );
			scan( );
		}

		// the settings, with the old ones folded in once.
		const bool settings_added = add_settings( );
		if( settings_added &&
		    migrate_settings( *sources.m_config, member_callback< &Crosshair::picture_width >, this ) )
			console_print( "[p2sr] custom_crosshair: the crosshair settings were folded into the new set\n" );

		// hear of changes, frames and maps.
		Events& events = *sources.m_events;
		m_listening    = sources.m_config->add_listener( member_callback< &Crosshair::on_setting >, this );

		const bool ready =
		    settings_added && m_listening &&
		    events.add_listener< frame_event_t >( member_callback< &Crosshair::on_frame >, this ) &&
		    events.add_listener< map_loaded_event_t >( member_callback< &Crosshair::on_map_loaded >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &Crosshair::on_level_end >, this );
		m_installed = true;

		if( !ready ) {
			remove( );
			return false;
		}

		// show what is chosen.
		read_options( );
		install_pictures( );
		load_pictures( true );
		build_preview( );

		return true;
	}

	// false when one was refused.
	bool Crosshair::add_settings( ) {
		Config& config = *m_sources.m_config;

		// the styles list the folder's pictures and picture sets after their shapes.
		setting_info_t style{ };
		style.m_name    = style_setting;
		style.m_owner   = "client";
		style.m_section = section;
		style.m_label   = "Crosshair style";
		style.m_description =
		    "Four arms round a gap, with or without a centre dot; the same without the top arm; a dot; or a PNG "
		    "picture from the crosshairs folder (Open folder shows it).";
		style.m_type         = setting_type_t::choice;
		style.m_default_text = "classic";
		style.m_choices      = m_style_choices.m_choices.data( );
		style.m_choice_count = m_style_choices.m_choices.size( );

		setting_info_t quickhud{ };
		quickhud.m_name    = quickhud_style_setting;
		quickhud.m_owner   = "client";
		quickhud.m_section = section;
		quickhud.m_label   = "Portal indicator style";
		quickhud.m_description =
		    "Brackets like the game's, bars or squares, filled while the portal is placed; a picture set; or Hidden, "
		    "which hides the game's too. Needs Custom portal indicator on.";
		quickhud.m_type         = setting_type_t::choice;
		quickhud.m_default_text = "brackets";
		quickhud.m_choices      = m_quickhud_choices.m_choices.data( );
		quickhud.m_choice_count = m_quickhud_choices.m_choices.size( );

		// the options, in the order they are shown.
		std::size_t slot     = 0;
		m_settings[ slot++ ] = find_or_add( config, style );
		m_settings[ slot++ ] = find_or_add( config, quickhud );

		for( const setting_info_t& info : option_settings )
			m_settings[ slot++ ] = find_or_add( config, info );

		const auto options_end = m_settings.begin( ) + option_count;
		bool       added       = std::find( m_settings.begin( ), options_end, invalid_setting ) == options_end;

		// the size row sizes a crosshair picture; the client adds it first.
		m_settings[ slot ] = config.find( pixels_row );

		// the old settings, hidden.
		for( setting_info_t info : old_settings ) {
			info.m_store = setting_store_t::state;
			added        = added && find_or_add( config, info ) != invalid_setting;
		}

		return added;
	}

	// 0 for a picture that can't be read.
	std::int32_t Crosshair::picture_width( const char* name ) const {
		if( m_folder.empty( ) )
			return 0;

		image_t image{ };
		if( load_picture( m_folder + "/" + name + ".png", image ) != picture_error_t::none )
			return 0;

		return image.m_width;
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

		// the document draws a list of pictures.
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
			m_sources.m_config->remove_listener( member_callback< &Crosshair::on_setting >, this );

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
		drop_set( );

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

		// the portal guns are read afresh.
		for( quickhud_state_t& state : m_states )
			state = { };
	}

	void Crosshair::read_options( ) {
		m_options          = crosshair_options( *m_sources.m_config );
		m_quickhud_options = quickhud_options( *m_sources.m_config );
		m_resolution       = resolution_mode( *m_sources.m_config );
	}

	// the HUD document draws the first count rows; with none it is hidden.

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

	void Crosshair::on_setting( setting_id_t setting ) {
		// is it one of the crosshair's?
		if( std::find( m_settings.begin( ), m_settings.end( ), setting ) == m_settings.end( ) )
			return;

		const bool was_hiding_brackets = hiding_brackets( );
		const bool was_hidden          = quickhud_hidden( );
		const bool was_resolution      = m_resolution;
		read_options( );

		// the stock crosshair follows some of them.
		const bool stock_changed = hiding_brackets( ) != was_hiding_brackets || m_resolution != was_resolution;
		if( stock_changed && m_sources.m_stock_changed )
			m_sources.m_stock_changed( m_sources.m_context );

		// one line when it is hidden or shown; the game tests read it.
		if( quickhud_hidden( ) != was_hidden )
			console_detail( "[p2sr] custom_quickhud: the portal indicator is %s\n",
			                quickhud_hidden( ) ? "hidden" : "shown" );

		// show the change.
		load_pictures( true );
		m_dirty = true;
		build_preview( );
	}

	void Crosshair::on_map_loaded( const map_loaded_event_t& ) {
		m_in_map = true;
	}

	void Crosshair::on_level_end( const level_end_event_t& ) {
		m_in_map = false;
	}

	void Crosshair::on_frame( const frame_event_t& event ) {
		follow( *event.m_state );
	}

	void Crosshair::follow( const game_state_t& state ) {
		// nothing to draw: this branch is the whole cost, after one frame that
		// takes the shapes away.
		const bool quickhud = quickhud_drawn( );
		const bool drawing  = m_crosshair || quickhud;
		if( !drawing && !m_shown )
			return;

		// a picture put in the folder shows in Settings' lists.
		if( drawing )
			rescan( );

		// split screen starts or ends: the second robot starts over.
		const bool in_level = state.m_map[ 0 ] && !state.m_loading;

		if( state.m_splitscreen != m_split ) {
			m_split           = state.m_splitscreen;
			m_states[ 1 ]     = { };
			m_slot_draws[ 1 ] = true;
			m_dirty           = true;
		}

		// only where the game would draw its own.
		follow_game_draws( in_level, state.m_paused );

		if( !in_level || !m_game_draws || !drawing ) {
			if( m_shown )
				hide( );

			return;
		}

		// the sizes as they are, or with Scale with resolution with the window.
		const float height = m_resolution ? m_sources.m_window_height( m_sources.m_context ) : 0.0f;
		const float scale  = resolution_scale( m_resolution, height );
		if( scale != m_scale ) {
			m_scale = scale;
			m_dirty = true;
		}

		// what the shapes depend on besides the options.
		if( m_split )
			follow_views( );

		if( quickhud )
			follow_guns( );

		if( m_dirty || !m_shown )
			build( );
	}

	// whether the game would draw its own crosshair in a slot's view: its own check
	// says yes and the game isn't paused, since that check still says yes in the
	// pause menu. outside a level nothing has said no yet.
	bool Crosshair::game_draws( std::size_t slot, bool in_level, bool paused ) const {
		if( !in_level )
			return true;

		if( paused )
			return false;

		return !m_sources.m_game_draws ||
		       m_sources.m_game_draws( m_sources.m_context, static_cast< std::int32_t >( slot ) );
	}

	// in split screen each slot's HUD answers for its own view.
	void Crosshair::follow_game_draws( bool in_level, bool paused ) {
		bool any_draws = false;

		for( std::size_t slot = 0; slot < slot_count( ); ++slot ) {
			const bool draws = game_draws( slot, in_level, paused );
			any_draws        = any_draws || draws;

			if( draws == m_slot_draws[ slot ] )
				continue;

			m_slot_draws[ slot ] = draws;
			m_dirty              = true;

			// one line when a view's answer changes; the game tests read it.
			if( m_split )
				console_detail( "[p2sr] custom_crosshair: slot %d: the game %s its crosshair\n",
				                static_cast< int >( slot ), draws ? "draws" : "hides" );
		}

		// one line when it changes; the game tests read it.
		if( any_draws != m_game_draws ) {
			m_game_draws = any_draws;
			console_detail( "[p2sr] custom_crosshair: the game %s its crosshair\n", any_draws ? "draws" : "hides" );
		}
	}

	void Crosshair::hide( ) {
		m_sources.m_draw->clear( draw_layer_t::crosshair );
		show_rows( 0 );
		flush_retired( );
		m_shown = false;
		m_dirty = true;
	}

	// the split-screen views and their centres. only the pictures need them: a view
	// keeps its shapes centred itself.
	void Crosshair::follow_views( ) {
		bool         shown[ split_slots ]{ };
		std::int32_t centres[ split_slots ][ 2 ]{ };

		// which views are on the screen, and where?
		for( std::size_t slot = 0; slot < split_slots; ++slot ) {
			std::int32_t( &centre )[ 2 ] = centres[ slot ];
			shown[ slot ]                = m_sources.m_view_centre &&
			                m_sources.m_view_centre( m_sources.m_context, static_cast< std::int32_t >( slot ),
			                                         centre[ 0 ], centre[ 1 ] );

			if( !shown[ slot ] )
				centre[ 0 ] = centre[ 1 ] = 0;
		}

		// none known: the controlled robot's, at the screen's centre.
		if( !shown[ 0 ] && !shown[ 1 ] ) {
			const bool second = m_sources.m_controlled_slot && m_sources.m_controlled_slot( m_sources.m_context ) == 1;
			shown[ second ? 1 : 0 ] = true;
		}

		const bool pictures = ( m_crosshair && crosshair_picture( ) ) || ( quickhud_drawn( ) && quickhud_pictures( ) );

		// did one move, appear or go?
		for( std::size_t slot = 0; slot < split_slots; ++slot ) {
			const bool moved = centres[ slot ][ 0 ] != m_centres[ slot ][ 0 ] ||
			                   centres[ slot ][ 1 ] != m_centres[ slot ][ 1 ];
			if( !moved && shown[ slot ] == m_views_shown[ slot ] )
				continue;

			m_views_shown[ slot ]  = shown[ slot ];
			m_centres[ slot ][ 0 ] = centres[ slot ][ 0 ];
			m_centres[ slot ][ 1 ] = centres[ slot ][ 1 ];
			m_dirty                = m_dirty || pictures;
		}
	}

	// each robot's view shows its own gun.
	void Crosshair::follow_guns( ) {
		// hud_quickinfo 0: the game draws no brackets, so no side shows.
		const bool quickinfo = !m_sources.m_quickinfo || m_sources.m_quickinfo( m_sources.m_context );

		// what each robot holds, and which portals are placed.
		for( std::size_t slot = 0; slot < slot_count( ); ++slot ) {
			quickhud_state_t gun{ };
			if( !quickinfo || !m_sources.m_portal_gun( m_sources.m_context, static_cast< std::int32_t >( slot ), gun ) )
				gun = { };

			if( gun == m_states[ slot ] )
				continue;

			m_states[ slot ] = gun;
			m_dirty          = true;

			// one line when the portals change; the game tests read it.
			constexpr const char* slot_names[]{ "slot 0: ", "slot 1: " };
			console_detail( "[p2sr] custom_quickhud: %sgun %s, blue %s, orange %s\n", m_split ? slot_names[ slot ] : "",
			                gun.m_held ? "held" : "not held", portal_text( gun, 0 ), portal_text( gun, 1 ) );
		}
	}

	// everything drawn again: in split screen a set for each robot's view, kept to
	// it and from its own state; otherwise one, in every view.
	void Crosshair::build( ) {
		m_sources.m_draw->clear( draw_layer_t::crosshair );
		built_t built{ };

		for( std::size_t slot = 0; slot < slot_count( ); ++slot ) {
			if( m_split && !m_slot_draws[ slot ] )
				continue;

			if( m_crosshair )
				build_crosshair( slot, built );

			if( quickhud_drawn( ) )
				build_quickhud( slot, built );
		}

		// show the pictures; the ones no row shows any more can go.
		show_rows( built.m_pictures );
		flush_retired( );

		m_shown = true;
		m_dirty = false;
		console_detail( "[p2sr] custom_crosshair: %zu shapes at %.3fx, %zu pictures\n", built.m_shapes, m_scale,
		                built.m_pictures );
	}

	void Crosshair::build_crosshair( std::size_t slot, built_t& built ) {
		// the shapes, without a picture.
		if( !crosshair_picture( ) ) {
			crosshair_rects( m_options, m_scale, m_rects );
			add_rects( slot, built );
			return;
		}

		// is its view on the screen?
		if( m_split && !m_views_shown[ slot ] )
			return;

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          m_scale, layers );

		for( std::size_t index = 0; index < layer_count; ++index )
			add_picture( slot, m_picture, layers[ index ], built );
	}

	void Crosshair::build_quickhud( std::size_t slot, built_t& built ) {
		const quickhud_state_t& state = m_states[ slot ];

		// the shapes, without a picture set.
		if( !quickhud_pictures( ) ) {
			quickhud_rects( m_quickhud_options, state, m_scale, m_rects );
			add_rects( slot, built );
			return;
		}

		// is there a gun, and is its view on the screen?
		if( !state.m_held || ( m_split && !m_views_shown[ slot ] ) )
			return;

		// a picture for each portal it can fire, in its own colours.
		for( int side = 0; side < 2; ++side ) {
			if( !state.m_can_fire[ side ] )
				continue;

			const picture_t&      picture = m_set[ side ][ state.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, m_scale );
			add_picture( slot, picture, { place, 0xFFFFFFFFu }, built );
		}
	}

	// m_rects into the layer, for one view in split screen.
	void Crosshair::add_rects( std::size_t slot, built_t& built ) {
		const std::uint8_t view = m_split ? static_cast< std::uint8_t >( slot ) : WorldDraw::every_slot;

		for( std::size_t index = 0; index < m_rects.m_count; ++index ) {
			const rect_t& rect = m_rects.m_rects[ index ];
			if( m_sources.m_draw->add_screen_rect( draw_layer_t::crosshair,
			                                       { rect.m_x, rect.m_y, rect.m_width, rect.m_height }, rect.m_colour,
			                                       rect.m_key, view ) )
				++built.m_shapes;
		}
	}

	// the next row of the HUD document.
	void Crosshair::add_picture( std::size_t slot, const picture_t& picture, const picture_layer_t& layer,
	                             built_t& built ) {
		if( built.m_pictures >= m_rows.size( ) )
			return;

		picture_row_view_t& row = m_rows[ built.m_pictures++ ];
		std::snprintf( row.m_source, sizeof( row.m_source ), "%s", picture.m_source );

		// 0xAARRGGBB as #RRGGBBAA.
		const std::uint32_t tint = layer.m_tint;
		std::snprintf( row.m_colour, sizeof( row.m_colour ), "#%06X%02X", static_cast< unsigned >( tint & 0xFFFFFF ),
		               static_cast< unsigned >( tint >> 24 ) );

		// placed from its view's centre.
		row.m_left   = layer.m_place.m_left + ( m_split ? m_centres[ slot ][ 0 ] : 0 );
		row.m_top    = layer.m_place.m_top + ( m_split ? m_centres[ slot ][ 1 ] : 0 );
		row.m_width  = layer.m_place.m_width;
		row.m_height = layer.m_place.m_height;
	}

	// the crosshair and an example quickhud, as they look with the options now;
	// built on a change, never per frame.
	void Crosshair::build_preview( ) {
		if( !m_sources.m_set_preview )
			return;

		std::vector< std::uint8_t > pixels( static_cast< std::size_t >( preview_side ) * preview_side * 4, 0 );
		preview_quickhud( pixels.data( ) );
		preview_crosshair( pixels.data( ) );

		// the name not shown: its old texture goes with it.
		const int   next = m_preview == 0 ? 1 : 0;
		const char* name = preview_names[ next ];
		remove_ui_image( name );

		// Point scaling draws it nearest pixel, like the game's own crosshair.
		const bool nearest = m_options.m_scaling == scaling_t::point;
		if( !add_ui_image( name, preview_side, preview_side, pixels.data( ), nearest ) )
			return;

		char source[ 64 ]{ };
		if( !ui_image_source( name, source, sizeof( source ) ) )
			return;

		m_sources.m_set_preview( m_sources.m_context, source );
		m_preview = next;
	}

	void Crosshair::preview_quickhud( std::uint8_t* pixels ) const {
		// blue placed, orange not.
		quickhud_state_t example{ };
		example.m_held          = true;
		example.m_can_fire[ 0 ] = true;
		example.m_can_fire[ 1 ] = true;
		example.m_placed[ 0 ]   = true;

		// a hidden portal indicator: no pictures, and quickhud_rects gives no shapes.
		if( m_quickhud_options.m_hidden || !quickhud_pictures( ) ) {
			rect_list_t rects{ };
			quickhud_rects( m_quickhud_options, example, preview_scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		for( int side = 0; side < 2; ++side ) {
			const picture_t&      picture = m_set[ side ][ example.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, preview_scale );
			draw_picture( picture.m_pixels.data( ), picture.m_width, picture.m_height, place, preview_side, pixels );
		}
	}

	void Crosshair::preview_crosshair( std::uint8_t* pixels ) const {
		if( !crosshair_picture( ) ) {
			rect_list_t rects{ };
			crosshair_rects( m_options, preview_scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          preview_scale, layers );

		for( std::size_t index = 0; index < layer_count; ++index )
			draw_picture( m_picture.m_pixels.data( ), m_picture.m_width, m_picture.m_height, layers[ index ].m_place,
			              preview_side, pixels, layers[ index ].m_tint );
	}
}
