#include "painter_linux.h"

#include "library_functions_linux.h"
#include "picture_size_linux.h"

#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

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
		constexpr int          rgba_8{ 0x8058 };
		constexpr unsigned int rgba{ 0x1908 };
		constexpr unsigned int blending{ 0x0be2 };
		constexpr unsigned int all_of_it{ 1 };            // GL_ONE
		constexpr unsigned int what_it_leaves{ 0x0303 };  // GL_ONE_MINUS_SRC_ALPHA

		constexpr const char* vertex_text = R"(#version 120
void main( ) {
	gl_Position = gl_Vertex;
}
)";

		// what splash.hlsl does, but OpenGL counts the window's rows from below.
		constexpr const char* film_text = R"(#version 120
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

// the brightness at a place in the picture: a cubic curve over 4 x 4 pixels that keeps edges sharp on a larger screen,
// where the sampler's straight line blurs them. the middle of a pixel gives that pixel as it is. the 4 corners count for
// next to nothing, so they aren't read.
float sharp_luma( vec2 place ) {
	vec2 along = fract( place - 0.5 );
	vec2 pixel = place - along;

	// how much each of the 4 pixels in a direction counts. the outer two take away.
	vec2 left   = 1.0 - along;
	vec2 first  = -along * left * left;
	vec2 fourth = -along * along * left;
	vec2 middle = 1.0 - first - fourth;
	vec2 third  = along * along * ( 3.0 - 2.0 * along ) - first;

	// what is stored below the picture isn't read.
	vec2 last   = picture_size - 0.5;
	vec2 low    = ( pixel - 1.0 ) / stored_size;
	vec2 centre = min( pixel + third / middle, last ) / stored_size;
	vec2 high   = min( pixel + 2.0, last ) / stored_size;

	float light = texture2D( luma, centre ).r * ( middle.x * middle.y );
	light += texture2D( luma, vec2( low.x, centre.y ) ).r * ( first.x * middle.y );
	light += texture2D( luma, vec2( high.x, centre.y ) ).r * ( fourth.x * middle.y );
	light += texture2D( luma, vec2( centre.x, low.y ) ).r * ( middle.x * first.y );
	light += texture2D( luma, vec2( centre.x, high.y ) ).r * ( middle.x * fourth.y );

	float counted = middle.x * middle.y + ( first.x + fourth.x ) * middle.y + middle.x * ( first.y + fourth.y );

	return light / counted;
}

