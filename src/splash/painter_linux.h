#pragma once

#include "ffmpeg_linux.h"
#include "layer.h"
#include "question.h"
#include "x11_linux.h"

#include <cstddef>

// draws the film's pictures into its window with OpenGL, which is loaded at runtime.
namespace p2sr::splash {
	// what lies over the film, the lowest first: its text, then the question's.
	inline constexpr std::size_t caption_layer{ 0 };
	inline constexpr std::size_t first_question_layer{ 1 };
	inline constexpr std::size_t film_layers{ first_question_layer + question_layers };

	// how a picture of the film shows. each from 0 to 1.
	struct look_t {
		float m_shown{ };                  // the whole film fades in and out
		float m_layers[ film_layers ]{ };  // what is over it
		bool  m_with_hole{ };              // whether the film can have a hole
	};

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

		// a picture that goes over it, drawn for the window's size.
		void load_layer( std::size_t index, const layer_t& layer );

		// into a window of that size. returns once the screen takes the next one, where it paces them.
		void draw( int width, int height, const look_t& look );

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
			void ( *m_turn_on )( unsigned int name );
			void ( *m_turn_off )( unsigned int name );
			void ( *m_blend )( unsigned int source, unsigned int target );

			// drawing.
			void ( *m_viewport )( int x, int y, int width, int height );
			void ( *m_rectangle )( float left, float bottom, float right, float top );
		};

		bool         load_glx( );
		bool         load_gl( );
		void         pace_by_screen( xid_t window );
		unsigned int make_program( const char* pixel_text ) const;
		bool         make_programs( );
		void         make_texture( std::size_t unit ) const;
		void         make_planes( );
		void         draw_film( int width, int height, const look_t& look ) const;
		void         draw_layer( std::size_t index, int height, float shown ) const;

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
		unsigned int   m_textures[ planes + film_layers ]{ };

		// what lies over the film.
		unsigned int m_layer_program{ };
		int          m_layer_texture{ };
		int          m_layer_corner{ };
		int          m_layer_size{ };
		int          m_layer_shown{ };
		place_t      m_layers[ film_layers ];

		// the film's shader's values.
		int m_height{ };
		int m_corner{ };
		int m_scale{ };
		int m_shown{ };
		int m_with_hole{ };
	};
}
