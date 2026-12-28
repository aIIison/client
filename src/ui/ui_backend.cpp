#include "ui_backend.h"

#include "elements/commit_field.h"
#include "elements/fit_table.h"
#include "elements/page_turn.h"
#include "elements/fold_row.h"
#include "elements/graph_element.h"
#include "elements/icon_button.h"
#include "elements/keep_in_view.h"
#include "elements/label_tween.h"
#include "elements/rank_label.h"
#include "elements/number_slider.h"
#include "elements/place_slot.h"
#include "elements/row_window.h"
#include "elements/scroll_spy.h"
#include "callback.h"
#include "clock.h"
#include "files.h"
#include "held_files.h"
#include "mouse_events.h"
#include "os.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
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

		// where Seek counts from, in iostream's words.
		std::ios::seekdir seek_direction( int origin ) noexcept {
			switch( origin ) {
			case SEEK_SET:
				return std::ios::beg;
			case SEEK_CUR:
				return std::ios::cur;
			default:
				return std::ios::end;
			}
		}

		// RmlUi's file interface. it gets paths relative to the UI folder ("test/test.rml"), as its URL parser mistakes
		// a Windows drive letter for a protocol; this joins them to the folder and opens them with UTF-8 paths on both
		// OSes. a content mod's files come from memory (held_files.h), as they were when they were hashed.
		class FileInterface final : public Rml::FileInterface {
		public:
			void set_root( const std::string& root ) {
				m_root = root;
			}

			Rml::FileHandle Open( const Rml::String& path ) override {
				const std::string                    full = ui_file_path( m_root, path );
				std::shared_ptr< const std::string > held;

				if( held_ui_file( full, held ) )
					return held ? handle_of( new std::istringstream( *held, std::ios::binary ) ) : 0;

				auto* file = new std::ifstream( std::filesystem::u8path( full ), std::ios::binary );
				if( !*file ) {
					delete file;
					return 0;
				}

				return handle_of( file );
			}

			void Close( Rml::FileHandle handle ) override {
				delete stream_of( handle );
			}

			size_t Read( void* buffer, size_t size, Rml::FileHandle handle ) override {
				std::istream* file = stream_of( handle );
				file->read( static_cast< char* >( buffer ), static_cast< std::streamsize >( size ) );

				return static_cast< size_t >( file->gcount( ) );
			}

			bool Seek( Rml::FileHandle handle, long offset, int origin ) override {
				std::istream* file = stream_of( handle );
				file->clear( );
				file->seekg( offset, seek_direction( origin ) );

				return static_cast< bool >( *file );
			}

			size_t Tell( Rml::FileHandle handle ) override {
				const auto position = stream_of( handle )->tellg( );

				return position < 0 ? 0 : static_cast< size_t >( position );
			}

		private:
			// a handle is the stream, whichever kind it is.
			static Rml::FileHandle handle_of( std::istream* stream ) noexcept {
				return reinterpret_cast< Rml::FileHandle >( stream );
			}

			static std::istream* stream_of( Rml::FileHandle handle ) noexcept {
				return reinterpret_cast< std::istream* >( handle );
			}

			std::string m_root;
		};

		// live as long as the process: RmlUi keeps the pointers until Shutdown.
		SystemInterface* g_system{ };
		FileInterface*   g_files{ };
		MouseEvents*     g_events{ };

		// false once the backend's static instance is destroyed at process exit.
		std::atomic_bool g_backend_alive{ true };

		std::atomic< ui_clock_fn_t > g_ui_clock{ &steady_seconds };

		std::uint32_t microseconds_since( std::chrono::steady_clock::time_point started ) noexcept {
			const auto duration = std::chrono::steady_clock::now( ) - started;
			return static_cast< std::uint32_t >(
			    std::chrono::duration_cast< std::chrono::microseconds >( duration ).count( ) );
		}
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

		// absolute on Linux, or with a Windows drive letter: as given.
		const bool rooted = !path.empty( ) && path[ 0 ] == '/';
		const bool drive  = path.size( ) > 1 && path[ 1 ] == ':';

		return rooted || drive ? path : ui_folder + path;
	}

	void UiBackend::set_log_sink( log_fn_t sink ) noexcept {
		g_log_sink.store( sink, std::memory_order_relaxed );
	}

	// -- start and stop --

	// at process exit the game may never have shut the client down, and this static goes before the client's own (it
	// was made later). RmlUi is shut down here, while its own static objects still exist.
	UiBackend::~UiBackend( ) {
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

		// how RmlUi draws, and how opaque each document is while it fades.
		m_render->set_device( device );
		m_render->set_fade_source( member_callback< &UiBackend::fade_opacity >, this );

		// where the documents are.
		m_folder = ui_folder ? ui_folder : "";
		if( !m_folder.empty( ) && m_folder.back( ) != '/' )
			m_folder += '/';

		if( !m_rml_started && !start_rml( ) )
			return false;

		// forget the last window and listen to this one.
		m_window = nullptr;

		if( window )
			subscribe_window( window );

		m_attached.store( true, std::memory_order_release );

		return true;
	}

	bool UiBackend::start_rml( ) {
		// what RmlUi asks for the time, files and drawing.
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

		// for the letters the theme's typeface hasn't got: Cyrillic and Greek names.
		Rml::LoadFontFace( "theme/fonts/Inter-Medium.ttf", true );

		// after Initialise, which puts its default in place.
		if( !g_events )
			g_events = new MouseEvents{ };

		Rml::Factory::RegisterEventInstancer( g_events );

		// our own elements.
		register_fit_table_element( );
		register_page_turn_element( );
		register_graph_element( );
		register_icon_button_element( );
		register_keep_in_view_element( );
		register_place_slot_element( );
		register_fold_row_element( );
		register_number_slider_element( );
		register_label_tween_element( );
		register_rank_label_element( );
		register_row_window_element( );
		register_scroll_spy_element( );
		register_focus_field_element( );

		// one context for the screens and one for the HUD, sized by the first frame.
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
		m_folds.start( member_callback< &UiBackend::steady >, this );
		m_glides.start( member_callback< &UiBackend::steady >, this );
		load_toasts( );

		return true;
	}

	void UiBackend::subscribe_window( void* window ) {
		m_window = window;
		os::set_window_icon( window );
		os::subscribe_window_input( window, member_callback< &UiBackend::push_input >, this );
	}

	void UiBackend::detach( ) {
		// no more input, and no frame in progress.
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

		// the models' slots are free again.
		if( m_rml_started ) {
			for( model_t& model : m_models ) {
				free_constructors( model );
				model.m_used.store( false, std::memory_order_relaxed );
				model.m_variable_count.store( 0, std::memory_order_relaxed );
			}

			Rml::Shutdown( );
			m_rml_started = false;
		}

		// what RmlUi owned is gone with it.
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

	void UiBackend::release_device( ) {
		const std::lock_guard frame{ m_frame_mutex };
		m_attached.store( false, std::memory_order_release );

		if( !m_render )
			return;

		// what RmlUi made for the documents, which stay until detach( ).
		if( m_rml_started ) {
			Rml::ReleaseTextures( m_render.get( ) );
			Rml::ReleaseCompiledGeometry( m_render.get( ) );
		}

		// and what is drawn beside them.
		m_world_labels.release( *m_render );
		m_cursor.release( );
		m_recorder.release( );
		m_render->set_device( nullptr );
	}

	// -- one frame --

	// is there any document to draw?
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

		// a load is being traced: what this present showed.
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
			if( opacity >= 1.0f )
				return PresentTrace::covered;

			return static_cast< std::uint16_t >( std::max( opacity, 0.0f ) * 1000.0f );
		}

		return 0;
	}

	bool UiBackend::draw_scene( const screen_frame_t& frame ) {
		if( !m_attached.load( std::memory_order_acquire ) )
			return false;

		const std::unique_lock lock{ m_frame_mutex, std::try_to_lock };
		return lock.owns_lock( ) && m_render && m_render->draw_scene_shapes( frame );
	}

	// the game's frame behind the documents that show it blurred.
	void UiBackend::capture_backdrop( ) {
		m_backdrop_wanted  = false;
		const auto started = std::chrono::steady_clock::now( );
		m_render->capture_backdrop( );
		m_backdrop_us.store( microseconds_since( started ), std::memory_order_relaxed );
	}

	// the still a screen fades in over (p2sr-open="still"), at the frame
	// after it opened. the screens fading out are in it, so they end at
	// once; without a still the screen is opaque at once instead.
	void UiBackend::take_still( ) {
		m_still_wanted     = false;
		const auto started = std::chrono::steady_clock::now( );
		const bool taken   = m_render->capture_still( );
		m_still_us.store( microseconds_since( started ), std::memory_order_relaxed );
		m_fade_now = ui_clock( );

		for( screen_t& screen : m_screens ) {
			if( !screen.m_fading || !screen.m_document )
				continue;

			// the screen that opened: nothing to fade in over without a still.
			const bool opened = screen.m_document == m_still_document;
			if( opened && !taken ) {
				screen.m_fade.settle( 1.0f, m_fade_now );
				end_fade( screen );
			}

			// a screen fading out: the still has it already.
			else if( !opened && !screen.m_open && taken ) {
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

	// the back buffer can change without a Reset we saw (a video mode set before the hook went in), so its
	// real size is read whenever there is something to draw; the arguments are only the fallback.
	bool UiBackend::follow_size( std::int32_t width, std::int32_t height ) {
		// ask the back buffer itself.
		com_ptr< IDirect3DSurface9 > back_buffer;
		D3DSURFACE_DESC              description{ };

		if( SUCCEEDED( m_render->device( )->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) &&
		    SUCCEEDED( back_buffer->GetDesc( &description ) ) ) {
			width  = static_cast< std::int32_t >( description.Width );
			height = static_cast< std::int32_t >( description.Height );
		}

		// lay everything out again for the new size.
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

	// the world drawing shows even with every document hidden. drawn
	// against the scene's depth already, only its picture and labels are left.
	UiBackend::world_frame_t UiBackend::world_frame( ) {
		bool                  in_scene = false;
		const screen_frame_t* lines    = m_screen_lines ? m_screen_lines->present( in_scene ) : nullptr;
		if( !lines )
			return { };

		world_frame_t world{ };
		world.m_labels      = lines->m_labels.data( );
		world.m_label_count = lines->m_label_count;

		if( in_scene )
			world.m_in_scene = lines->m_triangles != 0;
		else {
			world.m_vertices  = lines->m_vertices.data( );
			world.m_triangles = lines->m_triangles;
		}

		return world;
	}

	void UiBackend::update_contexts( ) {
		m_hud_context->Update( );
		m_context->Update( );
	}

	void UiBackend::update_documents( bool toasts, double now ) {
		// the fades first: they decide what is still shown.
		if( m_fading > 0 || m_hud_fading > 0 )
			update_fades( );

		m_folds.advance( );
		m_glides.release( );
		update_contexts( );

		// what came or went is measured now, and laid out again from where it starts.
		if( m_folds.update( ) )
			update_contexts( );

		// a box that changed size with it goes there from the size it had.
		if( m_glides.update( ) )
			update_contexts( );

		// an anchored element that changed size moved: laid out again
		// before drawing, so it never shows a frame out of place.
		if( measure_hud( ) )
			m_hud_context->Update( );

		// the stack follows what it clears; it slides on later frames.
		if( toasts )
			place_toasts( false );

		// until then nothing moves on its own.
		m_update_due = now + std::min( m_context->GetNextUpdateDelay( ), m_hud_context->GetNextUpdateDelay( ) );
		if( m_folds.moving( ) || m_glides.moving( ) || ( toasts && ( m_toast_bottom.moving( ) || m_toast_right.moving( ) ) ) )
			m_update_due = now;
	}

	// the game's picture fades in from the shade over it.
	void UiBackend::fade_shade( ) {
		const double now = ui_clock( );
		m_render->draw_shade( m_shade.opacity( now ) );

		m_shaded = !m_shade.done( now );
	}

	// the picture is copied by the frame that comes next.
	void UiBackend::hold_picture( bool held ) {
		if( held ) {
			m_hold_wanted = true;
			m_holding     = true;
			m_hold.settle( 1.0f, ui_clock( ) );
		}
		else if( m_holding )
			m_hold.start( 0.0f, ui_clock( ) );
	}

	// the held picture over the game's, until it has faded out.
	void UiBackend::draw_held( ) {
		if( std::exchange( m_hold_wanted, false ) )
			m_render->copy_picture( );

		const float opacity = m_hold.opacity( ui_clock( ) );
		m_render->draw_picture( opacity );

		if( opacity > 0.0f )
			return;

		m_holding = false;
		m_render->release_picture( );
	}

	// our pictures over the game's, back to front; true while a screen fades
	// in over a still.
	bool UiBackend::draw_layers( const world_frame_t& world, bool documents ) {
		// before anything of ours is drawn, the back buffer holds only the
		// game's frame.
		if( m_still_wanted )
			take_still( );

		if( m_holding )
			draw_held( );

		if( m_backdrop_wanted )
			capture_backdrop( );

		// while a screen fades in over a still, the still is what is
		// under it: the HUD, the world drawing and the screens closing
		// are in it already, and drawn again they would show twice.
		const bool still = m_still_document && still_frame( );
		if( still )
			m_render->draw_still( );
		else {
			if( world.m_in_scene )
				m_render->composite_scene( );

			m_render->draw_shapes( world.m_vertices, world.m_triangles, 0 );
			m_world_labels.draw( *m_render, world.m_labels, world.m_label_count, m_height );
		}

		// the documents, the HUD under the screens.
		if( documents && !still )
			m_hud_context->Render( );

		if( m_shaded )
			fade_shade( );

		if( documents )
			m_context->Render( );

		return still;
	}

	// the picture a test run asked for, once it is due.
	void UiBackend::save_captures( std::chrono::steady_clock::time_point frame_started ) {
		const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
		const auto             now     = std::chrono::steady_clock::now( );
		const auto             cost_us = std::chrono::duration_cast< std::chrono::microseconds >( now - frame_started ).count( );

		if( !lock.owns_lock( ) || m_captures.empty( ) )
			return;

		// its delay counts from the first frame it is in front.
		capture_t& capture = m_captures.front( );
		if( capture.m_due == std::chrono::steady_clock::time_point{ } )
			capture.m_due = now + capture.m_delay;

		if( now < capture.m_due )
			return;

		// it is due: the picture, UI included.
		save_back_buffer( m_render->device( ), capture.m_path.c_str( ) );

		// what the UI laid out against, next to the image.
		const Rml::Vector2i dimensions = m_context->GetDimensions( );
		char                info[ 160 ]{ };
		std::snprintf( info, sizeof( info ), "back buffer %dx%d, context %dx%d, dp ratio %.3f, ui frame %lld us",
		               m_width, m_height, dimensions.x, dimensions.y, m_context->GetDensityIndependentPixelRatio( ),
		               static_cast< long long >( cost_us ) );
		write_file( capture.m_path + ".txt", std::string( info ) + "\n" );

		// the next one counts from here.
		m_captures.erase( m_captures.begin( ) );
		m_capture_pending.store( !m_captures.empty( ), std::memory_order_release );
	}

	// how opaque the traced screen (trace_presents) was drawn, per mille.
	std::uint16_t UiBackend::draw( std::int32_t width, std::int32_t height, bool& stilled ) {
		if( !m_attached.load( std::memory_order_acquire ) )
			return 0;

		// the fast path: nothing queued and nothing on screen.
		const bool has_commands = m_has_commands.load( std::memory_order_acquire );
		const bool has_world    = m_screen_lines && m_screen_lines->pending( );
		const bool shade_up     = m_shaded || m_holding;
		const bool queued       = has_commands || has_world || !m_input.empty( );
		if( !queued && !shade_up && !visible( ) )
			return 0;

		const std::unique_lock frame{ m_frame_mutex, std::try_to_lock };
		if( !frame.owns_lock( ) || !m_context )
			return 0;

		// the size comes first, so what the commands add is laid out at the real size and dp.
		const bool resized = follow_size( width, height );

		if( has_commands )
			apply_commands( );

		// what the player did, what the models changed and which toasts are due.
		const bool input  = !m_input.empty( ) || m_pointer_pending.load( std::memory_order_acquire );
		const bool toasts = !m_toasts.empty( );
		apply_input( );
		preload_next( has_commands || input, Rml::GetSystemInterface( )->GetElapsedTime( ) );
		const bool dirty = apply_dirty( );
		expire_toasts( );

		// is there anything to draw?
		const world_frame_t world     = world_frame( );
		const bool          documents = visible( );
		if( !documents && world.empty( ) && !m_shaded && !m_holding )
			return 0;

		// only a test run waiting for a capture times the frame.
		const bool timed  = m_capture_pending.load( std::memory_order_acquire );
		const auto before = timed ? std::chrono::steady_clock::now( ) : std::chrono::steady_clock::time_point{ };

		// in a level only the HUD shows, and on most frames nothing in it changed: updating would still walk
		// every element of every shown document. with a screen open everything updates, as a screen's
		// elements may.
		const double rml_now  = Rml::GetSystemInterface( )->GetElapsedTime( );
		const bool   changed  = has_commands || input || dirty || toasts || resized;
		const bool   fading   = m_fading > 0 || m_hud_fading > 0;
		const bool   animated = rml_now >= m_update_due;
		const bool   idle     = !changed && !fading && !animated && !wants_input( );
		if( documents && !idle )
			update_documents( toasts, rml_now );

		// draw it, with the scripted pointer on top.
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
}
