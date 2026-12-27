#include "painter_linux.h"

#include "library_functions_linux.h"
#include "picture_size_linux.h"

#include <dlfcn.h>

#include <algorithm>
#include <cstring>

namespace p2sr::splash {
	namespace {
		using os::find_function;

		constexpr int see_through_depth{ 32 };

		// GLX's names: 8 bits for each colour and for what one sees through, and two pictures that take turns.
		constexpr int visual_wishes[]{ 0x8010, 1, 0x8011, 1, 5, 1, 8, 8, 9, 8, 10, 8, 11, 8, 0 };
		constexpr int rgba_type{ 0x8014 };

		// OpenGL's names.
		constexpr unsigned int texture_2d{ 0x0de1 };
		constexpr unsigned int first_unit{ 0x84c0 };
		constexpr unsigned int smallest_filter{ 0x2801 };
		constexpr unsigned int largest_filter{ 0x2800 };
		constexpr unsigned int wrap_across{ 0x2802 };
		constexpr unsigned int wrap_down{ 0x2803 };
		constexpr int          linear{ 0x2601 };
		constexpr int          clamp_to_edge{ 0x812f };
		constexpr int          grey_8{ 0x8040 };
		constexpr unsigned int grey{ 0x1909 };
		constexpr unsigned int unsigned_byte{ 0x1401 };
		constexpr unsigned int row_length{ 0x0cf2 };
		constexpr unsigned int row_alignment{ 0x0cf5 };
		constexpr unsigned int vertex_shader{ 0x8b31 };
		constexpr unsigned int pixel_shader{ 0x8b30 };
		constexpr unsigned int link_status{ 0x8b82 };

		constexpr const char* vertex_text = R"(#version 120
void main( ) {
	gl_Position = gl_Vertex;
}
)";