void main( ) {
	vec2 position = vec2( gl_FragCoord.x, height - gl_FragCoord.y );
	vec2 pixel    = ( position - corner ) / scale;

	// BT.709 in the range a film uses, to RGB.
	float y      = ( sharp_luma( pixel ) * 255.0 - 16.0 ) / 219.0;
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

		// a layer, pixel by pixel. its rows come from above.
		constexpr const char* layer_text = R"(#version 120
uniform sampler2D layer;
uniform vec2      corner;  // its lower left one, in the window
uniform vec2      size;
uniform float     shown;

void main( ) {
	vec2 at      = ( gl_FragCoord.xy - corner ) / size;
	gl_FragColor = texture2D( layer, vec2( at.x, 1.0 - at.y ) ) * shown;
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
		    !make_programs( ) )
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
		       find( "glEnable", m_gl.m_turn_on ) && find( "glDisable", m_gl.m_turn_off ) &&
		       find( "glBlendFunc", m_gl.m_blend ) &&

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

	// 0 when it can't be made.
	unsigned int Painter::make_program( const char* pixel_text ) const {
		const unsigned int program = m_gl.m_make_program( );

		const struct {
			unsigned int m_kind;
			const char*  m_text;
		} shaders[]{ { vertex_shader, vertex_text }, { pixel_shader, pixel_text } };

		for( const auto& [ kind, text ] : shaders ) {
			const unsigned int shader = m_gl.m_make_shader( kind );
			m_gl.m_shader_source( shader, 1, &text, nullptr );
			m_gl.m_compile( shader );
			m_gl.m_attach( program, shader );
		}

		// a shader that didn't compile doesn't link either.
		int linked{ };
		m_gl.m_link( program );
		m_gl.m_program_value( program, link_status, &linked );

		return linked ? program : 0;
	}

	bool Painter::make_programs( ) {
		m_program       = make_program( film_text );
		m_layer_program = make_program( layer_text );
		if( !m_program || !m_layer_program )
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

		m_layer_texture = m_gl.m_uniform( m_layer_program, "layer" );
		m_layer_corner  = m_gl.m_uniform( m_layer_program, "corner" );
		m_layer_size    = m_gl.m_uniform( m_layer_program, "size" );
		m_layer_shown   = m_gl.m_uniform( m_layer_program, "shown" );

		return true;
	}

	// a texture that stays in a place of its own.
	void Painter::make_texture( std::size_t unit ) const {
		m_gl.m_active_texture( first_unit + static_cast< unsigned int >( unit ) );
		m_gl.m_bind_texture( texture_2d, m_textures[ unit ] );
		m_gl.m_texture_option( texture_2d, smallest_filter, linear );
		m_gl.m_texture_option( texture_2d, largest_filter, linear );
		m_gl.m_texture_option( texture_2d, wrap_across, clamp_to_edge );
		m_gl.m_texture_option( texture_2d, wrap_down, clamp_to_edge );
	}

	// a texture for the brightness, and one of half the size for each of the two colours.
	void Painter::make_planes( ) {
		m_gl.m_make_textures( static_cast< int >( std::size( m_textures ) ), m_textures );
		m_gl.m_pixel_option( row_alignment, 1 );

		for( std::size_t plane = 0; plane < planes; ++plane ) {
			make_texture( plane );

			const int part = plane == 0 ? 1 : 2;
			m_gl.m_make_picture( texture_2d, 0, grey_8, picture_width / part, stored_height / part, 0, grey, unsigned_byte,
			                     nullptr );
		}

		for( std::size_t layer = 0; layer < film_layers; ++layer )
			make_texture( planes + layer );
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

	void Painter::load_layer( std::size_t index, const layer_t& layer ) {
		const image_t& image = layer.m_image;
		m_layers[ index ]    = { layer.m_left, layer.m_top, image.m_width, image.m_height };

		m_gl.m_active_texture( first_unit + static_cast< unsigned int >( planes + index ) );
		m_gl.m_pixel_option( row_length, 0 );
		m_gl.m_make_picture( texture_2d, 0, rgba_8, image.m_width, image.m_height, 0, rgba, unsigned_byte,
		                     image.m_pixels.data( ) );
	}

	void Painter::draw( int width, int height, const look_t& look ) {
		draw_film( width, height, look );

		for( std::size_t index = 0; index < film_layers; ++index ) {
			if( !m_layers[ index ].empty( ) && look.m_layers[ index ] > 0.0f )
				draw_layer( index, height, look.m_layers[ index ] );
		}

		m_glx.m_swap( m_display.handle( ), m_window );
	}

	void Painter::draw_film( int width, int height, const look_t& look ) const {
		const auto across = static_cast< float >( width );
		const auto down   = static_cast< float >( height );

		// the picture fills the window, whatever its shape: what is too much is cut off on both sides.
		const float scale = std::max( across / picture_width, down / picture_height );

		m_gl.m_use_program( m_program );
		m_gl.m_viewport( 0, 0, width, height );
		m_gl.m_set_number( m_height, down );
		m_gl.m_set_pair( m_corner, ( across - scale * picture_width ) / 2.0f, ( down - scale * picture_height ) / 2.0f );
		m_gl.m_set_number( m_scale, scale );
		m_gl.m_set_number( m_shown, look.m_shown );
		m_gl.m_set_number( m_with_hole, look.m_with_hole ? 1.0f : 0.0f );

		m_gl.m_rectangle( -1.0f, -1.0f, 1.0f, 1.0f );
	}

	void Painter::draw_layer( std::size_t index, int height, float shown ) const {
		const place_t& place  = m_layers[ index ];
		const int      bottom = height - place.m_y - place.m_height;

		m_gl.m_use_program( m_layer_program );
		m_gl.m_viewport( place.m_x, bottom, place.m_width, place.m_height );
		m_gl.m_set_whole( m_layer_texture, static_cast< int >( planes + index ) );
		m_gl.m_set_pair( m_layer_corner, static_cast< float >( place.m_x ), static_cast< float >( bottom ) );
		m_gl.m_set_pair( m_layer_size, static_cast< float >( place.m_width ), static_cast< float >( place.m_height ) );
		m_gl.m_set_number( m_layer_shown, shown );

		m_gl.m_turn_on( blending );
		m_gl.m_blend( all_of_it, what_it_leaves );
		m_gl.m_rectangle( -1.0f, -1.0f, 1.0f, 1.0f );
		m_gl.m_turn_off( blending );
	}
}
