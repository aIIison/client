#include "crosshair.h"

#include "clock.h"
#include "console.h"
#include "shell.h"
#include "render/ui_images.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <system_error>

// the custom crosshair's pictures folder: its lists in the settings, and loading the chosen pictures.
namespace p2sr::crosshair {
	namespace {
		// what each style lists before the pictures: the game's own look, then the shapes.
		constexpr setting_choice_t crosshair_styles[]{
		    { stock_choice, "Portal 2" },
		    { "classic", "Classic" },
		    { "classic_dot", "Classic with a centre dot" },
		    { "t", "T" },
		    { "t_dot", "T with a centre dot" },
		    { "dot", "Dot" },
		};

		constexpr setting_choice_t quickhud_styles[]{
		    { stock_choice, "Portal 2" },
		    { "brackets", "Brackets" },
		    { "bars", "Bars" },
		    { "squares", "Squares" },
		    { hidden_choice, "Hidden" },  // last: listed only until the old settings, which may have it, are folded in
		};

		// how often the folder is listed again while Settings is open.
		constexpr double scan_interval{ 1.0 };
	}

	// -- the folder --

	void Crosshair::make_folder( ) const {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
	}

	bool Crosshair::open_folder( ) {
		if( m_folder.empty( ) )
			return false;

		make_folder( );
		const bool shown = os::open_folder( m_folder.c_str( ) );

		// list it again, unless a map is loaded.
		if( m_installed && !m_in_map && scan( ) )
			load_pictures( true );

		return shown;
	}

	// lists the folder again once a second while Settings is open, from the
	// main menu only.
	void Crosshair::rescan( ) {
		if( m_in_map || !m_sources.m_settings_open || !m_sources.m_settings_open( m_sources.m_context ) )
			return;

		if( steady_seconds( ) - m_last_scan < scan_interval || !scan( ) )
			return;

		load_pictures( true );
		build_preview( );
	}

	bool Crosshair::scan( ) {
		m_last_scan = steady_seconds( );

		// without the UI no picture can be drawn.
		if( m_folder.empty( ) || !m_sources.m_ui )
			return false;

		picture_names_t files{ };
		picture_names_t sets{ };
		scan_pictures( m_folder, files, sets );

		// is anything new?
		if( files == m_files && sets == m_sets )
			return false;

		m_files = files;
		m_sets  = sets;
		fill_lists( );

		return true;
	}

	void Crosshair::fill_lists( ) noexcept {
		fill_choices( m_style_choices, crosshair_styles, std::size( crosshair_styles ), m_files, picture_prefix,
		              "picture" );

		const std::size_t quickhud_count = std::size( quickhud_styles ) - ( m_folded ? 1 : 0 );
		fill_choices( m_quickhud_choices, quickhud_styles, quickhud_count, m_sets, set_prefix,
		              "pictures" );
	}

	void Crosshair::fill_choices( picture_choices_t& out, const setting_choice_t* shapes, std::size_t shape_count,
	                              const picture_names_t& names, const char* prefix, const char* kind ) noexcept {
		std::size_t count = 0;

		for( std::size_t index = 0; index < shape_count; ++index )
			out.m_choices[ count++ ] = shapes[ index ];

		// the pictures, as prefix and name, labelled with what they are.
		for( std::size_t index = 0; index < names.m_count; ++index ) {
			const char* name  = names.m_names[ index ].data( );
			auto&       id    = out.m_ids[ index ];
			auto&       label = out.m_labels[ index ];
			std::snprintf( id.data( ), id.size( ), "%s%s", prefix, name );
			std::snprintf( label.data( ), label.size( ), "%s (%s)", name, kind );

			out.m_choices[ count++ ] = { id.data( ), label.data( ) };
		}

		// a null id ends the list.
		while( count < out.m_choices.size( ) )
			out.m_choices[ count++ ] = { nullptr, nullptr };
	}

	// -- the chosen pictures --

	void Crosshair::load_pictures( bool toast ) {
		// Point scaling draws them nearest pixel: loaded again when it changes.
		const bool nearest  = m_options.m_scaling == scaling_t::point;
		const bool resample = nearest != m_nearest;
		m_nearest           = nearest;

		const bool crosshair_loaded = load_crosshair_picture( resample, toast );
		const bool set_loaded       = load_picture_set( resample, toast );

		if( crosshair_loaded && m_sources.m_pictures_loaded )
			m_sources.m_pictures_loaded( m_sources.m_context, style_setting );

		if( set_loaded && m_sources.m_pictures_loaded )
			m_sources.m_pictures_loaded( m_sources.m_context, quickhud_style_setting );
	}