		// what splash.hlsl does. the picture is scaled here, though, and OpenGL counts the window's rows from below.
		constexpr const char* pixel_text = R"(#version 120
uniform sampler2D luma;
uniform sampler2D chroma_u;
uniform sampler2D chroma_v;

uniform float height;     // the window's
uniform vec2  corner;     // the picture's, in the window
uniform float scale;      // the picture's
uniform float shown;      // 0 to 1: the whole film fades in and out
uniform float with_hole;  // 1 where the film can have a hole

const vec2 picture_size = vec2( 1920.0, 1080.0 );
const vec2 stored_size  = vec2( 1920.0, 1620.0 );

void main( ) {
	vec2 position = vec2( gl_FragCoord.x, height - gl_FragCoord.y );
	vec2 pixel    = clamp( ( position - corner ) / scale, vec2( 0.5 ), picture_size - 0.5 );

	// BT.709 in the range a film uses, to RGB.
	float y      = ( texture2D( luma, pixel / stored_size ).r * 255.0 - 16.0 ) / 219.0;
	vec2  at     = vec2( pixel.x, min( pixel.y, picture_size.y - 1.0 ) ) / stored_size;
	float u      = ( texture2D( chroma_u, at ).r * 255.0 - 128.0 ) / 224.0;
	float v      = ( texture2D( chroma_v, at ).r * 255.0 - 128.0 ) / 224.0;
	vec3  colour = y + vec3( 1.5748 * v, -0.1873 * u - 0.4681 * v, 1.8556 * u );

	// eight bits show steps in a dark even place: a little noise hides them.
	float noise = fract( 52.9829189 * fract( dot( position, vec2( 0.06711056, 0.00583715 ) ) ) );
	colour      = clamp( colour + ( noise - 0.5 ) / 255.0, 0.0, 1.0 );

	// where one sees through. its first and last steps are noise of the encoder.
	vec2  hole_pixel = clamp( pixel / 2.0, vec2( 0.5 ), vec2( 959.5, 539.5 ) ) + vec2( 0.0, picture_size.y );
	float stored     = ( texture2D( luma, hole_pixel / stored_size ).r * 255.0 - 16.0 ) / 219.0;
	float hole       = with_hole * clamp( stored * 1.03 - 0.015, 0.0, 1.0 );

	// what is behind the window shows as much as the hole is open, and the film's light goes on top of it.
	gl_FragColor = vec4( colour, 1.0 - hole ) * shown;
}
)";
	}

	Painter::Painter( const Display& display ) : m_display( display ) {
	}

	Painter::~Painter( ) {
		if( !m_context )
			return;

		m_glx.m_use_context( m_display.handle( ), 0, nullptr );
		m_glx.m_free_context( m_display.handle( ), m_context );
	}

	const x_visual_t* Painter::choose_visual( ) {
		if( !load_glx( ) )
			return nullptr;

		int          count{ };
		void** const configs = m_glx.m_choose( m_display.handle( ), m_display.screen( ), visual_wishes, &count );

		// most of them can't be seen through, whatever bits they have.
		const x_visual_t* chosen{ };
		for( int index = 0; index < count && !chosen; ++index ) {
			x_visual_t* const visual = m_glx.m_visual( m_display.handle( ), configs[ index ] );
			if( !visual )
				continue;

			if( visual->m_depth == see_through_depth ) {
				m_config = configs[ index ];
				chosen   = visual;
			}
			else
				m_display.x11( ).m_free( visual );
		}

		if( configs )
			m_display.x11( ).m_free( configs );

		return chosen;
	}

	bool Painter::open( xid_t window ) {
		m_window  = window;
		m_context = m_glx.m_make_context( m_display.handle( ), m_config, rgba_type, nullptr, 1 );
		if( !m_context || !m_glx.m_use_context( m_display.handle( ), window, m_context ) || !load_gl( ) ||
		    !make_program( ) )
			return false;

		make_planes( );
		pace_by_screen( window );

		return true;
	}

	bool Painter::load_glx( ) {
		void* const library = dlopen( "libGL.so.1", RTLD_NOW );

		return find_function( library, "glXGetProcAddressARB", m_glx.m_function ) &&
		       find_function( library, "glXChooseFBConfig", m_glx.m_choose ) &&
		       find_function( library, "glXGetVisualFromFBConfig", m_glx.m_visual ) &&
		       find_function( library, "glXCreateNewContext", m_glx.m_make_context ) &&
		       find_function( library, "glXMakeCurrent", m_glx.m_use_context ) &&
		       find_function( library, "glXDestroyContext", m_glx.m_free_context ) &&
		       find_function( library, "glXSwapBuffers", m_glx.m_swap ) &&
		       find_function( library, "glXQueryExtensionsString", m_glx.m_extensions );
	}

	bool Painter::load_gl( ) {
		return find( "glGenTextures", m_gl.m_make_textures ) && find( "glActiveTexture", m_gl.m_active_texture ) &&
		       find( "glBindTexture", m_gl.m_bind_texture ) && find( "glTexParameteri", m_gl.m_texture_option ) &&
		       find( "glTexImage2D", m_gl.m_make_picture ) && find( "glTexSubImage2D", m_gl.m_fill_picture ) &&
		       find( "glPixelStorei", m_gl.m_pixel_option ) &&

		       find( "glCreateShader", m_gl.m_make_shader ) && find( "glShaderSource", m_gl.m_shader_source ) &&
		       find( "glCompileShader", m_gl.m_compile ) && find( "glCreateProgram", m_gl.m_make_program ) &&
		       find( "glAttachShader", m_gl.m_attach ) && find( "glLinkProgram", m_gl.m_link ) &&
		       find( "glGetProgramiv", m_gl.m_program_value ) && find( "glUseProgram", m_gl.m_use_program ) &&
		       find( "glGetUniformLocation", m_gl.m_uniform ) && find( "glUniform1i", m_gl.m_set_whole ) &&
		       find( "glUniform1f", m_gl.m_set_number ) && find( "glUniform2f", m_gl.m_set_pair ) &&

		       find( "glViewport", m_gl.m_viewport ) && find( "glRectf", m_gl.m_rectangle );
	}

	// one picture per refresh of the screen, by whichever of the three ways the driver has.
	void Painter::pace_by_screen( xid_t window ) {
		const char* const extensions = m_glx.m_extensions( m_display.handle( ), m_display.screen( ) );
		if( !extensions )
			return;

		void ( *pace_window )( void* display, xid_t drawable, int refreshes );
		int ( *pace )( int refreshes );

		if( std::strstr( extensions, "GLX_EXT_swap_control" ) && find( "glXSwapIntervalEXT", pace_window ) )
			pace_window( m_display.handle( ), window, 1 );
		else if( std::strstr( extensions, "GLX_MESA_swap_control" ) && find( "glXSwapIntervalMESA", pace ) )
			pace( 1 );
		else if( std::strstr( extensions, "GLX_SGI_swap_control" ) && find( "glXSwapIntervalSGI", pace ) )
			pace( 1 );
	}

	bool Painter::make_program( ) {
		m_program = m_gl.m_make_program( );

		const struct {
			unsigned int m_kind;
			const char*  m_text;
		} shaders[]{ { vertex_shader, vertex_text }, { pixel_shader, pixel_text } };

		for( const auto& [ kind, text ] : shaders ) {
			const unsigned int shader = m_gl.m_make_shader( kind );
			m_gl.m_shader_source( shader, 1, &text, nullptr );
			m_gl.m_compile( shader );
			m_gl.m_attach( m_program, shader );
		}

		// a shader that didn't compile doesn't link either.
		int linked{ };
		m_gl.m_link( m_program );
		m_gl.m_program_value( m_program, link_status, &linked );
		if( !linked )
			return false;

		m_gl.m_use_program( m_program );
		m_gl.m_set_whole( m_gl.m_uniform( m_program, "luma" ), 0 );
		m_gl.m_set_whole( m_gl.m_uniform( m_program, "chroma_u" ), 1 );
		m_gl.m_set_whole( m_gl.m_uniform( m_program, "chroma_v" ), 2 );
		m_height    = m_gl.m_uniform( m_program, "height" );
		m_corner    = m_gl.m_uniform( m_program, "corner" );
		m_scale     = m_gl.m_uniform( m_program, "scale" );
		m_shown     = m_gl.m_uniform( m_program, "shown" );
		m_with_hole = m_gl.m_uniform( m_program, "with_hole" );

		return true;
	}

	// a texture for the brightness, and one of half the size for each of the two colours.
	void Painter::make_planes( ) {
		m_gl.m_make_textures( planes, m_textures );
		m_gl.m_pixel_option( row_alignment, 1 );

		for( std::size_t plane = 0; plane < planes; ++plane ) {
			m_gl.m_active_texture( first_unit + static_cast< unsigned int >( plane ) );
			m_gl.m_bind_texture( texture_2d, m_textures[ plane ] );
			m_gl.m_texture_option( texture_2d, smallest_filter, linear );
			m_gl.m_texture_option( texture_2d, largest_filter, linear );
			m_gl.m_texture_option( texture_2d, wrap_across, clamp_to_edge );
			m_gl.m_texture_option( texture_2d, wrap_down, clamp_to_edge );

			const int part = plane == 0 ? 1 : 2;
			m_gl.m_make_picture( texture_2d, 0, grey_8, picture_width / part, stored_height / part, 0, grey, unsigned_byte,
			                     nullptr );
		}
	}

	void Painter::load( const av_frame_t& picture ) {
		for( std::size_t plane = 0; plane < planes; ++plane ) {
			const int part = plane == 0 ? 1 : 2;
			m_gl.m_active_texture( first_unit + static_cast< unsigned int >( plane ) );
			m_gl.m_pixel_option( row_length, picture.m_line_sizes[ plane ] );
			m_gl.m_fill_picture( texture_2d, 0, 0, 0, picture_width / part, stored_height / part, grey, unsigned_byte,
			                     picture.m_planes[ plane ] );
		}
	}

	void Painter::draw( int width, int height, float shown, bool with_hole ) {
		const auto across = static_cast< float >( width );
		const auto down   = static_cast< float >( height );

		// the picture fills the window, whatever its shape: what is too much is cut off on both sides.
		const float scale = std::max( across / picture_width, down / picture_height );

		m_gl.m_viewport( 0, 0, width, height );
		m_gl.m_set_number( m_height, down );
		m_gl.m_set_pair( m_corner, ( across - scale * picture_width ) / 2.0f, ( down - scale * picture_height ) / 2.0f );
		m_gl.m_set_number( m_scale, scale );
		m_gl.m_set_number( m_shown, shown );
		m_gl.m_set_number( m_with_hole, with_hole ? 1.0f : 0.0f );

		m_gl.m_rectangle( -1.0f, -1.0f, 1.0f, 1.0f );
		m_glx.m_swap( m_display.handle( ), m_window );
	}
}
