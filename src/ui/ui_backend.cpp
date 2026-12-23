#include "ui_backend.h"

#include "elements/commit_field.h"
#include "elements/fit_table.h"
#include "elements/graph_element.h"
#include "elements/icon_button.h"
#include "elements/keep_in_view.h"
#include "elements/label_tween.h"
#include "elements/place_slot.h"
#include "elements/row_window.h"
#include "elements/scroll_spy.h"
#include "files.h"
#include "mouse_events.h"
#include "os.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <utility>

// starting and stopping RmlUi, and one frame of it: draw( ) and its steps.
// the rest of the UiBackend is in ui_backend_*.cpp, by subject.

namespace p2sr {
	namespace {
		std::atomic< UiBackend::log_fn_t > g_log_sink{ };

		// RmlUi's system interface: a clock and the log.
		class SystemInterface final : public Rml::SystemInterface {
		public:
			explicit SystemInterface( std::atomic< std::uint32_t >* warnings ) noexcept : m_warnings{ warnings } {
			}

			double GetElapsedTime( ) override {
				return ui_clock( ) - m_start;
			}

			bool LogMessage( Rml::Log::Type type, const Rml::String& message ) override {
				if( type <= Rml::Log::LT_WARNING ) {
					m_warnings->fetch_add( 1, std::memory_order_relaxed );
					const std::string line = "[p2sr] ui: " + message + "\n";
					os::debug_print( line.c_str( ) );

					if( const UiBackend::log_fn_t sink = g_log_sink.load( std::memory_order_relaxed ) )
						sink( line.c_str( ) );
				}

				return true;
			}

		private:
			double                        m_start{ ui_clock( ) };
			std::atomic< std::uint32_t >* m_warnings;
		};

		// RmlUi's file interface. RmlUi sees paths relative to the UI folder
		// ("test/test.rml", "theme/fonts/Inter-Regular.ttf"): its URL parser
		// mistakes a Windows drive letter for a protocol, which would break
		// every path relative to a stylesheet. this joins them to the folder
		// and opens them with UTF-8 paths on both OSes.
		class FileInterface final : public Rml::FileInterface {
		public:
			void set_root( const std::string& root ) {
				m_root = root;
			}

			Rml::FileHandle Open( const Rml::String& path ) override {
				auto* file = new std::ifstream( std::filesystem::u8path( ui_file_path( m_root, path ) ),
				                                std::ios::binary );
				if( !*file ) {
					delete file;
					return 0;
				}

				return reinterpret_cast< Rml::FileHandle >( file );
			}

			void Close( Rml::FileHandle handle ) override {
				delete reinterpret_cast< std::ifstream* >( handle );
			}

			size_t Read( void* buffer, size_t size, Rml::FileHandle handle ) override {
				auto* file = reinterpret_cast< std::ifstream* >( handle );
				file->read( static_cast< char* >( buffer ), static_cast< std::streamsize >( size ) );

				return static_cast< size_t >( file->gcount( ) );
			}

			bool Seek( Rml::FileHandle handle, long offset, int origin ) override {
				auto* file = reinterpret_cast< std::ifstream* >( handle );
				file->clear( );
				const std::ios::seekdir direction = origin == SEEK_SET   ? std::ios::beg
				                                    : origin == SEEK_CUR ? std::ios::cur
				                                                         : std::ios::end;
				file->seekg( offset, direction );

				return static_cast< bool >( *file );
			}

			size_t Tell( Rml::FileHandle handle ) override {
				const auto position = reinterpret_cast< std::ifstream* >( handle )->tellg( );

				return position < 0 ? 0 : static_cast< size_t >( position );
			}

		private:
			std::string m_root;
		};

		// live as long as the process: RmlUi keeps the pointers until Shutdown.
		SystemInterface* g_system{ };
		FileInterface*   g_files{ };
		MouseEvents*     g_events{ };
	}

	namespace {
		double steady_seconds( ) noexcept {
			return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
		}

		std::atomic< ui_clock_fn_t > g_ui_clock{ &steady_seconds };
	}

	void set_ui_clock( ui_clock_fn_t clock ) noexcept {
		g_ui_clock.store( clock ? clock : &steady_seconds, std::memory_order_relaxed );
	}

	double ui_clock( ) noexcept {
		return g_ui_clock.load( std::memory_order_relaxed )( );
	}