	void Crosshair::picture_files( const char* setting, std::vector< picture_file_t >& files ) const {
		if( std::strcmp( setting, style_setting ) == 0 && !m_picture_choice.empty( ) )
			files.push_back( { m_picture_file, m_picture.m_digest } );

		if( std::strcmp( setting, quickhud_style_setting ) != 0 || m_set_choice.empty( ) )
			return;

		for( int side = 0; side < 2; ++side ) {
			for( int placed = 0; placed < 2; ++placed )
				files.push_back( { m_set_choice + "/" + set_files[ side ][ placed ], m_set[ side ][ placed ].m_digest } );
		}
	}

	// false when the one loaded stays.
	bool Crosshair::load_crosshair_picture( bool resample, bool toast ) {
		const char* chosen = chosen_picture( *m_sources.m_config );
		if( m_picture_choice == chosen && ( !resample || m_picture_choice.empty( ) ) )
			return false;

		m_picture_choice = chosen;
		m_dirty          = true;
		drop( m_picture );

		if( m_picture_choice.empty( ) )
			return true;

		m_picture_file = picture_file( m_folder, m_picture_choice );
		if( m_element )
			load_one( m_folder + "/" + m_picture_file, chosen, "crosshair", m_picture, toast );

		return true;
	}

	bool Crosshair::load_picture_set( bool resample, bool toast ) {
		const char* chosen = chosen_set( *m_sources.m_config );
		if( m_set_choice == chosen && ( !resample || m_set_choice.empty( ) ) )
			return false;

		m_set_choice = chosen;
		m_dirty      = true;
		drop_set( );

		if( !m_set_choice.empty( ) && m_element )
			load_set_files( toast );

		return true;
	}

	// all four, or none: the shapes stay.
	void Crosshair::load_set_files( bool toast ) {
		for( int side = 0; side < 2; ++side ) {
			for( int placed = 0; placed < 2; ++placed ) {
				const std::string path = m_folder + "/" + m_set_choice + "/" + set_files[ side ][ placed ];
				if( load_one( path, m_set_choice.c_str( ), "portal indicator", m_set[ side ][ placed ], toast ) )
					continue;

				drop_set( );
				return;
			}
		}
	}

	bool Crosshair::load_one( const std::string& path, const char* label, const char* kind, picture_t& out,
	                          bool toast ) {
		image_t               image{ };
		const picture_error_t error = load_picture( path, image, &out.m_digest );

		// a new name each time: the renderer keeps a texture per source.
		char name[ 32 ]{ };
		std::snprintf( name, sizeof( name ), "crosshair_picture_%u", static_cast< unsigned >( ++m_generation ) );

		const bool added = error == picture_error_t::none &&
		                   add_ui_image( name, image.m_width, image.m_height, image.m_pixels.data( ), m_nearest ) &&
		                   ui_image_source( name, out.m_source, sizeof( out.m_source ) );
		if( !added ) {
			remove_ui_image( name );
			out = { };
			report_unusable( label, kind, error, toast );

			return false;
		}

		// keep its pixels too, for the preview.
		std::snprintf( out.m_name, sizeof( out.m_name ), "%s", name );
		out.m_width  = image.m_width;
		out.m_height = image.m_height;
		out.m_pixels = std::move( image.m_pixels );
		console_detail( "[p2sr] crosshair: picture %s (%s) is %dx%d\n", label, kind,
		                static_cast< int >( out.m_width ), static_cast< int >( out.m_height ) );

		return true;
	}

	void Crosshair::report_unusable( const char* label, const char* kind, picture_error_t error, bool toast ) {
		const char* why = error == picture_error_t::none ? "it couldn't be added" : picture_error_text( error );

		char text[ 192 ]{ };
		std::snprintf( text, sizeof( text ), "Can't use %s as the %s: %s. The shapes are drawn instead.", label, kind,
		               why );
		console_print( "[p2sr] crosshair: %s\n", text );

		if( toast && m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::warning );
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

	void Crosshair::drop_set( ) {
		for( auto& side : m_set ) {
			for( picture_t& picture : side )
				drop( picture );
		}
	}

	void Crosshair::flush_retired( ) {
		for( std::size_t index = 0; index < m_retired_count; ++index )
			remove_ui_image( m_retired[ index ].data( ) );

		m_retired_count = 0;
	}
}
