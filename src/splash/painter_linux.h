#pragma once

#include "ffmpeg_linux.h"
#include "x11_linux.h"

#include <cstddef>

// draws the film's pictures into its window with OpenGL, which is loaded at runtime.
namespace p2sr::splash {
	class Painter {
	public:
		explicit Painter( const Display& display );
		~Painter( );
		Painter( const Painter& )            = delete;
		Painter& operator=( const Painter& ) = delete;

		// first of all: what the window has to be made with. null when there is nothing to draw on it with.
		const x_visual_t* choose_visual( );

		bool open( xid_t window );

		// the picture that draw shows from now on, as FFmpeg decoded it.
		void load( const av_frame_t& picture );

		// into a window of that size. shown: 0 to 1, the whole film fades in and out. with_hole: whether the film can have
		// a hole. returns once the screen takes the next one, where it paces them.
		void draw( int width, int height, float shown, bool with_hole );

	private:
		// GLX and OpenGL, of which even the oldest version has all of this.
		struct glx_t {
			void* ( *m_function )( const char* name );
			void** ( *m_choose )( void* display, int screen, const int* attributes, int* count );
			x_visual_t* ( *m_visual )( void* display, void* config );
			void* ( *m_make_context )( void* display, void* config, int type, void* shared, int direct );
			int ( *m_use_context )( void* display, xid_t drawable, void* context );
			void ( *m_free_context )( void* display, void* context );
			void ( *m_swap )( void* display, xid_t drawable );
			const char* ( *m_extensions )( void* display, int screen );
		};

		struct gl_t {
			// textures.
			void ( *m_make_textures )( int count, unsigned int* textures );
			void ( *m_active_texture )( unsigned int unit );
			void ( *m_bind_texture )( unsigned int target, unsigned int texture );
			void ( *m_texture_option )( unsigned int target, unsigned int name, int value );
			void ( *m_make_picture )( unsigned int target, int level, int kind, int width, int height, int border, unsigned int format, unsigned int type, const void* pixels );
			void ( *m_fill_picture )( unsigned int target, int level, int x, int y, int width, int height, unsigned int format, unsigned int type, const void* pixels );
			void ( *m_pixel_option )( unsigned int name, int value );

			// the shaders.
			unsigned int ( *m_make_shader )( unsigned int kind );
			void ( *m_shader_source )( unsigned int shader, int count, const char* const* texts, const int* lengths );
			void ( *m_compile )( unsigned int shader );
			unsigned int ( *m_make_program )( );
			void ( *m_attach )( unsigned int program, unsigned int shader );
			void ( *m_link )( unsigned int program );
			void ( *m_program_value )( unsigned int program, unsigned int name, int* value );
			void ( *m_use_program )( unsigned int program );
			int ( *m_uniform )( unsigned int program, const char* name );
			void ( *m_set_whole )( int uniform, int value );
			void ( *m_set_number )( int uniform, float value );
			void ( *m_set_pair )( int uniform, float first, float second );

			// drawing.
			void ( *m_viewport )( int x, int y, int width, int height );
			void ( *m_rectangle )( float left, float bottom, float right, float top );
		};

		bool load_glx( );
		bool load_gl( );
		void pace_by_screen( xid_t window );
		bool make_program( );
		void make_planes( );

		template < typename function_t >
		bool find( const char* name, function_t& function ) const noexcept {
			function = reinterpret_cast< function_t >( m_glx.m_function( name ) );
			return function != nullptr;
		}

		static constexpr std::size_t planes{ 3 };

		const Display& m_display;
		glx_t          m_glx{ };
		gl_t           m_gl{ };
		void*          m_config{ };
		void*          m_context{ };
		xid_t          m_window{ };
		unsigned int   m_program{ };
		unsigned int   m_textures[ planes ]{ };

		// the shader's values.
		int m_height{ };
		int m_corner{ };
		int m_scale{ };
		int m_shown{ };
		int m_with_hole{ };
	};
}
