#include "crosshair.h"

#include "console.h"
#include "shell.h"
#include "ui_images.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <system_error>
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

		// the picture settings' first choice.
		constexpr const char* shapes_label{ "Shapes (no picture)" };

		// how often the folder is listed again while Settings is open.
		constexpr double scan_interval{ 1.0 };

		// the options, in the order the section lists them. The picture
		// settings (their lists are the Crosshair's own) are added by install
		// before the style and before the quickhud style.
		const setting_info_t option_settings[ option_count - 2 ]{
		    { style_setting, "client", section, "Crosshair style", "Four arms round a gap, the same without the top arm, or a dot.", setting_type_t::choice, 0.0, 0.0, 0.0,
		      "classic", crosshair_styles, std::size( crosshair_styles ) },
		    { size_setting, "client", section, "Arm length", "How long each arm of the crosshair is, in pixels.", setting_type_t::integer, 6.0, 0.0, 64.0, nullptr },
		    { gap_setting, "client", section, "Gap", "How far the arms keep from the centre, in pixels.", setting_type_t::integer, 3.0, 0.0, 64.0, nullptr },
		    { thickness_setting, "client", section, "Thickness", "How thick the arms and the dot are, in pixels.", setting_type_t::integer, 2.0, 1.0, 16.0, nullptr },
		    { outline_setting, "client", section, "Outline", "A black border round the crosshair this many pixels wide, so it shows on any wall; 0 for none.",
		      setting_type_t::integer, 1.0, 0.0, 4.0, nullptr },
		    { colour_setting, "client", section, "Colour", "The crosshair's colour as #RRGGBB, for example #00FF00 for green. It tints a picture too; white keeps the picture's own colours.", setting_type_t::text, 0.0, 0.0, 0.0, default_colour },
		    { alpha_setting, "client", section, "Opacity", "How opaque the crosshair is, from 0 (unseen) to 255 (solid).", setting_type_t::integer, 255.0, 0.0, 255.0, nullptr },
		    { centre_dot_setting, "client", section, "Centre dot", "A dot on the centre as well as the arms.", setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { hidden_setting, "client", section, "Hide the portal indicator", "No portal indicator at all: neither the game's brackets nor your own.", setting_type_t::toggle,
		      0.0, 0.0, 0.0, nullptr },
		    { quickhud_style_setting, "client", section, "Portal indicator style",
		      "How the portal indicator shows each portal: brackets like the game's, bars or squares. Filled while the portal is placed.", setting_type_t::choice, 0.0, 0.0,
		      0.0, "brackets", quickhud_styles, std::size( quickhud_styles ) },
		    { blue_setting, "client", section, "Blue portal colour", "The blue portal's side of the indicator, as #RRGGBB.", setting_type_t::text, 0.0, 0.0, 0.0, default_blue },
		    { orange_setting, "client", section, "Orange portal colour", "The orange portal's side of the indicator, as #RRGGBB.", setting_type_t::text, 0.0, 0.0, 0.0,
		      default_orange },
		};

		const ui_field_t picture_fields[]{
		    { "source", ui_value_t::text, offsetof( Crosshair::picture_row_view_t, m_source ), sizeof( Crosshair::picture_row_view_t::m_source ) },
		    { "colour", ui_value_t::text, offsetof( Crosshair::picture_row_view_t, m_colour ), sizeof( Crosshair::picture_row_view_t::m_colour ) },
		    { "left", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_left ), 0 },
		    { "top", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_top ), 0 },
		    { "width", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_width ), 0 },
		    { "height", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_height ), 0 },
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

		double seconds( ) noexcept {
			return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
		}

		// a choice list: the shapes, then the names, then a null id.
		void fill_choices( std::array< setting_choice_t, max_pictures + 2 >& choices, const picture_names_t& names ) noexcept {
			choices[ 0 ] = { shapes_choice, shapes_label };
			for( std::size_t index = 0; index < names.m_count; ++index )
				choices[ index + 1 ] = { names.m_names[ index ].data( ), names.m_names[ index ].data( ) };
			for( std::size_t index = names.m_count + 1; index < choices.size( ); ++index )
				choices[ index ] = { nullptr, nullptr };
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
		const setting_id_t hidden = config.find( hidden_setting );
		options.m_hidden          = hidden != invalid_setting && config.toggle( hidden );
		const char* style         = text_or( config, quickhud_style_setting, "brackets" );
		options.m_style           = std::strcmp( style, "bars" ) == 0      ? quickhud_style_t::bars
		                            : std::strcmp( style, "squares" ) == 0 ? quickhud_style_t::squares
		                                                                   : quickhud_style_t::brackets;
		options.m_blue            = colour_or( config, blue_setting, default_blue );
		options.m_orange          = colour_or( config, orange_setting, default_orange );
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
		m_folder  = sources.m_user_data && sources.m_user_data[ 0 ] ? std::string( sources.m_user_data ) + "/" + pictures_folder : std::string( );
		fill_choices( m_file_choices, m_files );
		fill_choices( m_set_choices, m_sets );
		if( m_sources.m_ui && !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
			scan( );
		}

		// the picture settings list the folder's files and sets; without
		// the UI they offer only the shapes.
		const setting_info_t picture_info{ picture_setting,
		                                   "client",
		                                   section,
		                                   "Crosshair picture",
		                                   "A PNG picture from the crosshairs folder in place of the shapes, drawn at its own size in the colour, opacity and outline below. Open folder shows the folder.",
		                                   setting_type_t::choice,
		                                   0.0,
		                                   0.0,
		                                   0.0,
		                                   shapes_choice,
		                                   m_file_choices.data( ),
		                                   m_file_choices.size( ) };
		const setting_info_t set_info{ quickhud_picture_setting,
		                               "client",
		                               section,
		                               "Portal indicator pictures",
		                               "A folder of four PNG pictures in the crosshairs folder in place of the shapes: blue_placed, blue_empty, orange_placed and orange_empty.",
		                               setting_type_t::choice,
		                               0.0,
		                               0.0,
		                               0.0,
		                               shapes_choice,
		                               m_set_choices.data( ),
		                               m_set_choices.size( ) };

		bool        ok   = true;
		std::size_t slot = 0;
		const auto  add  = [ & ]( const setting_info_t& info ) {
            m_settings[ slot ] = add_setting( info );
            ok                 = ok && m_settings[ slot ] != invalid_setting;
            ++slot;
		};
		add( picture_info );
		for( const setting_info_t& info : option_settings ) {
			if( std::strcmp( info.m_name, quickhud_style_setting ) == 0 )
				add( set_info );
			add( info );
		}
		m_listening = sources.m_config->add_listener( &on_setting, this );
		ok          = ok && m_listening && sources.m_events->add_listener< frame_event_t >( &on_frame, this ) &&
		     sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) && sources.m_events->add_listener< level_end_event_t >( &on_level_end, this );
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
		if( !ui->bind_list( m_model, "pictures", picture_fields, std::size( picture_fields ), m_rows.data( ), sizeof( picture_row_view_t ), &m_row_count ) ||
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
		fill_choices( m_file_choices, m_files );
		fill_choices( m_set_choices, m_sets );
		return true;
	}

	void Crosshair::load_pictures( bool toast ) {
		const char* chosen = text_or( *m_sources.m_config, picture_setting, shapes_choice );
		if( m_picture_choice != chosen ) {
			m_picture_choice = chosen;
			drop( m_picture );
			if( m_picture_choice != shapes_choice && m_element )
				load_one( m_folder + "/" + m_picture_choice + ".png", m_picture_choice.c_str( ), 0, m_picture, toast );
			m_dirty = true;
		}

		const char* set = text_or( *m_sources.m_config, quickhud_picture_setting, shapes_choice );
		if( m_set_choice != set ) {
			m_set_choice = set;
			for( auto& side : m_set )
				for( picture_t& picture : side )
					drop( picture );
			if( m_set_choice != shapes_choice && m_element ) {
				// all four, or none: the shapes stay.
				bool loaded = true;
				for( int side = 0; side < 2 && loaded; ++side ) {
					for( int placed = 0; placed < 2 && loaded; ++placed )
						loaded = load_one( m_folder + "/" + m_set_choice + "/" + set_files[ side ][ placed ], m_set_choice.c_str( ), 1 + side * 2 + placed, m_set[ side ][ placed ], toast );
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
		if( error == picture_error_t::none && add_ui_image( name, image.m_width, image.m_height, image.m_pixels.data( ) ) &&
		    ui_image_source( name, out.m_source, sizeof( out.m_source ) ) ) {
			std::snprintf( out.m_name, sizeof( out.m_name ), "%s", name );
			out.m_width  = image.m_width;
			out.m_height = image.m_height;
			out.m_pixels = std::move( image.m_pixels );
			console_detail( "[p2sr] custom_crosshair: picture %s (%s) is %dx%d\n", label, slot == 0 ? "crosshair" : "portal indicator", static_cast< int >( out.m_width ),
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
				const bool hiding = self->hiding_brackets( );
				const bool hidden = self->m_quickhud_options.m_hidden;
				self->read_options( );
				if( self->hiding_brackets( ) != hiding && self->m_sources.m_brackets_changed )
					self->m_sources.m_brackets_changed( self->m_sources.m_context );
				// one line when it is hidden or shown; the game tests read it.
				if( self->m_quickhud_options.m_hidden != hidden )
					console_detail( "[p2sr] custom_quickhud: the portal indicator is %s\n", self->m_quickhud_options.m_hidden ? "hidden" : "shown" );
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
		// second while Settings is open, from the main menu only (#1012).
		if( ( self->m_crosshair || quickhud ) && !self->m_in_map && self->m_sources.m_settings_open && self->m_sources.m_settings_open( self->m_sources.m_context ) &&
		    seconds( ) - self->m_last_scan >= scan_interval && self->scan( ) ) {
			self->load_pictures( true );
			self->build_preview( );
		}

		// in a map, and where the game would draw its own crosshair (#957):
		// its own check says yes, and the game isn't paused, as in the pause
		// menu, where that check still says yes. In split screen each slot's
		// HUD answers for its own view (#1412).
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
			const bool draws = !in_level || ( !state.m_paused && ( !self->m_sources.m_game_draws ||
			                                                       self->m_sources.m_game_draws( self->m_sources.m_context, static_cast< std::int32_t >( slot ) ) ) );
			game_draws       = game_draws || draws;
			if( draws == self->m_slot_draws[ slot ] )
				continue;
			self->m_slot_draws[ slot ] = draws;
			self->m_dirty              = true;
			// one line when a view's answer changes; the game tests read it.
			if( split )
				console_detail( "[p2sr] custom_crosshair: slot %d: the game %s its crosshair\n", static_cast< int >( slot ), draws ? "draws" : "hides" );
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

		const float scale = self->m_sources.m_scale( self->m_sources.m_context );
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
				                self->m_sources.m_view_centre( self->m_sources.m_context, static_cast< std::int32_t >( slot ), centres[ slot ][ 0 ], centres[ slot ][ 1 ] );
				if( !shown[ slot ] )
					centres[ slot ][ 0 ] = centres[ slot ][ 1 ] = 0;
			}
			if( !shown[ 0 ] && !shown[ 1 ] )
				shown[ self->m_sources.m_controlled_slot && self->m_sources.m_controlled_slot( self->m_sources.m_context ) == 1 ? 1 : 0 ] = true;
			for( std::size_t slot = 0; slot < split_slots; ++slot ) {
				if( shown[ slot ] == self->m_views_shown[ slot ] && centres[ slot ][ 0 ] == self->m_centres[ slot ][ 0 ] && centres[ slot ][ 1 ] == self->m_centres[ slot ][ 1 ] )
					continue;
				self->m_views_shown[ slot ]  = shown[ slot ];
				self->m_centres[ slot ][ 0 ] = centres[ slot ][ 0 ];
				self->m_centres[ slot ][ 1 ] = centres[ slot ][ 1 ];
				self->m_dirty                = self->m_dirty || ( self->m_crosshair && self->crosshair_picture( ) ) || ( quickhud && self->quickhud_pictures( ) );
			}
		}
		if( quickhud ) {
			// each robot's view shows its own gun (#1399).
			// hud_quickinfo 0: the game draws no brackets, so no side shows.
			const bool quickinfo = !self->m_sources.m_quickinfo || self->m_sources.m_quickinfo( self->m_sources.m_context );
			for( std::size_t slot = 0; slot < slots; ++slot ) {
				quickhud_state_t gun{ };
				if( !quickinfo || !self->m_sources.m_portal_gun( self->m_sources.m_context, static_cast< std::int32_t >( slot ), gun ) )
					gun = { };
				if( gun == self->m_states[ slot ] )
					continue;
				self->m_states[ slot ] = gun;
				self->m_dirty          = true;
				// one line when the portals change; the game tests read it.
				constexpr const char* slot_names[]{ "slot 0: ", "slot 1: " };
				console_detail( "[p2sr] custom_quickhud: %sgun %s, blue %s, orange %s\n", split ? slot_names[ slot ] : "", gun.m_held ? "held" : "not held",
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
		std::size_t  count    = 0;
		std::size_t  pictures = 0;
		std::int32_t left     = 0;  // the view's centre from the screen's
		std::int32_t top      = 0;
		const auto   add_row  = [ & ]( const picture_t& picture, const picture_place_t& place, std::uint32_t tint ) {
            if( pictures >= m_rows.size( ) )
                return;
            picture_row_view_t& row = m_rows[ pictures++ ];
            std::snprintf( row.m_source, sizeof( row.m_source ), "%s", picture.m_source );
            std::snprintf( row.m_colour, sizeof( row.m_colour ), "#%02X%02X%02X%02X", static_cast< unsigned >( ( tint >> 16 ) & 0xFF ), static_cast< unsigned >( ( tint >> 8 ) & 0xFF ),
			                  static_cast< unsigned >( tint & 0xFF ), static_cast< unsigned >( tint >> 24 ) );
            row.m_left   = left + place.m_left;
            row.m_top    = top + place.m_top;
            row.m_width  = place.m_width;
            row.m_height = place.m_height;
		};
		const auto add_rects = [ & ]( std::uint8_t slot ) {
			for( std::size_t index = 0; index < m_rects.m_count; ++index ) {
				const rect_t& rect = m_rects.m_rects[ index ];
				count += draw.add_screen_rect( draw_layer_t::crosshair, rect.m_x, rect.m_y, rect.m_width, rect.m_height, rect.m_colour, rect.m_key, slot ) ? 1 : 0;
			}
		};

		// in split screen a set for each robot's view, kept to it and from
		// its own state (#1399, #1412); otherwise one, in every view.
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
					const std::size_t layer_count = pictured ? crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options, m_scale, layers ) : 0;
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
				draw_picture( picture.m_pixels.data( ), picture.m_width, picture.m_height, side_place( side, picture.m_width, picture.m_height, preview_scale ), preview_side,
				              pixels.data( ) );
			}
		} else {
			quickhud_rects( m_quickhud_options, example, preview_scale, rects );
			rasterize( rects, preview_side, pixels.data( ) );
		}
		if( crosshair_picture( ) ) {
			picture_layer_t   layers[ max_picture_layers ];
			const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options, preview_scale, layers );
			for( std::size_t index = 0; index < layer_count; ++index )
				draw_picture( m_picture.m_pixels.data( ), m_picture.m_width, m_picture.m_height, layers[ index ].m_place, preview_side, pixels.data( ), layers[ index ].m_tint );
		} else {
			crosshair_rects( m_options, preview_scale, rects );
			rasterize( rects, preview_side, pixels.data( ) );
		}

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