	std::string ui_file_path( const std::string& ui_folder, const std::string& path ) {
		// RmlUi joins a link that starts with '/' by dropping the slash, so
		// a theme path arrives both ways.
		for( const char* theme : { "/p2sr/theme/", "p2sr/theme/" } ) {
			const std::size_t length = std::strlen( theme );
			if( path.compare( 0, length, theme ) == 0 )
				return ui_folder + "theme/" + path.substr( length );
		}

		const bool absolute = !path.empty( ) && ( path[ 0 ] == '/' || ( path.size( ) > 1 && path[ 1 ] == ':' ) );

		return absolute ? path : ui_folder + path;
	}

	void UiBackend::set_log_sink( log_fn_t sink ) noexcept {
		g_log_sink.store( sink, std::memory_order_relaxed );
	}

	namespace {
		// false once the backend's static instance is destroyed at process exit.
		std::atomic_bool g_backend_alive{ true };
	}

	// at process exit the game may never have shut the client down, and this
	// static goes before the client's own (it was made later). RmlUi is shut
	// down here, while its own static objects still exist; the render
	// interface no longer calls into DXVK once DXVK is unloaded.
	UiBackend::~UiBackend( ) {
		if( m_render )
			m_render->set_shutting_down( );

		detach( );
		g_backend_alive.store( false, std::memory_order_release );
	}

	bool UiBackend::alive( ) noexcept {
		return g_backend_alive.load( std::memory_order_acquire );
	}

	UiBackend& UiBackend::instance( ) noexcept {
		static UiBackend backend;
		return backend;
	}

	bool UiBackend::attach( IDirect3DDevice9* device, void* window, const char* ui_folder ) {
		const std::lock_guard frame{ m_frame_mutex };

		if( !device )
			return false;

		// attached already: only the window's input may be new (the boot
		// screen draws before the engine's window handlers are in).
		if( m_attached.load( std::memory_order_relaxed ) && m_render && m_render->device( ) == device ) {
			if( window && !m_window )
				subscribe_window( window );

			return true;
		}

		if( !m_render )
			m_render = std::make_unique< D3d9RenderInterface >( );

		m_render->set_device( device );
		m_render->set_fade_source(
		    []( void* context, const void* document ) {
			    return static_cast< const UiBackend* >( context )->fade_opacity( document );
		    },
		    this );

		m_folder = ui_folder ? ui_folder : "";
		if( !m_folder.empty( ) && m_folder.back( ) != '/' )
			m_folder += '/';

		if( !m_rml_started && !start_rml( ) )
			return false;

		m_window = nullptr;

		if( window )
			subscribe_window( window );

		m_attached.store( true, std::memory_order_release );

		return true;
	}

	bool UiBackend::start_rml( ) {
		if( !g_system )
			g_system = new SystemInterface{ &m_warnings };

		if( !g_files )
			g_files = new FileInterface{ };

		g_files->set_root( m_folder );
		Rml::SetSystemInterface( g_system );
		Rml::SetFileInterface( g_files );
		Rml::SetRenderInterface( m_render.get( ) );

		if( !Rml::Initialise( ) )
			return false;

		// after Initialise, which puts its default in place.
		if( !g_events )
			g_events = new MouseEvents{ };

		Rml::Factory::RegisterEventInstancer( g_events );
		register_fit_table_element( );
		register_graph_element( );
		register_icon_button_element( );
		register_keep_in_view_element( );
		register_place_slot_element( );
		register_label_tween_element( );
		register_row_window_element( );
		register_scroll_spy_element( );
		register_focus_field_element( );

		m_context     = Rml::CreateContext( "p2sr", { 1280, 720 } );
		m_hud_context = Rml::CreateContext( "p2sr_hud", { 1280, 720 } );
		if( !m_context || !m_hud_context ) {
			Rml::Shutdown( );

			for( model_t& model : m_models )
				model.m_lists.clear( );

			return false;
		}

		m_rml_started = true;
		m_sounds.listen( m_context );
		load_toasts( );

		return true;
	}

	void UiBackend::subscribe_window( void* window ) {
		m_window = window;
		os::set_window_icon( window );
		os::subscribe_window_input(
		    window,
		    []( void* context, const os::input_event_t& event ) {
			    return static_cast< UiBackend* >( context )->push_input( event );
		    },
		    this );
	}

	void UiBackend::detach( ) {
		os::unsubscribe_window_input( );
		const std::lock_guard frame{ m_frame_mutex };
		m_attached.store( false, std::memory_order_release );

		// the stylesheets are RmlUi's: let them go before it shuts down.
		m_screens.clear( );
		m_fading     = 0;
		m_hud_fading = 0;
		m_hud.clear( );
		m_stylesheets.clear( );
		m_toast_style.reset( );

		if( m_rml_started ) {
			for( model_t& model : m_models ) {
				free_constructors( model );
				model.m_used.store( false, std::memory_order_relaxed );
				model.m_variable_count.store( 0, std::memory_order_relaxed );
			}

			Rml::Shutdown( );
			m_rml_started = false;
		}

		m_context        = nullptr;
		m_hud_context    = nullptr;
		m_toast_document = nullptr;
		m_toasts.clear( );

		if( m_render )
			m_world_labels.release( *m_render );

		m_render.reset( );
		m_open_screens.store( 0, std::memory_order_relaxed );
	}

	void UiBackend::device_lost( ) {
		const std::lock_guard frame{ m_frame_mutex };

		if( m_render )
			m_render->device_lost( );

		m_recorder.release( );
	}

	bool UiBackend::visible( ) const noexcept {
		if( !m_toasts.empty( ) || m_fading > 0 || m_open_screens.load( std::memory_order_relaxed ) > 0 )
			return true;

		if( !m_hud_visible.load( std::memory_order_relaxed ) )
			return false;

		for( const hud_t& element : m_hud ) {
			if( ( element.m_visible || element.m_fading ) && element.m_document )
				return true;
		}

		return false;
	}

	void UiBackend::frame( std::int32_t width, std::int32_t height ) {
		bool                still   = false;
		const std::uint16_t covered = draw( width, height, still );

		// p2sr_test_record: after everything is drawn.
		if( m_recorder.busy( ) ) {
			const std::unique_lock lock{ m_frame_mutex, std::try_to_lock };
			if( lock.owns_lock( ) && m_render )
				m_recorder.frame( m_render->device( ) );
		}

		if( m_present_trace.armed( ) )
			m_present_trace.record( steady_us( ), covered, still, os::current_thread_id( ) );
	}

	void UiBackend::trace_presents( const char* screen ) noexcept {
		m_present_trace.disarm( );

		if( !screen )
			return;

		std::snprintf( m_traced_screen, sizeof( m_traced_screen ), "%s", screen );
		m_present_trace.arm( steady_us( ), os::current_thread_id( ) );
	}

	// while a frame runs: how opaque the traced screen was drawn, in per
	// mille; 0 when it isn't open.
	std::uint16_t UiBackend::traced_screen_opacity( ) const noexcept {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_id != m_traced_screen || !screen.m_open || !screen.m_document )
				continue;

			const float opacity = screen.m_fading ? screen.m_fade.opacity( m_fade_now ) : 1.0f;
			return opacity >= 1.0f ? PresentTrace::covered
			                       : static_cast< std::uint16_t >( opacity <= 0.0f ? 0.0f : opacity * 1000.0f );
		}

		return 0;
	}

	bool UiBackend::DrawScene( void* context, const screen_frame_t& frame ) {
		auto* backend = static_cast< UiBackend* >( context );
		if( !backend->m_attached.load( std::memory_order_acquire ) )
			return false;

		const std::unique_lock lock{ backend->m_frame_mutex, std::try_to_lock };
		return lock.owns_lock( ) && backend->m_render && backend->m_render->draw_scene_shapes( frame );
	}

	// the still a screen fades in over (p2sr-open="still"), at the frame
	// after it opened. the screens fading out are in it, so they end at
	// once; without a still the screen is opaque at once instead.
	void UiBackend::take_still( ) {
		m_still_wanted     = false;
		const auto started = std::chrono::steady_clock::now( );
		const bool taken   = m_render->capture_still( );
		m_still_us.store( static_cast< std::uint32_t >( std::chrono::duration_cast< std::chrono::microseconds >(
		                                                    std::chrono::steady_clock::now( ) - started )
		                                                    .count( ) ),
		                  std::memory_order_relaxed );
		m_fade_now = ui_clock( );

		for( screen_t& screen : m_screens ) {
			if( !screen.m_fading || !screen.m_document )
				continue;

			if( screen.m_document == m_still_document && !taken ) {
				screen.m_fade.settle( 1.0f, m_fade_now );
				end_fade( screen );
			}
			else if( screen.m_document != m_still_document && !screen.m_open && taken ) {
				screen.m_fade.settle( 0.0f, m_fade_now );
				end_fade( screen );
			}
		}

		if( !taken )
			m_still_document = nullptr;
	}

	// whether the screen opened over the still is still fading in; the
	// still and its texture go once it is in, or closed.
	bool UiBackend::still_frame( ) {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_document == m_still_document && screen.m_open && screen.m_fading )
				return true;
		}

		m_still_document = nullptr;
		m_render->release_still( );

		return false;
	}

	// the back buffer can change without a Reset we saw (a video mode set
	// before the hook went in), so the real size is read whenever there is
	// something to draw; the arguments are only the fallback. it is read
	// before the commands apply, so a toast or screen they add is laid out
	// at the real size and dp, not the context's first 1280x720.
	bool UiBackend::follow_size( std::int32_t width, std::int32_t height ) {
		com_ptr< IDirect3DSurface9 > back_buffer;
		D3DSURFACE_DESC              description{ };

		if( SUCCEEDED( m_render->device( )->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) &&
		    SUCCEEDED( back_buffer->GetDesc( &description ) ) ) {
			width  = static_cast< std::int32_t >( description.Width );
			height = static_cast< std::int32_t >( description.Height );
		}

		const bool resized = width != m_width || height != m_height;
		if( resized ) {
			m_width  = width;
			m_height = height;
			m_context->SetDimensions( { width, height } );
			m_hud_context->SetDimensions( { width, height } );
			m_hud_context->SetDensityIndependentPixelRatio( ui_hud_dp_ratio( static_cast< float >( height ) ) );
			m_backdrop_wanted = m_backdrop_wanted || m_open_screens.load( std::memory_order_relaxed ) > 0;
		}

		// the dp ratio follows the size and the player's Interface scale,
		// which can change with the size unchanged; the HUD's follows only
		// the size.
		const float dp = ui_dp_ratio( static_cast< float >( height ) );
		if( dp != m_context->GetDensityIndependentPixelRatio( ) )
			m_context->SetDensityIndependentPixelRatio( dp );

		return resized;
	}

	void UiBackend::apply_commands( ) {
		std::vector< ui_command_t > commands;
		{
			const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
			if( lock.owns_lock( ) ) {
				commands.swap( m_commands );
				m_has_commands.store( false, std::memory_order_release );
			}
		}

		// a switch closes one screen and opens another. loading the new
		// one's document (up to a second for a big page) between the two
		// would let the closing screen fade out first, showing what is
		// behind for a frame or more: every document the batch
		// opens is loaded before any of it applies.
		for( const ui_command_t& command : commands ) {
			if( command.m_kind != ui_command_t::kind_t::open )
				continue;

			for( screen_t& screen : m_screens ) {
				if( screen.m_id == command.m_name )
					load( screen );
			}
		}

		for( ui_command_t& command : commands )
			apply( command );
	}

	// the world drawing shows even with every document hidden. drawn
	// against the scene's depth already, only its picture and labels are left.
	UiBackend::world_frame_t UiBackend::world_frame( ) {
		bool                  in_scene = false;
		const screen_frame_t* lines    = m_screen_lines ? m_screen_lines->present( in_scene ) : nullptr;
		if( !lines )
			return { };

		return { in_scene ? nullptr : lines->m_vertices.data( ), in_scene ? 0 : lines->m_triangles,
		         lines->m_labels.data( ), lines->m_label_count, in_scene && lines->m_triangles != 0 };
	}

	void UiBackend::update_documents( bool toasts, double now ) {
		if( m_fading > 0 || m_hud_fading > 0 )
			update_fades( );

		m_hud_context->Update( );
		m_context->Update( );

		// an anchored element that changed size moved: laid out again
		// before drawing, so it never shows a frame out of place.
		if( measure_hud( ) )
			m_hud_context->Update( );

		// the stack follows what it clears; it slides on later frames.
		if( toasts )
			place_toasts( false );

		m_update_due = now + std::min( m_context->GetNextUpdateDelay( ), m_hud_context->GetNextUpdateDelay( ) );
	}

	// our pictures over the game's, back to front; true while a screen fades
	// in over a still.
	bool UiBackend::draw_layers( const world_frame_t& world, bool documents ) {
		// before anything of ours is drawn, the back buffer holds only the
		// game's frame.
		if( m_still_wanted )
			take_still( );

		if( m_backdrop_wanted ) {
			m_backdrop_wanted  = false;
			const auto started = std::chrono::steady_clock::now( );
			m_render->capture_backdrop( );
			const auto duration =
			    std::chrono::duration_cast< std::chrono::microseconds >( std::chrono::steady_clock::now( ) - started )
			        .count( );
			m_backdrop_us.store( static_cast< std::uint32_t >( duration ), std::memory_order_relaxed );
		}

		// while a screen fades in over a still, the still is what is
		// under it: the HUD, the world drawing and the screens closing
		// are in it already, and drawn again they would show twice.
		const bool still = m_still_document && still_frame( );
		if( still ) {
			m_render->draw_still( );
		}
		else {
			if( world.m_in_scene )
				m_render->composite_scene( );

			m_render->draw_shapes( world.m_vertices, world.m_triangles, 0 );
			m_world_labels.draw( *m_render, world.m_labels, world.m_label_count, m_height );
		}

		if( documents ) {
			if( !still )
				m_hud_context->Render( );

			m_context->Render( );
		}

		return still;
	}

	// the picture a test run asked for, once it is due.
	void UiBackend::save_captures( std::chrono::steady_clock::time_point frame_started ) {
		const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
		const auto             now = std::chrono::steady_clock::now( );
		const auto cost_us = std::chrono::duration_cast< std::chrono::microseconds >( now - frame_started ).count( );

		if( !lock.owns_lock( ) || m_captures.empty( ) )
			return;

		capture_t& capture = m_captures.front( );
		if( capture.m_due == std::chrono::steady_clock::time_point{ } )
			capture.m_due = now + capture.m_delay;

		if( now < capture.m_due )
			return;

		save_back_buffer( m_render->device( ), capture.m_path.c_str( ) );

		// what the UI laid out against, next to the image.
		const Rml::Vector2i dimensions = m_context->GetDimensions( );
		char                info[ 160 ]{ };
		std::snprintf( info, sizeof( info ), "back buffer %dx%d, context %dx%d, dp ratio %.3f, ui frame %lld us",
		               m_width, m_height, dimensions.x, dimensions.y, m_context->GetDensityIndependentPixelRatio( ),
		               static_cast< long long >( cost_us ) );
		write_file( capture.m_path + ".txt", std::string( info ) + "\n" );
		m_captures.erase( m_captures.begin( ) );
		m_capture_pending.store( !m_captures.empty( ), std::memory_order_release );
	}

	// how opaque the traced screen (trace_presents) was drawn, per mille.
	std::uint16_t UiBackend::draw( std::int32_t width, std::int32_t height, bool& stilled ) {
		stilled = false;

		if( !m_attached.load( std::memory_order_acquire ) )
			return 0;

		// the fast path: nothing queued and nothing on screen.
		const bool has_commands = m_has_commands.load( std::memory_order_acquire );
		if( !has_commands && !visible( ) && m_input.empty( ) && !( m_screen_lines && m_screen_lines->pending( ) ) )
			return 0;

		const std::unique_lock frame{ m_frame_mutex, std::try_to_lock };
		if( !frame.owns_lock( ) || !m_context )
			return 0;

		const bool resized = follow_size( width, height );

		if( has_commands )
			apply_commands( );

		const bool input  = !m_input.empty( ) || m_pointer_pending.load( std::memory_order_acquire );
		const bool toasts = !m_toasts.empty( );
		apply_input( );
		preload_next( has_commands || input, Rml::GetSystemInterface( )->GetElapsedTime( ) );
		const bool dirty = apply_dirty( );
		expire_toasts( );

		const world_frame_t world     = world_frame( );
		const bool          documents = visible( );
		if( !documents && world.empty( ) )
			return 0;

		// only a test run waiting for a capture times the frame.
		const bool timed  = m_capture_pending.load( std::memory_order_acquire );
		const auto before = timed ? std::chrono::steady_clock::now( ) : std::chrono::steady_clock::time_point{ };

		// in a level only the HUD shows, and on most frames nothing in it
		// changed: no command, input, data, toast, fade or size, and RmlUi
		// wants no update for an animation or transition. Updating would
		// still walk every element of every shown document. With a
		// screen open everything updates, as a screen's elements may.
		const double rml_now = Rml::GetSystemInterface( )->GetElapsedTime( );

		const bool idle = !has_commands && !input && !dirty && !toasts && !resized && m_fading == 0 &&
		                  m_hud_fading == 0 && m_open_screens.load( std::memory_order_relaxed ) == 0 &&
		                  rml_now < m_update_due;
		if( documents && !idle )
			update_documents( toasts, rml_now );

		std::uint16_t covered = 0;

		if( m_render->begin_frame( m_width, m_height ) ) {
			stilled = draw_layers( world, documents );
			m_render->end_frame( );

			if( m_test_pointer.shown( ) )
				m_cursor.draw( m_render->device( ), m_test_pointer.x( ), m_test_pointer.y( ), m_test_pointer.down( ),
				               m_height );

			covered = documents && m_present_trace.armed( ) ? traced_screen_opacity( ) : 0;
		}

		if( timed )
			save_captures( before );

		return covered;
	}

	void UiBackend::apply_input( ) {
		// a screen just took input: the pointer is where it last moved before.
		std::int32_t x{ };
		std::int32_t y{ };
		if( wants_input( ) && m_parked_pointer.take( x, y ) ) {
			to_back_buffer( x, y );
			m_context->ProcessMouseMove( x, y, 0 );
		}

		while( const os::input_event_t* next = m_input.front( ) ) {
			const os::input_event_t event = *next;
			m_input.pop( );
			deliver_input( event );
		}

		// p2sr_test_pointer's steps, through the same path as the window's.
		if( m_pointer_pending.load( std::memory_order_acquire ) ) {
			const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
			if( lock.owns_lock( ) ) {
				for( test_pointer_step_t& step : m_pointer_steps )
					m_test_pointer.add( std::move( step ) );

				m_pointer_steps.clear( );
				m_pointer_pending.store( false, std::memory_order_release );
			}
		}

		if( !m_test_pointer.idle( ) ) {
			m_pointer_events.clear( );
			const auto resolve = []( void* context, const std::string& screen, const std::string& action,
			                         std::size_t nth, float& x, float& y ) {
				return static_cast< UiBackend* >( context )->clickable_centre( screen.c_str( ), action.c_str( ), nth, x,
				                                                               y );
			};

			m_test_pointer.advance( ui_clock( ), m_pointer_events, resolve, this );

			for( const os::input_event_t& event : m_pointer_events )
				deliver_input( event );
		}
	}

	bool UiBackend::apply_dirty( ) {
		bool any = false;

		for( model_t& model : m_models ) {
			// a text field's change the game thread hasn't run yet: its
			// values stay marked dirty until it has, so the field never
			// shows a value from before what was typed since.
			if( !model.m_used.load( std::memory_order_acquire ) || !model.m_handle ||
			    model.m_held.load( std::memory_order_acquire ) != 0 )
				continue;

			Rml::DataModelHandle handle =
			    static_cast< Rml::DataModelConstructor* >( model.m_handle )->GetModelHandle( );
			Rml::DataModelHandle hud_handle =
			    static_cast< Rml::DataModelConstructor* >( model.m_hud_handle )->GetModelHandle( );

			if( model.m_all_dirty.exchange( false, std::memory_order_acq_rel ) ) {
				handle.DirtyAllVariables( );
				hud_handle.DirtyAllVariables( );
				any = true;
			}

			const std::size_t count = model.m_variable_count.load( std::memory_order_acquire );
			for( std::size_t index = 0; index < count; ++index ) {
				if( model.m_variables[ index ].m_dirty.exchange( false, std::memory_order_acq_rel ) ) {
					handle.DirtyVariable( model.m_variables[ index ].m_name );
					hud_handle.DirtyVariable( model.m_variables[ index ].m_name );
					any = true;
				}
			}
		}

		return any;
	}

	void UiBackend::preload( const char* screen ) {
		ui_command_t command{ };
		command.m_kind = ui_command_t::kind_t::preload;
		command.m_name = screen ? screen : "";
		queue( std::move( command ) );
	}

	// one queued document at a time, only while open screens sit still: no
	// command, input or fade this frame or in the quarter second before, so
	// a load never lands on a frame the player is watching change. The next
	// waits until the last one's rows are made (a few each frame). With
	// nothing open the UI doesn't draw at all, and a level is never slowed.
	void UiBackend::preload_next( bool busy, double now ) {
		if( busy || m_fading > 0 )
			m_busy_at = now;

		if( m_preload.empty( ) || m_open_screens.load( std::memory_order_relaxed ) == 0 || now - m_busy_at < 0.25 ||
		    Rml::HiddenRowsPending( ) )
			return;

		while( !m_preload.empty( ) ) {
			const std::string id = std::move( m_preload.front( ) );
			m_preload.erase( m_preload.begin( ) );

			for( screen_t& screen : m_screens ) {
				if( screen.m_id == id && !screen.m_document ) {
					load( screen );
					return;
				}
			}
		}
	}
}
