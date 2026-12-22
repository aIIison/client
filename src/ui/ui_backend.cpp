#include "ui_backend.h"

#include "elements/commit_field.h"
#include "files.h"
#include "elements/find_field.h"
#include "render/frame_recorder.h"
#include "elements/graph_element.h"
#include "elements/icon_button.h"
#include "elements/keep_in_view.h"
#include "elements/label_tween.h"
#include "mouse_events.h"
#include "os.h"
#include "elements/place_slot.h"
#include "screen_input.h"
#include "elements/fit_table.h"
#include "elements/row_window.h"
#include "elements/scroll_spy.h"
#include "text.h"
#include "toast_stack.h"
#include "render/ui_image.h"
#include "elements/ui_list.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace p2sr {
	// screen_input.h spells RmlUi's key identifiers without its headers.
	static_assert( ui_key::space == Rml::Input::KI_SPACE && ui_key::digit_0 == Rml::Input::KI_0 &&
	               ui_key::digit_9 == Rml::Input::KI_9 && ui_key::a == Rml::Input::KI_A &&
	               ui_key::v == Rml::Input::KI_V && ui_key::x == Rml::Input::KI_X && ui_key::z == Rml::Input::KI_Z &&
	               ui_key::numpad_0 == Rml::Input::KI_NUMPAD0 && ui_key::numpad_9 == Rml::Input::KI_NUMPAD9 &&
	               ui_key::numpad_enter == Rml::Input::KI_NUMPADENTER && ui_key::tab == Rml::Input::KI_TAB &&
	               ui_key::enter == Rml::Input::KI_RETURN && ui_key::escape == Rml::Input::KI_ESCAPE &&
	               ui_key::page_up == Rml::Input::KI_PRIOR && ui_key::page_down == Rml::Input::KI_NEXT &&
	               ui_key::end == Rml::Input::KI_END && ui_key::home == Rml::Input::KI_HOME &&
	               ui_key::up == Rml::Input::KI_UP && ui_key::down == Rml::Input::KI_DOWN &&
	               ui_key::left == Rml::Input::KI_LEFT && ui_key::right == Rml::Input::KI_RIGHT );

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

		// the toast container, styled by the theme's .toasts and .toast. Its
		// z-index keeps toasts above the screens, which come to the front
		// as they open. Its width is toast_stack::width_dp.
		constexpr const char* toast_rml{
		    "<rml><head><link type=\"text/rcss\" href=\"theme/theme.rcss\"/><link type=\"text/rcss\" "
		    "href=\"theme/components.rcss\"/>"
		    "<style>body { background-color: transparent; pointer-events: none; z-index: 1000; } #toasts { width: "
		    "420dp; } .toast-text { flex: 0 1 auto; }</style></head>"
		    "<body class=\"hud\"><div id=\"toasts\" class=\"toasts\"/></body></rml>" };

		constexpr const char* toast_classes[]{ "toast", "toast success", "toast warning", "toast error" };

		const Rml::Tween toast_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };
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

	bool save_back_buffer( IDirect3DDevice9* device, const char* path ) {
		com_ptr< IDirect3DSurface9 > back_buffer;
		D3DSURFACE_DESC              description{ };
		if( !device || !path || FAILED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) ||
		    FAILED( back_buffer->GetDesc( &description ) ) )
			return false;
		if( description.Format != D3DFMT_X8R8G8B8 && description.Format != D3DFMT_A8R8G8B8 )
			return false;

		// GetRenderTargetData can't read a multisampled surface (the game's
		// back buffer usually is), so it is resolved into a plain target first.
		IDirect3DSurface9*           source = back_buffer.get( );
		com_ptr< IDirect3DSurface9 > resolved;
		if( description.MultiSampleType != D3DMULTISAMPLE_NONE ) {
			if( FAILED( device->CreateRenderTarget( description.Width, description.Height, description.Format,
			                                        D3DMULTISAMPLE_NONE, 0, FALSE, resolved.put( ), nullptr ) ) ||
			    FAILED( device->StretchRect( back_buffer.get( ), nullptr, resolved.get( ), nullptr, D3DTEXF_NONE ) ) )
				return false;
			source = resolved.get( );
		}

		com_ptr< IDirect3DSurface9 > copy;
		D3DLOCKED_RECT               locked{ };
		if( FAILED( device->CreateOffscreenPlainSurface( description.Width, description.Height, description.Format,
		                                                 D3DPOOL_SYSTEMMEM, copy.put( ), nullptr ) ) ||
		    FAILED( device->GetRenderTargetData( source, copy.get( ) ) ) ||
		    FAILED( copy->LockRect( &locked, nullptr, D3DLOCK_READONLY ) ) )
			return false;

		// a name ending in .png gets a PNG; anything else a BMP.
		const std::size_t length = std::strlen( path );
		if( length >= 4 && starts_without_case( path + length - 4, ".png" ) ) {
			const std::string png = encode_png(
			    static_cast< const std::uint8_t* >( locked.pBits ), static_cast< std::int32_t >( description.Width ),
			    static_cast< std::int32_t >( description.Height ), static_cast< std::size_t >( locked.Pitch ) );
			copy->UnlockRect( );
			return !png.empty( ) && write_file( path, png );
		}

		// a top-down 32-bit BMP: 14-byte file header, 40-byte info header.
		const std::uint32_t width  = description.Width;
		const std::uint32_t height = description.Height;
		const std::uint32_t pixels = width * height * 4;
		std::uint8_t        header[ 54 ]{ 'B', 'M' };
		const auto          put = [ &header ]( std::size_t offset, std::uint32_t value ) {
            for( int byte = 0; byte < 4; ++byte )
                header[ offset + byte ] = static_cast< std::uint8_t >( value >> ( byte * 8 ) );
		};
		put( 2, 54 + pixels );
		put( 10, 54 );
		put( 14, 40 );
		put( 18, width );
		put( 22, static_cast< std::uint32_t >( -static_cast< std::int32_t >( height ) ) );
		header[ 26 ] = 1;
		header[ 28 ] = 32;
		put( 34, pixels );

		std::string image( reinterpret_cast< const char* >( header ), sizeof( header ) );
		image.reserve( sizeof( header ) + pixels );
		for( std::uint32_t y = 0; y < height; ++y )
			image.append( static_cast< const char* >( locked.pBits ) + static_cast< std::size_t >( y ) * locked.Pitch,
			              static_cast< std::size_t >( width ) * 4 );
		copy->UnlockRect( );

		return write_file( path, image );
	}

	int rml_key( os::key_t key ) noexcept {
		using os::key_t;
		const int value = static_cast< int >( key );
		if( key >= key_t::a && key <= key_t::z )
			return Rml::Input::KI_A + ( value - static_cast< int >( key_t::a ) );
		if( key >= key_t::digit_0 && key <= key_t::digit_9 )
			return Rml::Input::KI_0 + ( value - static_cast< int >( key_t::digit_0 ) );
		if( key >= key_t::f1 && key <= key_t::f12 )
			return Rml::Input::KI_F1 + ( value - static_cast< int >( key_t::f1 ) );

		switch( key ) {
		case key_t::up:
			return Rml::Input::KI_UP;
		case key_t::down:
			return Rml::Input::KI_DOWN;
		case key_t::left:
			return Rml::Input::KI_LEFT;
		case key_t::right:
			return Rml::Input::KI_RIGHT;
		case key_t::home:
			return Rml::Input::KI_HOME;
		case key_t::end:
			return Rml::Input::KI_END;
		case key_t::page_up:
			return Rml::Input::KI_PRIOR;
		case key_t::page_down:
			return Rml::Input::KI_NEXT;
		case key_t::insert:
			return Rml::Input::KI_INSERT;
		case key_t::delete_key:
			return Rml::Input::KI_DELETE;
		case key_t::backspace:
			return Rml::Input::KI_BACK;
		case key_t::tab:
			return Rml::Input::KI_TAB;
		case key_t::enter:
			return Rml::Input::KI_RETURN;
		case key_t::escape:
			return Rml::Input::KI_ESCAPE;
		case key_t::space:
			return Rml::Input::KI_SPACE;
		case key_t::shift:
			return Rml::Input::KI_LSHIFT;
		case key_t::control:
			return Rml::Input::KI_LCONTROL;
		case key_t::alt:
			return Rml::Input::KI_LMENU;
		case key_t::grave:
			return Rml::Input::KI_OEM_3;
		default:
			return Rml::Input::KI_UNKNOWN;
		}
	}

	bool capture_input( const os::input_event_t& event, ui_capture_t& capture ) noexcept {
		capture = { 0, -1, 0 };
		switch( event.m_kind ) {
		case os::input_kind_t::key_down:
			capture.m_key_identifier = rml_key( event.m_key );
			return capture.m_key_identifier != Rml::Input::KI_UNKNOWN;
		case os::input_kind_t::mouse_down:
			capture.m_button = event.m_button;
			return event.m_button >= 0 && event.m_button <= 4;
		case os::input_kind_t::mouse_wheel:
			// m_wheel is positive away from the user: up.
			capture.m_wheel = event.m_wheel > 0.0f ? -1 : event.m_wheel < 0.0f ? 1 : 0;
			return capture.m_wheel != 0;
		default:
			return false;
		}
	}

	namespace {
		// the first shown element with the id under element, skipping hidden
		// subtrees: rows built by data-for repeat an id, and data-if hides all
		// but one. an element fading out (the theme's .reveal.hidden) counts
		// as hidden already. walks the tree like GetElementById does, without
		// allocating.
		Rml::Element* shown_element( Rml::Element* element, const char* id ) {
			if( !element || !element->IsVisible( ) || element->IsClassSet( ui_capture::hidden_class ) )
				return nullptr;
			if( element->GetId( ) == id )
				return element;

			const int children = element->GetNumChildren( );
			for( int index = 0; index < children; ++index ) {
				if( Rml::Element* found = shown_element( element->GetChild( index ), id ) )
					return found;
			}

			return nullptr;
		}

		// a form control keeps its own value, which its events hand over
		// (a text field's change): raise_event's holds.
		bool keeps_own_value( const Rml::Element* element ) {
			if( !element )
				return false;

			const Rml::String& tag = element->GetTagName( );
			return tag == "input" || tag == "textarea" || tag == "select";
		}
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

		// a command about one HUD element, named by its id.
		bool hud_command( ui_command_t::kind_t kind ) noexcept {
			using kind_t = ui_command_t::kind_t;
			return kind == kind_t::add_hud || kind == kind_t::remove_hud || kind == kind_t::hud_visible ||
			       kind == kind_t::hud_position || kind == kind_t::hud_anchor || kind == kind_t::hud_style;
		}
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

		if( !m_rml_started ) {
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
			m_toast_document = m_context->LoadDocumentFromMemory( toast_rml, "toasts.rml" );
			if( m_toast_document )
				m_toast_document->Show( Rml::ModalFlag::None, Rml::FocusFlag::None );
			m_toast_style = adopt( m_toast_document );
		}

		m_window = nullptr;
		if( window )
			subscribe_window( window );

		m_attached.store( true, std::memory_order_release );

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
				delete static_cast< Rml::DataModelConstructor* >( model.m_handle );
				delete static_cast< Rml::DataModelConstructor* >( model.m_hud_handle );
				model.m_handle     = nullptr;
				model.m_hud_handle = nullptr;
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
			} else if( screen.m_document != m_still_document && !screen.m_open && taken ) {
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

		// the back buffer can change without a Reset we saw (a video mode set
		// before the hook went in), so the real size is read whenever there is
		// something to draw; the arguments are only the fallback. it is read
		// before the commands apply, so a toast or screen they add is laid out
		// at the real size and dp, not the context's first 1280x720.
		{
			com_ptr< IDirect3DSurface9 > back_buffer;
			D3DSURFACE_DESC              description{ };
			if( SUCCEEDED( m_render->device( )->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) &&
			    SUCCEEDED( back_buffer->GetDesc( &description ) ) ) {
				width  = static_cast< std::int32_t >( description.Width );
				height = static_cast< std::int32_t >( description.Height );
			}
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

		if( has_commands ) {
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

		const bool input  = !m_input.empty( ) || m_pointer_pending.load( std::memory_order_acquire );
		const bool toasts = !m_toasts.empty( );
		apply_input( );
		preload_next( has_commands || input, Rml::GetSystemInterface( )->GetElapsedTime( ) );
		const bool dirty = apply_dirty( );
		expire_toasts( );
		// the world drawing shows even with every document hidden: drawn
		// against the scene's depth already (in_scene), only its picture and
		// labels are left.
		bool                  in_scene       = false;
		const screen_frame_t* lines          = m_screen_lines ? m_screen_lines->present( in_scene ) : nullptr;
		const shape_vertex_t* triangles      = lines && !in_scene ? lines->m_vertices.data( ) : nullptr;
		const std::size_t     triangle_count = triangles ? lines->m_triangles : 0;
		const screen_label_t* labels         = lines ? lines->m_labels.data( ) : nullptr;
		const std::size_t     label_count    = lines ? lines->m_label_count : 0;
		const bool            scene          = in_scene && lines->m_triangles != 0;
		const bool            documents      = visible( );
		if( !documents && triangle_count == 0 && label_count == 0 && !scene )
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
		const bool   idle    = !has_commands && !input && !dirty && !toasts && !resized && m_fading == 0 &&
		                  m_hud_fading == 0 && m_open_screens.load( std::memory_order_relaxed ) == 0 &&
		                  rml_now < m_update_due;
		if( documents && !idle ) {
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
			m_update_due = rml_now + std::min( m_context->GetNextUpdateDelay( ), m_hud_context->GetNextUpdateDelay( ) );
		}
		std::uint16_t covered = 0;
		if( m_render->begin_frame( width, height ) ) {
			// before anything of ours is drawn, the back buffer holds only the
			// game's frame.
			if( m_still_wanted )
				take_still( );
			if( m_backdrop_wanted ) {
				m_backdrop_wanted  = false;
				const auto started = std::chrono::steady_clock::now( );
				m_render->capture_backdrop( );
				const auto duration = std::chrono::duration_cast< std::chrono::microseconds >(
				                          std::chrono::steady_clock::now( ) - started )
				                          .count( );
				m_backdrop_us.store( static_cast< std::uint32_t >( duration ), std::memory_order_relaxed );
			}
			// while a screen fades in over a still, the still is what is
			// under it: the HUD, the world drawing and the screens closing
			// are in it already, and drawn again they would show twice.
			const bool still = m_still_document && still_frame( );
			if( still ) {
				m_render->draw_still( );
			} else {
				if( scene )
					m_render->composite_scene( );
				m_render->draw_shapes( triangles, triangle_count, 0 );
				m_world_labels.draw( *m_render, labels, label_count, height );
			}
			if( documents ) {
				if( !still )
					m_hud_context->Render( );
				m_context->Render( );
			}
			m_render->end_frame( );
			if( m_test_pointer.shown( ) )
				m_cursor.draw( m_render->device( ), m_test_pointer.x( ), m_test_pointer.y( ), m_test_pointer.down( ),
				               height );
			covered = documents && m_present_trace.armed( ) ? traced_screen_opacity( ) : 0;
			stilled = still;
		}

		if( timed ) {
			const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
			const auto             now = std::chrono::steady_clock::now( );
			const auto cost_us = std::chrono::duration_cast< std::chrono::microseconds >( now - before ).count( );
			if( lock.owns_lock( ) && !m_captures.empty( ) &&
			    m_captures.front( ).m_due == std::chrono::steady_clock::time_point{ } )
				m_captures.front( ).m_due = now + m_captures.front( ).m_delay;
			if( lock.owns_lock( ) && !m_captures.empty( ) && now >= m_captures.front( ).m_due ) {
				save_back_buffer( m_render->device( ), m_captures.front( ).m_path.c_str( ) );

				// what the UI laid out against, next to the image.
				const Rml::Vector2i dimensions = m_context->GetDimensions( );
				char                info[ 160 ]{ };
				std::snprintf( info, sizeof( info ),
				               "back buffer %dx%d, context %dx%d, dp ratio %.3f, ui frame %lld us", width, height,
				               dimensions.x, dimensions.y, m_context->GetDensityIndependentPixelRatio( ),
				               static_cast< long long >( cost_us ) );
				write_file( m_captures.front( ).m_path + ".txt", std::string( info ) + "\n" );
				m_captures.erase( m_captures.begin( ) );
				m_capture_pending.store( !m_captures.empty( ), std::memory_order_release );
			}
		}

		return covered;
	}

	// --- screen fades ---
	// a fading screen's document carries the render interface's fade filter:
	// RmlUi draws it into a layer, which is composited with the screen's
	// opacity of the moment. nothing is restyled or rebuilt while it fades,
	// and a screen that isn't fading carries no filter and costs nothing.
	namespace {
		class FadeFilter final : public Rml::Filter {
		public:
			Rml::CompiledFilter CompileFilter( Rml::Element* element ) const override {
				return element->GetRenderManager( )->CompileFilter(
				    D3d9RenderInterface::fade_filter,
				    Rml::Dictionary{ { "document", Rml::Variant( static_cast< void* >( element ) ) } } );
			}
		};

		class FadeFilterInstancer final : public Rml::FilterInstancer {
		public:
			Rml::SharedPtr< Rml::Filter > InstanceFilter( const Rml::String&,
			                                              const Rml::PropertyDictionary& ) override {
				static const Rml::SharedPtr< Rml::Filter > filter = std::make_shared< FadeFilter >( );
				return filter;
			}
		};

		// the filter property, made once.
		const Rml::Property& fade_property( ) {
			static FadeFilterInstancer instancer;
			static const Rml::Property property{
			    Rml::FiltersPtr{ std::make_shared< const Rml::FilterDeclarationList >( Rml::FilterDeclarationList{
			        { { D3d9RenderInterface::fade_filter, &instancer, {} } }, D3d9RenderInterface::fade_filter } ) },
			    Rml::Unit::FILTER };

			return property;
		}
	}

	// input: a screen takes it the moment it opens, even while it fades in,
	// and is closed the moment it closes: RmlUi hides it, so its hide
	// handlers run and focus moves on as before. only then is it drawn
	// again to fade out, out of the mouse's reach. this is all the input
	// handling fades add.
	//
	// pages of one screen (Settings' categories: the body's screen-group
	// attribute) cross over in place: the page that closes stays as
	// it is underneath while the one that opens fades in over it, so nothing
	// behind them shows through. switching back to a page that is still whole
	// underneath fades out the pages over it instead.
	void UiBackend::show_screen( screen_t& screen ) {
		// the pages as they are on screen now: Show brings the document up to
		// date at once, tens of milliseconds for a big page, and a page held
		// at what it reached after that would have faded part way already,
		// showing what is behind. the hold starts after it.
		const double before = ui_clock( );
		screen.m_document->Show( );
		screen.m_open     = true;
		m_backdrop_wanted = true;
		m_sounds.request( ui_sound_t::open, ui_clock( ) );

		const double      now   = ui_clock( );
		const Rml::String group = screen.m_document->GetAttribute< Rml::String >( "screen-group", "" );
		const bool        whole = screen.m_fading && screen.m_fade.opacity( before ) >= 1.0f;
		for( screen_t& other : m_screens ) {
			if( group.empty( ) || &other == &screen || other.m_open || !other.m_fading || !other.m_document ||
			    other.m_document->GetAttribute< Rml::String >( "screen-group", "" ) != group )
				continue;

			if( whole ) {
				other.m_document->PullToFront( );
				other.m_fade.start( 0.0f, now );
			} else {
				other.m_fade.hold( other.m_fade.opacity( before ), now );
			}
		}
		route_pointer( );
		// a document whose body says p2sr-open="instant" (the boot screen)
		// is fully opaque on the frame it opens. one that says "still" (the
		// loading screen) fades in over a still of the frame that was
		// on screen when it opened, since the frames under it then aren't
		// the game's (a load's first ones show the stock loading screen): the still is taken at the next draw, before
		// anything of ours. without one it opens as "instant" does. both fade out.
		const Rml::String open = screen.m_document->GetAttribute< Rml::String >( "p2sr-open", "" );
		if( open == "still" ) {
			m_still_document = screen.m_document;
			m_still_wanted   = true;
		}
		if( open != "instant" ) {
			start_fade( screen, 1.0f );
			return;
		}

		m_fade_now = ui_clock( );
		screen.m_fade.settle( 1.0f, m_fade_now );
		if( screen.m_fading )
			end_fade( screen );
	}

	void UiBackend::hide_screen( screen_t& screen ) {
		// RmlUi gives the focus to the screen behind and pulls that one to the
		// front, over the screen that has yet to fade out.
		const Rml::Element* focused = m_context->GetFocusElement( );
		screen.m_document->Hide( );
		if( m_context->GetFocusElement( ) != focused )
			screen.m_document->PullToFront( );
		screen.m_open = false;
		m_sounds.request( ui_sound_t::close, ui_clock( ) );
		screen.m_document->SetProperty( Rml::PropertyId::Visibility, Rml::Property( Rml::Style::Visibility::Visible ) );
		route_pointer( );
		start_fade( screen, 0.0f );
	}

	// a screen going away: out of the open count and the fades, its
	// document closed (RmlUi unloads it at its next update).
	void UiBackend::drop_screen( screen_t& screen ) {
		if( screen.m_open )
			m_open_screens.fetch_sub( 1, std::memory_order_relaxed );
		if( screen.m_fading )
			--m_fading;
		if( screen.m_document )
			screen.m_document->Close( );
		screen.m_document = nullptr;
		screen.m_open     = false;
		screen.m_fading   = false;
	}

	// the pointer reaches only the top open screen. a screen under
	// another (the main menu under Settings) shows around it, and a click
	// there would focus it, which pulls it in front of the open screen
	// with no fade: the screen on top would seem gone, though still open,
	// drawn and taking the keys. a closing screen takes none either.
	//
	// a drawer over another screen (the Session settings panel over the
	// pause menu) says so with a pass-under attribute on its body:
	// its own body takes no pointer (its RCSS), and the open screen under it
	// takes the pointer too, so a click beside the drawer acts there at once.
	void UiBackend::route_pointer( ) {
		const screen_t* top   = top_screen( );
		const screen_t* under = top && top->m_document->HasAttribute( "pass-under" ) ? top_screen( top ) : nullptr;
		// pointer-events is inherited: setting it, even to the value it has,
		// restyles every element of the document, and a hidden one updates
		// in full on its next frame. Only a change is made.
		for( screen_t& screen : m_screens ) {
			if( !screen.m_document )
				continue;
			const bool takes   = &screen == top || &screen == under;
			const bool blocked = screen.m_document->GetLocalProperty( Rml::PropertyId::PointerEvents ) != nullptr;
			if( takes && blocked )
				screen.m_document->RemoveProperty( Rml::PropertyId::PointerEvents );
			else if( !takes && !blocked )
				screen.m_document->SetProperty( Rml::PropertyId::PointerEvents,
				                                Rml::Property( Rml::Style::PointerEvents::None ) );
		}
	}

	// the open screen in front of the others, or of the ones behind below;
	// null with none open.
	UiBackend::screen_t* UiBackend::top_screen( const screen_t* below ) {
		bool passed = below == nullptr;
		for( int index = m_context->GetNumDocuments( ) - 1; index >= 0; --index ) {
			const Rml::ElementDocument* document = m_context->GetDocument( index );
			for( screen_t& screen : m_screens ) {
				if( !screen.m_open || screen.m_document != document )
					continue;
				if( passed )
					return &screen;
				passed = &screen == below;
			}
		}

		return nullptr;
	}

	void UiBackend::start_fade( screen_t& screen, float target ) {
		m_fade_now = ui_clock( );
		screen.m_fade.start( target, m_fade_now );
		if( screen.m_fading )
			return;

		screen.m_document->SetProperty( Rml::PropertyId::Filter, fade_property( ) );
		screen.m_fading = true;
		++m_fading;
	}

	// the filter goes, and a closed screen is hidden.
	void UiBackend::end_fade( screen_t& screen ) {
		screen.m_document->RemoveProperty( Rml::PropertyId::Filter );
		if( !screen.m_open ) {
			screen.m_document->SetProperty( Rml::PropertyId::Visibility,
			                                Rml::Property( Rml::Style::Visibility::Hidden ) );
			screen.m_fade.settle( 0.0f, m_fade_now );
		}
		screen.m_fading = false;
		--m_fading;
	}

	// once a frame while a screen fades: the time its opacity is read at,
	// and the fades that are done end.
	void UiBackend::update_fades( ) {
		m_fade_now         = ui_clock( );
		const bool screens = m_fading > 0;
		for( screen_t& screen : m_screens ) {
			if( screen.m_fading && screen.m_fade.done( m_fade_now ) )
				end_fade( screen );
		}
		for( hud_t& element : m_hud ) {
			if( !element.m_fading )
				continue;

			if( element.m_fade.done( m_fade_now ) && element.m_scale.done( m_fade_now ) &&
			    element.m_opacity.done( m_fade_now ) )
				end_fade( element );
			else if( !element.m_scale.done( m_fade_now ) )
				scale_hud( element );
		}

		// the last screen has faded out: the blurred game frame goes
		// with it, not before, so a closing pause menu keeps its blur.
		if( screens && m_fading == 0 && m_open_screens.load( std::memory_order_relaxed ) == 0 ) {
			m_render->release_backdrop( );
			m_backdrop_wanted = false;
		}
	}

	float UiBackend::fade_opacity( const void* document ) const noexcept {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_document == document )
				return screen.m_fade.opacity( m_fade_now );
		}
		for( const hud_t& element : m_hud ) {
			if( element.m_document == document )
				return element.m_fade.opacity( m_fade_now ) * element.m_opacity.opacity( m_fade_now );
		}

		return 1.0f;
	}

	// a HUD element fades like a screen: shown at once and faded in,
	// or faded out and only then hidden. while the HUD is hidden there is
	// nothing to see, so it changes at once. the same state again changes
	// nothing.
	void UiBackend::show_hud( hud_t& element, bool visible ) {
		if( visible == element.m_visible )
			return;

		element.m_visible = visible;
		m_fade_now        = ui_clock( );
		if( visible )
			element.m_document->Show( Rml::ModalFlag::None, Rml::FocusFlag::None );
		if( !m_hud_visible.load( std::memory_order_relaxed ) ) {
			element.m_fade.settle( visible ? 1.0f : 0.0f, m_fade_now );
			if( element.m_fading )
				end_fade( element );
			else if( !visible )
				element.m_document->Hide( );
			return;
		}

		element.m_fade.start( visible ? 1.0f : 0.0f, m_fade_now );
		start_fade( element, true );
	}

	// set_hud_element_style: the panel switches by a class on the
	// body, whose change the theme's .hud-panel rule fades; the scale and the
	// opacity tween here, from where they are, and change at once when
	// nothing shows (the HUD hidden, or the element hidden and not fading).
	// the same style again changes nothing.
	void UiBackend::style_hud( hud_t& element, float scale, float opacity, bool panel ) {
		if( panel != element.m_panel ) {
			element.m_panel = panel;
			element.m_document->SetClass( "hud-bare", !panel );
		}
		if( scale == element.m_scale.m_to && opacity == element.m_opacity.m_to )
			return;

		// hud_size( ) reports the scaled size.
		m_sizes_stale = m_sizes_stale || scale != element.m_scale.m_to;
		m_fade_now    = ui_clock( );
		if( !m_hud_visible.load( std::memory_order_relaxed ) || ( !element.m_visible && !element.m_fading ) ) {
			element.m_scale.settle( scale, m_fade_now );
			element.m_opacity.settle( opacity, m_fade_now );
			if( element.m_fading )
				end_fade( element );
			scale_hud( element );
			filter_hud( element, opacity < 1.0f );
			return;
		}

		// the filter only while the opacity moves or stays below 1.
		const bool filter = opacity != element.m_opacity.m_to || opacity < 1.0f;
		if( scale != element.m_scale.m_to )
			element.m_scale.tween( scale, m_fade_now );
		if( opacity != element.m_opacity.m_to )
			element.m_opacity.tween( opacity, m_fade_now );
		start_fade( element, filter );
	}

	// counted in m_hud_fading until the fade and the style's tweens are done.
	void UiBackend::start_fade( hud_t& element, bool filter ) {
		if( filter )
			filter_hud( element, true );
		if( element.m_fading )
			return;

		element.m_fading = true;
		++m_hud_fading;
	}

	// the fade and the tweens settle where they were going: the transform
	// stays only for a scale other than 1, the filter for an opacity below
	// 1, and a hidden element is hidden.
	void UiBackend::end_fade( hud_t& element ) {
		element.m_fade.settle( element.m_fade.m_to, m_fade_now );
		element.m_scale.settle( element.m_scale.m_to, m_fade_now );
		element.m_opacity.settle( element.m_opacity.m_to, m_fade_now );
		scale_hud( element );
		filter_hud( element, element.m_opacity.m_to < 1.0f );
		if( !element.m_visible )
			element.m_document->Hide( );
		element.m_fading = false;
		--m_hud_fading;
	}

	void UiBackend::filter_hud( hud_t& element, bool filter ) const {
		if( filter == element.m_filtered )
			return;

		element.m_filtered = filter;
		if( filter )
			element.m_document->SetProperty( Rml::PropertyId::Filter, fade_property( ) );
		else
			element.m_document->RemoveProperty( Rml::PropertyId::Filter );
	}

	// the scale of the moment about the element's anchor point, which sits
	// at the anchor's share of its measured content from the document's
	// corner (top-left elements need no measuring). Layout ignores the
	// transform, so the content is measured and placed at its own size and
	// the anchor point stays where it was put. at 1 the transform goes.
	void UiBackend::scale_hud( hud_t& element ) const {
		const float scale = element.m_scale.opacity( m_fade_now );
		if( scale == 1.0f ) {
			if( element.m_scaled ) {
				element.m_document->RemoveProperty( Rml::PropertyId::Transform );
				element.m_document->RemoveProperty( Rml::PropertyId::TransformOriginX );
				element.m_document->RemoveProperty( Rml::PropertyId::TransformOriginY );
				element.m_scaled = false;
			}
			return;
		}

		element.m_document->SetProperty( Rml::PropertyId::TransformOriginX,
		                                 Rml::Property( element.m_anchor_x * element.m_width, Rml::Unit::PX ) );
		element.m_document->SetProperty( Rml::PropertyId::TransformOriginY,
		                                 Rml::Property( element.m_anchor_y * element.m_height, Rml::Unit::PX ) );
		element.m_document->SetProperty( Rml::PropertyId::Transform,
		                                 Rml::Transform::MakeProperty( { Rml::Transforms::Scale2D( scale ) } ) );
		element.m_scaled = true;
	}

	void UiBackend::place_hud( hud_t& element ) const {
		element.m_document->SetProperty( "position", "absolute" );
		element.m_placed_width  = m_width;
		element.m_placed_height = m_height;
		// a scaled element's anchor point moved with the anchor or the size.
		if( element.m_scaled )
			scale_hud( element );
		// top-left anchored, as every element was before anchors: shares of
		// the screen, which RmlUi keeps right through any resize itself.
		if( element.m_anchor_x == 0.0f && element.m_anchor_y == 0.0f ) {
			element.m_document->SetProperty( "left", Rml::ToString( element.m_x * 100.0f ) + "%" );
			element.m_document->SetProperty( "top", Rml::ToString( element.m_y * 100.0f ) + "%" );
			return;
		}

		const float left = element.m_x * static_cast< float >( m_width ) - element.m_anchor_x * element.m_width;
		const float top  = element.m_y * static_cast< float >( m_height ) - element.m_anchor_y * element.m_height;
		element.m_document->SetProperty( "left", Rml::ToString( left ) + "px" );
		element.m_document->SetProperty( "top", Rml::ToString( top ) + "px" );
	}

	// the size of a HUD document's content: its body fills the screen, so
	// what counts is how far its children reach from its corner.
	namespace {
		Rml::Vector2f content_size( Rml::ElementDocument* document ) {
			const Rml::Vector2f origin = document->GetAbsoluteOffset( Rml::BoxArea::Border );
			Rml::Vector2f       extent{ 0.0f, 0.0f };
			for( int index = 0; index < document->GetNumChildren( ); ++index ) {
				Rml::Element*       child  = document->GetChild( index );
				const Rml::Vector2f offset = child->GetAbsoluteOffset( Rml::BoxArea::Border ) - origin;
				const Rml::Vector2f size   = child->GetBox( ).GetSize( Rml::BoxArea::Border );
				extent.x                   = std::max( extent.x, offset.x + size.x );
				extent.y                   = std::max( extent.y, offset.y + size.y );
			}

			return extent;
		}
	}

	// after a layout: anchored elements follow their content's size and the
	// screen's; with a screen open (the HUD editor) every element is
	// measured and published for hud_size( ). top-left elements cost nothing
	// while no screen is open. true when an element moved.
	bool UiBackend::measure_hud( ) {
		const bool publish = m_open_screens.load( std::memory_order_relaxed ) > 0;
		bool       moved{ };
		for( hud_t& element : m_hud ) {
			const bool anchored = element.m_anchor_x != 0.0f || element.m_anchor_y != 0.0f;
			if( !element.m_document || ( !anchored && !publish ) )
				continue;

			const Rml::Vector2f size    = content_size( element.m_document );
			const bool          resized = size.x != element.m_width || size.y != element.m_height;
			element.m_width             = size.x;
			element.m_height            = size.y;
			// an anchored element that changed size while no screen was open
			// is published once one opens: otherwise the editor would read the
			// size from its last session.
			m_sizes_stale = m_sizes_stale || resized;
			if( anchored && ( resized || element.m_placed_width != m_width || element.m_placed_height != m_height ) ) {
				place_hud( element );
				moved = true;
			}
		}
		if( publish && ( m_size_width != m_width || m_size_height != m_height ) )
			m_sizes_stale = true;

		// only on a frame with a screen open, so play never publishes; the
		// game thread may be reading, then it tries again next frame.
		if( publish && m_sizes_stale ) {
			const std::unique_lock lock{ m_size_mutex, std::try_to_lock };
			if( lock.owns_lock( ) ) {
				m_sizes.clear( );
				for( const hud_t& element : m_hud )
					m_sizes.push_back( { element.m_id, element.m_width * element.m_scale.m_to,
					                     element.m_height * element.m_scale.m_to } );
				m_size_width  = m_width;
				m_size_height = m_height;
				m_sizes_stale = false;
			}
		}

		return moved;
	}

	bool UiBackend::hud_size( const char* id, float& width, float& height, float& screen_width,
	                          float& screen_height ) const {
		const std::lock_guard lock{ m_size_mutex };
		for( const hud_size_t& size : m_sizes ) {
			if( size.m_id == id && size.m_width > 0.0f && size.m_height > 0.0f ) {
				width         = size.m_width;
				height        = size.m_height;
				screen_width  = static_cast< float >( m_size_width );
				screen_height = static_cast< float >( m_size_height );
				return true;
			}
		}

		return false;
	}

	void UiBackend::request_capture( const char* path, std::uint32_t delay_ms ) {
		if( !path || !path[ 0 ] )
			return;

		const std::lock_guard lock{ m_command_mutex };
		m_captures.push_back( { path, std::chrono::milliseconds{ delay_ms } } );
		m_capture_pending.store( true, std::memory_order_release );
	}

	void UiBackend::queue_test_pointer( std::vector< test_pointer_step_t > steps ) {
		const std::lock_guard lock{ m_command_mutex };
		for( test_pointer_step_t& step : steps )
			m_pointer_steps.push_back( std::move( step ) );
		m_pointer_pending.store( true, std::memory_order_release );
	}

	void UiBackend::request_probe( const char* screen, const char* click ) {
		if( !screen || !screen[ 0 ] )
			return;

		ui_command_t probe{ };
		probe.m_kind = ui_command_t::kind_t::probe;
		probe.m_name = screen;
		probe.m_text = click ? click : "";
		queue( std::move( probe ) );
	}

	bool UiBackend::probe_report( std::string& report ) {
		const std::lock_guard lock{ m_command_mutex };
		if( m_probe_report.empty( ) )
			return false;

		report.swap( m_probe_report );
		m_probe_report.clear( );
		return true;
	}

	namespace {
		void clickable_elements( Rml::Element* element, std::vector< Rml::Element* >& found,
		                         const char* attribute = "data-event-click" ) {
			if( !element->IsVisible( ) )
				return;

			if( element->HasAttribute( attribute ) && element->GetBox( ).GetSize( Rml::BoxArea::Border ).x > 0.0f )
				found.push_back( element );
			for( int index = 0; index < element->GetNumChildren( ); ++index )
				clickable_elements( element->GetChild( index ), found, attribute );
		}

		// an element's centre on screen: the layout's centre moved by the
		// element's transforms (a panel at translateY(-50%)). Project maps a
		// screen point into the layout, which for a 2D transform is affine,
		// so three points give the map to invert.
		Rml::Vector2f screen_centre( Rml::Element* element ) {
			const Rml::Vector2f centre = element->GetAbsoluteOffset( Rml::BoxArea::Border ) +
			                             element->GetBox( ).GetSize( Rml::BoxArea::Border ) * 0.5f;
			Rml::Vector2f origin{ 0.0f, 0.0f }, right{ 1.0f, 0.0f }, down{ 0.0f, 1.0f };
			if( !element->Project( origin ) || !element->Project( right ) || !element->Project( down ) )
				return centre;

			const Rml::Vector2f a = right - origin, b = down - origin, d = centre - origin;
			const float         determinant = a.x * b.y - b.x * a.y;
			if( determinant == 0.0f )
				return centre;

			return { ( d.x * b.y - b.x * d.y ) / determinant, ( a.x * d.y - d.x * a.y ) / determinant };
		}
	}

	bool UiBackend::clickable_centre( const char* screen, const char* action, std::size_t nth, float& x, float& y ) {
		const auto open = std::find_if( m_screens.begin( ), m_screens.end( ),
		                                [ & ]( const screen_t& entry ) { return entry.m_id == screen; } );
		if( !m_context || !action || open == m_screens.end( ) || !open->m_open || !open->m_document )
			return false;

		m_context->Update( );
		// spaces don't count: "step(row.id,1)" is "step(row.id, 1)".
		const auto without_spaces = []( std::string text ) {
			text.erase( std::remove( text.begin( ), text.end( ), ' ' ), text.end( ) );
			return text;
		};
		std::string wanted = without_spaces( action );
		// "change:<action>": a text field by its change action instead.
		const bool  change    = wanted.rfind( "change:", 0 ) == 0;
		const char* attribute = change ? "data-event-change" : "data-event-click";
		if( change )
			wanted.erase( 0, 7 );
		// "<action>~<text>": only elements whose content has that text (spaces
		// and case don't count), for list rows that share their action.
		const auto lower = []( std::string value ) {
			std::transform( value.begin( ), value.end( ), value.begin( ),
			                []( unsigned char letter ) { return static_cast< char >( std::tolower( letter ) ); } );
			return value;
		};
		std::string       text;
		const std::size_t tilde = wanted.find( '~' );
		if( tilde != std::string::npos ) {
			text = lower( wanted.substr( tilde + 1 ) );
			wanted.erase( tilde );
		}
		std::vector< Rml::Element* > clickable;
		clickable_elements( open->m_document, clickable, attribute );
		const bool prefix = !wanted.empty( ) && wanted.back( ) == '*';
		for( Rml::Element* element : clickable ) {
			const std::string found = without_spaces( element->GetAttribute< Rml::String >( attribute, "" ) );
			if( prefix ? found.compare( 0, wanted.size( ) - 1, wanted, 0, wanted.size( ) - 1 ) != 0 : found != wanted )
				continue;
			if( !text.empty( ) && lower( without_spaces( element->GetInnerRML( ) ) ).find( text ) == std::string::npos )
				continue;
			if( nth > 0 ) {
				--nth;
				continue;
			}

			const Rml::Vector2f centre = screen_centre( element );
			x                          = centre.x;
			y                          = centre.y;
			return true;
		}

		return false;
	}

	// a test run's look at what clicks reach: the documents shown, top
	// first, then each clickable element of the screen and what the point
	// at its centre hits. render thread, test runs only.
	void UiBackend::probe( const std::string& id, const std::string& click ) {
		std::string report = "[p2sr] ui probe " + id + ": input " + ( wants_input( ) ? "to the UI" : "to the game" ) +
		                     ", " + std::to_string( m_open_screens.load( std::memory_order_relaxed ) ) +
		                     " screens open, backdrop " +
		                     ( m_render->backdrop_ready( ) ? "blurred in " + std::to_string( backdrop_us( ) ) + " us"
		                                                   : std::string( "none" ) ) +
		                     "\n";
		const auto name = [ & ]( const Rml::ElementDocument* document ) -> std::string {
			for( const screen_t& screen : m_screens ) {
				if( screen.m_document == document )
					return screen.m_id + ( screen.m_open ? "" : " (closed)" );
			}
			for( const hud_t& element : m_hud ) {
				if( element.m_document == document )
					return "hud " + element.m_id + ( element.m_visible ? "" : " (hidden)" );
			}

			return document == m_toast_document ? "toasts" : document ? document->GetSourceURL( ) : "nothing";
		};

		m_context->Update( );
		for( int index = m_context->GetNumDocuments( ) - 1; index >= 0; --index ) {
			const Rml::ElementDocument* document = m_context->GetDocument( index );
			if( document->IsVisible( ) )
				report += "[p2sr] ui probe   shown: " + name( document ) + "\n";
		}

		const auto screen = std::find_if( m_screens.begin( ), m_screens.end( ),
		                                  [ & ]( const screen_t& entry ) { return entry.m_id == id; } );
		if( screen == m_screens.end( ) || !screen->m_open || !screen->m_document ) {
			report += "[p2sr] ui probe   " + id + " isn't open\n";
		} else {
			std::vector< Rml::Element* > clickable;
			clickable_elements( screen->m_document, clickable );
			std::size_t   reached{ };
			Rml::Vector2f target{ -1.0f, -1.0f };
			bool          target_reached{ };

			// "wheel <action> <notches>" turns the mouse wheel over that
			// element instead of clicking it: a list scrolls.
			std::string action_wanted = click;
			float       notches{ };
			if( click.rfind( "wheel ", 0 ) == 0 ) {
				const std::size_t last = click.find_last_of( ' ' );
				action_wanted          = click.substr( 6, last > 6 ? last - 6 : 0 );
				notches                = static_cast< float >( std::atof( click.c_str( ) + last + 1 ) );
			}
			for( Rml::Element* element : clickable ) {
				const Rml::Vector2f centre = screen_centre( element );
				Rml::Element*       hit    = m_context->GetElementAtPoint( centre );
				bool                inside{ };
				for( const Rml::Element* parent = hit; parent && !inside; parent = parent->GetParentNode( ) )
					inside = parent == element;
				reached += inside ? 1 : 0;
				const Rml::String action = element->GetAttribute< Rml::String >( "data-event-click", "" );
				report += "[p2sr] ui probe   " + action +
				          ( inside ? ": reached"
				                   : ": blocked by " + name( hit ? hit->GetOwnerDocument( ) : nullptr ) + " " +
				                         ( hit ? hit->GetAddress( ) : "" ) ) +
				          "\n";
				// the first copy of the action the mouse reaches (a list's
				// rows sit in page order, not on screen), else the first.
				if( !target_reached && !action_wanted.empty( ) && action == action_wanted &&
				    ( target.x < 0.0f || inside ) ) {
					target         = centre;
					target_reached = inside;
				}
			}
			report += "[p2sr] ui probe   " + std::to_string( reached ) + " of " + std::to_string( clickable.size( ) ) +
			          " clickable elements reached\n";
			report += probe_text_fields( screen->m_document, click );

			// the element with that action, clicked where the mouse would.
			if( target.x >= 0.0f && notches != 0.0f ) {
				report += "[p2sr] ui probe   turned the wheel over " + action_wanted + "\n";
				m_context->ProcessMouseMove( static_cast< int >( target.x ), static_cast< int >( target.y ), 0 );
				m_context->ProcessMouseWheel( notches, 0 );
			} else if( target.x >= 0.0f ) {
				report += "[p2sr] ui probe   clicked " + click + "\n";
				m_context->ProcessMouseMove( static_cast< int >( target.x ), static_cast< int >( target.y ), 0 );
				m_context->ProcessMouseButtonDown( 0, 0 );
				m_context->ProcessMouseButtonUp( 0, 0 );
			}
		}

		const std::lock_guard lock{ m_command_mutex };
		m_probe_report += report;
	}

	std::vector< std::pair< ui_command_t::kind_t, std::string > > UiBackend::queued_commands( ) {
		std::vector< std::pair< ui_command_t::kind_t, std::string > > commands;
		const std::lock_guard                                         lock{ m_command_mutex };
		for( const ui_command_t& queued : m_commands )
			commands.emplace_back( queued.m_kind, queued.m_name );
		return commands;
	}

	void UiBackend::queue( ui_command_t command ) {
		// the model's events still queued for the game thread are dropped
		// from now on (run_events), whether or not the command fits.
		if( command.m_kind == ui_command_t::kind_t::destroy_model && command.m_model != invalid_model &&
		    command.m_model <= max_models )
			m_models[ command.m_model - 1 ].m_generation.fetch_add( 1, std::memory_order_relaxed );

		{
			const std::lock_guard lock{ m_command_mutex };
			if( m_commands.size( ) >= max_queued_commands ) {
				m_warnings.fetch_add( 1, std::memory_order_relaxed );
				return;
			}
			// a model destroyed before it was ever built (no device yet, or
			// never one, as in the tests): drop what was queued for it and
			// free its slot now, so models that come and go never run out.
			if( command.m_kind == ui_command_t::kind_t::destroy_model ) {
				const auto created =
				    std::find_if( m_commands.begin( ), m_commands.end( ), [ & ]( const ui_command_t& queued ) {
					    return queued.m_kind == ui_command_t::kind_t::create_model && queued.m_model == command.m_model;
				    } );
				if( created != m_commands.end( ) ) {
					m_commands.erase( std::remove_if( created, m_commands.end( ),
					                                  [ & ]( const ui_command_t& queued ) {
						                                  return queued.m_model == command.m_model;
					                                  } ),
					                  m_commands.end( ) );
					m_models[ command.m_model - 1 ].m_variable_count.store( 0, std::memory_order_relaxed );
					m_models[ command.m_model - 1 ].m_used.store( false, std::memory_order_release );
					return;
				}
			}
			// the same for a HUD element removed before it was ever added, so
			// elements that come and go never fill the queue.
			if( command.m_kind == ui_command_t::kind_t::remove_hud ) {
				const auto added =
				    std::find_if( m_commands.begin( ), m_commands.end( ), [ & ]( const ui_command_t& queued ) {
					    return queued.m_kind == ui_command_t::kind_t::add_hud && queued.m_name == command.m_name;
				    } );
				if( added != m_commands.end( ) ) {
					m_commands.erase( std::remove_if( added, m_commands.end( ),
					                                  [ & ]( const ui_command_t& queued ) {
						                                  return hud_command( queued.m_kind ) &&
						                                         queued.m_name == command.m_name;
					                                  } ),
					                  m_commands.end( ) );
					return;
				}
			}
			// the keys held now began before the screen showed.
			if( command.m_kind == ui_command_t::kind_t::open ) {
				m_open_screens.fetch_add( 1, std::memory_order_relaxed );
				m_stale_keys.screen_opened( );
			}
			m_commands.push_back( std::move( command ) );
		}
		m_has_commands.store( true, std::memory_order_release );
	}

	ui_model_t UiBackend::allocate_model( ) noexcept {
		for( std::size_t index = 0; index < max_models; ++index ) {
			bool expected{ };
			if( m_models[ index ].m_used.compare_exchange_strong( expected, true, std::memory_order_acq_rel ) ) {
				m_models[ index ].m_variable_count.store( 0, std::memory_order_relaxed );
				m_models[ index ].m_all_dirty.store( false, std::memory_order_relaxed );
				return static_cast< ui_model_t >( index + 1 );
			}
		}

		return invalid_model;
	}

	bool UiBackend::add_variable( ui_model_t model, const char* name ) noexcept {
		if( model == invalid_model || model > max_models || !name )
			return false;

		model_t&          slot  = m_models[ model - 1 ];
		const std::size_t count = slot.m_variable_count.load( std::memory_order_relaxed );
		const std::size_t size  = std::strlen( name );
		if( count >= max_variables || size == 0 || size >= sizeof( slot.m_variables[ count ].m_name ) )
			return false;

		std::memcpy( slot.m_variables[ count ].m_name, name, size + 1 );
		slot.m_variables[ count ].m_dirty.store( false, std::memory_order_relaxed );
		slot.m_variable_count.store( count + 1, std::memory_order_release );

		return true;
	}

	void UiBackend::mark_dirty( ui_model_t model, const char* name ) noexcept {
		if( model == invalid_model || model > max_models || !name )
			return;

		model_t&          slot  = m_models[ model - 1 ];
		const std::size_t count = slot.m_variable_count.load( std::memory_order_acquire );
		for( std::size_t index = 0; index < count; ++index ) {
			if( std::strcmp( slot.m_variables[ index ].m_name, name ) == 0 ) {
				slot.m_variables[ index ].m_dirty.store( true, std::memory_order_release );
				return;
			}
		}
	}

	void UiBackend::mark_all_dirty( ui_model_t model ) noexcept {
		if( model != invalid_model && model <= max_models )
			m_models[ model - 1 ].m_all_dirty.store( true, std::memory_order_release );
	}

	std::uint32_t UiBackend::model_generation( ui_model_t model ) const noexcept {
		return model != invalid_model && model <= max_models
		           ? m_models[ model - 1 ].m_generation.load( std::memory_order_relaxed )
		           : 0;
	}

	bool UiBackend::raise_event( const ui_event_binding_t& binding, const char* const* arguments, std::size_t count,
	                             bool holds ) noexcept {
		if( !binding.m_callback || binding.m_model == invalid_model || binding.m_model > max_models )
			return false;

		ui_event_t* event = m_events.reserve( );
		if( !event ) {
			m_warnings.fetch_add( 1, std::memory_order_relaxed );
			return false;
		}

		event->m_binding = binding;
		event->m_holds   = holds;
		event->set_arguments( arguments, count );
		// counted before the game thread can see it, so the frame that raised
		// it already holds the model's values back.
		if( holds )
			m_models[ binding.m_model - 1 ].m_held.fetch_add( 1, std::memory_order_relaxed );
		m_events.publish( );

		return true;
	}

	std::size_t UiBackend::run_events( ) {
		std::size_t ran{ };
		while( ui_event_t* event = m_events.front( ) ) {
			const ui_event_binding_t& binding = event->m_binding;
			model_t&                  model   = m_models[ binding.m_model - 1 ];
			if( model.m_generation.load( std::memory_order_relaxed ) == binding.m_generation ) {
				const char*       arguments[ ui_event_t::max_arguments ]{ };
				const std::size_t count = event->arguments( arguments );
				binding.m_callback( binding.m_context, arguments, count );
				++ran;
			}
			// what the callback wrote is seen by the frame that sees the
			// hold end.
			if( event->m_holds )
				model.m_held.fetch_sub( 1, std::memory_order_release );
			m_events.pop( );
		}
		m_sounds.play_pending( );

		return ran;
	}

	bool UiBackend::deliver_shortcut( const os::input_event_t& event ) const {
		const key_listener_fn_t listener = m_shortcut_listener.load( std::memory_order_acquire );
		if( !listener || ( event.m_kind != os::input_kind_t::key_down && event.m_kind != os::input_kind_t::key_up ) )
			return false;

		return listener( m_shortcut_listener_context.load( std::memory_order_relaxed ), rml_key( event.m_key ),
		                 event.m_kind == os::input_kind_t::key_down );
	}

	input_route_t route_input( os::input_kind_t kind, bool wanted ) noexcept {
		if( wanted )
			return input_route_t::queue;
		if( kind == os::input_kind_t::mouse_move )
			return input_route_t::park;

		// a lost focus is rare, and RmlUi forgets the hover with it.
		return kind == os::input_kind_t::focus_lost ? input_route_t::queue : input_route_t::game;
	}

	// the back buffer can differ from the window's client area.
	void UiBackend::to_back_buffer( std::int32_t& x, std::int32_t& y ) const noexcept {
		std::int32_t client_width{ };
		std::int32_t client_height{ };
		if( !os::window_client_size( m_window, client_width, client_height ) || client_width <= 0 ||
		    client_height <= 0 || m_width <= 0 || m_height <= 0 )
			return;

		x = static_cast< std::int32_t >( static_cast< std::int64_t >( x ) * m_width / client_width );
		y = static_cast< std::int32_t >( static_cast< std::int64_t >( y ) * m_height / client_height );
	}

	bool UiBackend::push_input( const os::input_event_t& event ) noexcept {
		// a screen opening or closing right after a press sounds.
		if( event.m_kind == os::input_kind_t::key_down || event.m_kind == os::input_kind_t::mouse_down )
			m_sounds.note_press( ui_clock( ) );
		const bool wanted = wants_input( );
		// a key held since before the open screens showed acts on none of
		// them; it was the UI's to swallow anyway, so the game loses
		// nothing.
		if( m_stale_keys.drop( event ) && wanted )
			return true;
		// with a screen open the shortcut waits for the frame, after any key capture.
		if( !wanted && deliver_shortcut( event ) )
			return true;
		switch( route_input( event.m_kind, wanted ) ) {
		case input_route_t::game:
			return false;
		case input_route_t::park:
			m_parked_pointer.park( event.m_x, event.m_y );
			return false;
		case input_route_t::queue:
			break;
		}
		// the pointer left: a screen that opens later doesn't hover where it was.
		if( event.m_kind == os::input_kind_t::focus_lost )
			m_parked_pointer.clear( );

		// single producer (the window thread), single consumer (the frame).
		if( os::input_event_t* scaled = m_input.reserve( ) ) {
			*scaled = event;
			if( event.m_kind == os::input_kind_t::mouse_move || event.m_kind == os::input_kind_t::mouse_down ||
			    event.m_kind == os::input_kind_t::mouse_up )
				to_back_buffer( scaled->m_x, scaled->m_y );
			m_input.publish( );
		}

		return wanted;
	}

	bool UiBackend::deliver_capture( const os::input_event_t& event ) {
		ui_capture_t capture{ };
		if( !capture_input( event, capture ) )
			return false;

		for( const screen_t& screen : m_screens ) {
			if( !screen.m_open || !screen.m_document )
				continue;

			Rml::Element* element = shown_element( screen.m_document, ui_capture::element_id );
			if( !element )
				continue;

			// a click on the capture's own buttons acts on them.
			if( capture.m_button >= 0 ) {
				for( Rml::Element* hover = m_context->GetHoverElement( ); hover; hover = hover->GetParentNode( ) ) {
					if( hover == element )
						return false;
				}
			}

			// a text field in the capture (the colour picker's, #1416) takes
			// its own keys while it has the focus, and a press outside ends
			// its edit before the capture hears of it.
			Rml::Element* focus = m_context->GetFocusElement( );
			bool          typed = false;
			for( Rml::Element* parent = focus && focus->GetTagName( ) == "input" ? focus : nullptr; parent && !typed;
			     parent               = parent->GetParentNode( ) )
                typed = parent == element;
			if( typed && capture.m_key_identifier != 0 )
				return false;
			if( typed && capture.m_button >= 0 )
				focus->Blur( );

			Rml::Dictionary parameters;
			parameters[ "key_identifier" ] = capture.m_key_identifier;
			parameters[ "button" ]         = capture.m_button;
			parameters[ "wheel" ]          = capture.m_wheel;
			element->DispatchEvent( ui_capture::event, parameters );
			return true;
		}

		return false;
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

	void UiBackend::deliver_input( const os::input_event_t& event ) {
		// a key capture takes presses before RmlUi can act on them, and
		// the shortcuts and a screen's find field before the screens.
		if( deliver_capture( event ) || deliver_shortcut( event ) || find_field::deliver( *m_context, event ) )
			return;

		const int modifiers = static_cast< int >( event.m_modifiers );
		switch( event.m_kind ) {
		case os::input_kind_t::mouse_move:
			m_context->ProcessMouseMove( event.m_x, event.m_y, modifiers );
			break;
		case os::input_kind_t::mouse_down: {
			screen_t* top = top_screen( );
			m_context->ProcessMouseButtonDown( event.m_button, modifiers );
			// a click on nothing (beside a screen that doesn't fill the
			// window) takes the focus off every document; the top screen
			// keeps it, so its keys (Escape) still work. So does a press on
			// the screen under a drawer (pass-under): the press goes
			// on to its element, whose click acts, and the drawer stays in
			// front until its owner closes it.
			const Rml::Element* focus = m_context->GetFocusElement( );
			if( top &&
			    ( !focus || !focus->GetOwnerDocument( ) ||
			      ( focus->GetOwnerDocument( ) != top->m_document && top->m_document->HasAttribute( "pass-under" ) ) ) )
				top->m_document->Focus( );
			break;
		}
		case os::input_kind_t::mouse_up:
			m_context->ProcessMouseButtonUp( event.m_button, modifiers );
			break;
		case os::input_kind_t::mouse_wheel:
			m_context->ProcessMouseWheel( Rml::Vector2f{ 0.0f, -event.m_wheel }, modifiers );
			break;
		case os::input_kind_t::key_down:
			m_context->ProcessKeyDown( static_cast< Rml::Input::KeyIdentifier >( rml_key( event.m_key ) ), modifiers );
			break;
		case os::input_kind_t::key_up:
			m_context->ProcessKeyUp( static_cast< Rml::Input::KeyIdentifier >( rml_key( event.m_key ) ), modifiers );
			break;
		case os::input_kind_t::text:
			m_context->ProcessTextInput( static_cast< Rml::Character >( event.m_character ) );
			break;
		case os::input_kind_t::focus_lost:
			m_context->ProcessMouseLeave( );
			break;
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

	std::string UiBackend::resolve( const std::string& path ) const {
		// documents stay relative to the UI folder for RmlUi; the file
		// interface adds the folder. absolute paths are used as given.
		return path;
	}

	namespace {
		// a value of a model, bound as its kind.
		void bind( Rml::DataModelConstructor& constructor, const ui_command_t& command ) {
			switch( command.m_type ) {
			case ui_value_t::toggle:
				constructor.Bind( command.m_name, static_cast< bool* >( command.m_pointer ) );
				break;
			case ui_value_t::integer:
				constructor.Bind( command.m_name, static_cast< int* >( command.m_pointer ) );
				break;
			case ui_value_t::decimal:
				constructor.Bind( command.m_name, static_cast< float* >( command.m_pointer ) );
				break;
			case ui_value_t::text: {
				const char*       buffer   = static_cast< const char* >( command.m_pointer );
				const std::size_t capacity = command.m_capacity;
				constructor.BindFunc( command.m_name, [ buffer, capacity ]( Rml::Variant& value ) {
					value = Rml::String( buffer, strnlen( buffer, capacity ) );
				} );
				break;
			}
			}
		}

	}

	void UiBackend::apply( ui_command_t& command ) {
		using kind_t = ui_command_t::kind_t;
		// a model's constructors: the screens' context's and the HUD's.
		const auto constructors = []( const model_t& model ) {
			return std::array< Rml::DataModelConstructor*, 2 >{
			    static_cast< Rml::DataModelConstructor* >( model.m_handle ),
			    static_cast< Rml::DataModelConstructor* >( model.m_hud_handle ) };
		};
		switch( command.m_kind ) {
		case kind_t::add_screen:
			put_screen( m_screens,
			            screen_t{ command.m_name, resolve( command.m_text ), nullptr, false, nullptr, { }, false },
			            [ this ]( screen_t& old ) { drop_screen( old ); } );
			break;
		case kind_t::remove_screen:
			erase_screen( m_screens, command.m_name, [ this ]( screen_t& old ) { drop_screen( old ); } );
			route_pointer( );
			break;
		case kind_t::preload:
			m_preload.push_back( command.m_name );
			break;
		case kind_t::open:
			for( screen_t& screen : m_screens ) {
				if( screen.m_id != command.m_name )
					continue;

				load( screen );
				if( screen.m_document && !screen.m_open ) {
					show_screen( screen );
					return;
				}
				break;
			}
			// unknown or unloadable: undo the optimistic count.
			m_open_screens.fetch_sub( 1, std::memory_order_relaxed );
			break;
		case kind_t::close:
			for( screen_t& screen : m_screens ) {
				if( screen.m_id == command.m_name && screen.m_open ) {
					hide_screen( screen );
					m_open_screens.fetch_sub( 1, std::memory_order_relaxed );
				}
			}
			break;
		case kind_t::close_all:
			for( screen_t& screen : m_screens ) {
				if( screen.m_open )
					hide_screen( screen );
			}
			m_open_screens.store( 0, std::memory_order_relaxed );
			break;
		case kind_t::create_model: {
			// in both contexts, so a HUD element and a screen can share it
			// (the chat feed and the chat box, a mod's element and screen).
			model_t& model       = m_models[ command.m_model - 1 ];
			auto*    constructor = new Rml::DataModelConstructor{ m_context->CreateDataModel( command.m_name ) };
			auto*    hud         = new Rml::DataModelConstructor{ m_hud_context->CreateDataModel( command.m_name ) };
			if( !*constructor || !*hud ) {
				if( *constructor )
					m_context->RemoveDataModel( command.m_name );
				if( *hud )
					m_hud_context->RemoveDataModel( command.m_name );
				delete constructor;
				delete hud;
				model.m_used.store( false, std::memory_order_release );
				break;
			}
			model.m_name       = command.m_name;
			model.m_handle     = constructor;
			model.m_hud_handle = hud;
			break;
		}
		case kind_t::destroy_model: {
			model_t& model = m_models[ command.m_model - 1 ];
			delete static_cast< Rml::DataModelConstructor* >( model.m_handle );
			delete static_cast< Rml::DataModelConstructor* >( model.m_hud_handle );
			model.m_handle     = nullptr;
			model.m_hud_handle = nullptr;
			m_context->RemoveDataModel( model.m_name );
			m_hud_context->RemoveDataModel( model.m_name );
			model.m_lists.clear( );
			model.m_variable_count.store( 0, std::memory_order_relaxed );
			model.m_used.store( false, std::memory_order_release );
			break;
		}
		case kind_t::bind:
			for( Rml::DataModelConstructor* constructor : constructors( m_models[ command.m_model - 1 ] ) ) {
				if( constructor )
					bind( *constructor, command );
			}
			break;
		case kind_t::bind_list: {
			model_t& model = m_models[ command.m_model - 1 ];
			if( !model.m_handle )
				break;

			auto list = std::make_shared< UiListDefinition >( command.m_pointer, command.m_row_size,
			                                                  command.m_row_count );
			for( const ui_command_t::field_t& field : command.m_fields )
				list->m_row.m_members.push_back(
				    { field.m_name, field.m_offset,
				      std::make_unique< UiFieldDefinition >( field.m_type, field.m_capacity ) } );
			bool bound = false;
			for( Rml::DataModelConstructor* constructor : constructors( model ) )
				bound = constructor->BindCustomDataVariable( command.m_name,
				                                             Rml::DataVariable( list.get( ), list.get( ) ) ) ||
				        bound;
			if( bound )
				model.m_lists.push_back( std::move( list ) );
			break;
		}
		case kind_t::bind_event: {
			model_t& model = m_models[ command.m_model - 1 ];
			if( !model.m_handle )
				break;

			// RmlUi calls this where it handles input; the callback runs on
			// the game thread (raise_event).
			const ui_event_binding_t binding{ command.m_event, command.m_pointer, command.m_model,
			                                  command.m_generation };
			for( Rml::DataModelConstructor* constructor : constructors( model ) ) {
				constructor->BindEventCallback(
				    command.m_name,
				    [ this, binding ]( Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& arguments ) {
					    std::array< Rml::String, ui_event_t::max_arguments > texts;
					    const char*                                          pointers[ ui_event_t::max_arguments ]{ };
					    const std::size_t count = std::min( arguments.size( ), ui_event_t::max_arguments );
					    for( std::size_t index = 0; index < count; ++index ) {
						    texts[ index ]    = arguments[ index ].Get< Rml::String >( );
						    pointers[ index ] = texts[ index ].c_str( );
					    }
					    raise_event( binding, pointers, count, keeps_own_value( event.GetTargetElement( ) ) );
				    } );
			}
			break;
		}
		case kind_t::toast:
			show_toast( command.m_text, command.m_value );
			break;
		case kind_t::add_hud: {
			hud_t element{ command.m_name, resolve( command.m_text ), nullptr, true, 0.0f, 0.0f, nullptr };
			element.m_document = m_hud_context->LoadDocument( element.m_path );
			element.m_style    = adopt( element.m_document );
			const double now   = ui_clock( );
			element.m_fade.settle( 1.0f, now );
			element.m_scale.settle( 1.0f, now );
			element.m_opacity.settle( 1.0f, now );
			// a HUD element only shows things (the HUD editor finds the one
			// under the pointer itself). its body fills the window, and a
			// click it took would focus it and pull it in front of the
			// screens.
			if( element.m_document ) {
				element.m_document->SetProperty( Rml::PropertyId::PointerEvents,
				                                 Rml::Property( Rml::Style::PointerEvents::None ) );
				element.m_document->Show( Rml::ModalFlag::None, Rml::FocusFlag::None );
			}
			m_hud.push_back( std::move( element ) );
			break;
		}
		case kind_t::remove_hud:
			for( auto it = m_hud.begin( ); it != m_hud.end( ); ++it ) {
				if( it->m_id != command.m_name )
					continue;

				if( it->m_document )
					it->m_document->Close( );
				if( it->m_fading )
					--m_hud_fading;
				m_hud.erase( it );
				m_sizes_stale = true;
				break;
			}
			break;
		case kind_t::hud_visible:
			for( hud_t& element : m_hud ) {
				if( element.m_id == command.m_name && element.m_document )
					show_hud( element, command.m_value != 0 );
			}
			break;
		case kind_t::hud_position:
			for( hud_t& element : m_hud ) {
				if( element.m_id != command.m_name || !element.m_document )
					continue;

				element.m_x = command.m_x;
				element.m_y = command.m_y;
				place_hud( element );
			}
			break;
		case kind_t::hud_anchor:
			for( hud_t& element : m_hud ) {
				if( element.m_id != command.m_name || !element.m_document )
					continue;

				element.m_anchor_x = command.m_x;
				element.m_anchor_y = command.m_y;
				place_hud( element );
			}
			break;
		case kind_t::hud_style:
			for( hud_t& element : m_hud ) {
				if( element.m_id == command.m_name && element.m_document )
					style_hud( element, command.m_x, command.m_y, command.m_value != 0 );
			}
			break;
		case kind_t::add_stylesheet: {
			// a file that won't load or parse was logged by RmlUi; the
			// documents keep what they had.
			style_t sheet = Rml::Factory::InstanceStyleSheetFile( command.m_text );
			if( !sheet )
				break;

			const auto same =
			    std::find_if( m_stylesheets.begin( ), m_stylesheets.end( ),
			                  [ & ]( const stylesheet_t& added ) { return added.m_id == command.m_name; } );
			if( same != m_stylesheets.end( ) )
				same->m_sheet = std::move( sheet );
			else
				m_stylesheets.push_back( { command.m_name, std::move( sheet ) } );
			restyle_all( );
			break;
		}
		case kind_t::remove_stylesheet: {
			const auto same =
			    std::find_if( m_stylesheets.begin( ), m_stylesheets.end( ),
			                  [ & ]( const stylesheet_t& added ) { return added.m_id == command.m_name; } );
			if( same == m_stylesheets.end( ) )
				break;

			m_stylesheets.erase( same );
			restyle_all( );
			break;
		}
		case kind_t::add_font:
			// m_value 1: a fallback face, for the characters no other face has.
			Rml::LoadFontFace( command.m_text, command.m_value != 0 );
			break;
		case kind_t::probe:
			probe( command.m_name, command.m_text );
			break;
		case kind_t::release_image:
			Rml::ReleaseTexture( command.m_text );
			break;
		}
	}

	// a screen's document loads the first time it opens and stays loaded,
	// hidden, once it closes (RmlUi leaves hidden documents alone).
	void UiBackend::load( screen_t& screen ) {
		if( screen.m_document )
			return;

		screen.m_document = m_context->LoadDocument( screen.m_path );
		// its screen's id, so a document added as several screens (the game
		// options pages) can style each one: body[p2sr-screen=...].
		if( screen.m_document )
			screen.m_document->SetAttribute( "p2sr-screen", screen.m_id );
		screen.m_style = adopt( screen.m_document );
		watch_commit_fields( screen.m_document );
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

	UiBackend::style_t UiBackend::adopt( Rml::ElementDocument* document ) const {
		if( !document )
			return nullptr;

		auto own = std::make_shared< Rml::StyleSheetContainer >( );
		if( const Rml::StyleSheetContainer* style = document->GetStyleSheetContainer( ) )
			own->MergeStyleSheetContainer( *style );
		if( !m_stylesheets.empty( ) )
			restyle( document, own );

		return own;
	}

	void UiBackend::restyle( Rml::ElementDocument* document, const style_t& own ) const {
		if( !document || !own )
			return;

		// the added stylesheets come after the document's own, so they win
		// over the theme at equal specificity.
		style_t style = own;
		for( const stylesheet_t& sheet : m_stylesheets )
			style = style->CombineStyleSheetContainer( *sheet.m_sheet );
		document->SetStyleSheetContainer( std::move( style ) );
	}

	void UiBackend::restyle_all( ) const {
		for( const screen_t& screen : m_screens )
			restyle( screen.m_document, screen.m_style );
		for( const hud_t& element : m_hud )
			restyle( element.m_document, element.m_style );
		restyle( m_toast_document, m_toast_style );
	}

	void UiBackend::show_toast( const std::string& text, std::int32_t kind ) {
		Rml::Element* container = m_toast_document ? m_toast_document->GetElementById( "toasts" ) : nullptr;
		if( !container )
			return;

		const int index = kind >= 0 && kind < 4 ? kind : 0;
		if( index == static_cast< int >( p2sr::toast_t::success ) )
			m_sounds.request( ui_sound_t::success, ui_clock( ) );
		else if( index == static_cast< int >( p2sr::toast_t::error ) )
			m_sounds.request( ui_sound_t::error, ui_clock( ) );
		// a fourth makes the oldest one still showing leave.
		const double now   = Rml::GetSystemInterface( )->GetElapsedTime( );
		std::size_t  shown = 0;
		for( const toast_t& shown_toast : m_toasts )
			shown += shown_toast.m_leaving ? 0 : 1;
		for( toast_t& old : m_toasts ) {
			if( shown < toast_stack::max_shown )
				break;
			if( !old.m_leaving ) {
				leave_toast( old, now );
				--shown;
			}
		}

		// each toast sits in a slot that grows from nothing to the toast's
		// height and folds away when it leaves, so the stack slides rather
		// than jumps. its height is measured before the first frame shows it.
		const bool    first = m_toasts.empty( );
		Rml::Element* slot  = container->AppendChild( m_toast_document->CreateElement( "div" ) );
		slot->SetClassNames( "toast-slot" );
		slot->SetProperty( Rml::PropertyId::Height, Rml::Property( 0.0f, Rml::Unit::PX ) );
		Rml::Element* toast = slot->AppendChild( m_toast_document->CreateElement( "div" ) );
		toast->SetClassNames( toast_classes[ index ] );
		Rml::Element* mark = toast->AppendChild( m_toast_document->CreateElement( "span" ) );
		mark->SetClassNames( "toast-mark" );
		Rml::Element* label = toast->AppendChild( m_toast_document->CreateElement( "span" ) );
		label->SetClassNames( "toast-text" );
		label->AppendChild( m_toast_document->CreateTextNode( text ) );
		m_toast_document->UpdateDocument( );
		const Rml::Property empty( 0.0f, Rml::Unit::PX );
		const float         grown = toast->GetBox( ).GetSize( Rml::BoxArea::Margin ).y;
		slot->Animate( Rml::PropertyId::Height, Rml::Property( grown, Rml::Unit::PX ), toast_stack::move_seconds,
		               toast_tween, 1, false, 0.0f, &empty );
		m_toasts.push_back(
		    { slot, toast, now + toast_stack::seconds( static_cast< p2sr::toast_t >( index ) ), grown, false } );
		// the first toast of a stack starts where it belongs, without moving there.
		place_toasts( first );
	}

	void UiBackend::leave_toast( toast_t& toast, double now ) {
		static_cast< Rml::Element* >( toast.m_toast )->SetClass( "leaving", true );
		static_cast< Rml::Element* >( toast.m_element )
		    ->Animate( Rml::PropertyId::Height, Rml::Property( 0.0f, Rml::Unit::PX ), toast_stack::move_seconds,
		               toast_tween, 1, false );
		toast.m_leaving = true;
		toast.m_expires = now + toast_stack::fade_seconds;
	}

	void UiBackend::expire_toasts( ) {
		if( m_toasts.empty( ) )
			return;

		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );
		for( auto it = m_toasts.begin( ); it != m_toasts.end( ); ) {
			if( it->m_expires > now ) {
				++it;
				continue;
			}

			// first it fades out and folds away, then it goes.
			if( !it->m_leaving ) {
				leave_toast( *it, now );
				++it;
				continue;
			}
			auto* element = static_cast< Rml::Element* >( it->m_element );
			if( element->GetParentNode( ) )
				element->GetParentNode( )->RemoveChild( element );
			it = m_toasts.erase( it );
		}
	}

	namespace {
		// calls clear for element and each shown element under it that the toast
		// stack keeps above: a screen's .footer and .hints (its key hints), and
		// the backdrop's caption. no allocation: it walks the tree in place,
		// and the class names are made once.
		const Rml::String clear_classes[]{ "footer", "hints", "backdrop-caption" };

		template < typename clear_t >
		void clear_marked( Rml::Element* element, const clear_t& clear ) {
			if( !element->IsVisible( ) )
				return;
			if( std::any_of( std::begin( clear_classes ), std::end( clear_classes ),
			                 [ & ]( const Rml::String& name ) { return element->IsClassSet( name ); } ) ) {
				clear( element, element->GetBox( ).GetSize( Rml::BoxArea::Border ) );
				return;
			}
			for( int index = 0, count = element->GetNumChildren( ); index < count; ++index )
				clear_marked( element->GetChild( index ), clear );
		}
	}

	// while toasts show: each slot keeps its toast's height, and the
	// stack rises above the HUD's elements in the bottom-right corner and
	// what clear_marked finds on the open screens, and slides there when they
	// change. at once when jump.
	void UiBackend::place_toasts( bool jump ) {
		Rml::Element* container = m_toast_document ? m_toast_document->GetElementById( "toasts" ) : nullptr;
		if( !container || m_toasts.empty( ) )
			return;

		// a toast laid out again at a new size or dp: its slot tweens to fit,
		// so the toast is never clipped.
		for( toast_t& toast : m_toasts ) {
			const float fitted =
			    static_cast< Rml::Element* >( toast.m_toast )->GetBox( ).GetSize( Rml::BoxArea::Margin ).y;
			if( toast.m_leaving || !toast_stack::refit( toast.m_height, fitted ) )
				continue;
			toast.m_height = fitted;
			static_cast< Rml::Element* >( toast.m_element )
			    ->Animate( Rml::PropertyId::Height, Rml::Property( fitted, Rml::Unit::PX ), toast_stack::move_seconds,
			               toast_tween, 1, false );
		}

		const float dp     = m_context->GetDensityIndependentPixelRatio( );
		const float width  = static_cast< float >( m_width );
		const float height = static_cast< float >( m_height );
		float       bottom = toast_stack::margin_dp * dp;
		const auto  clear  = [ & ]( Rml::Element* element, const Rml::Vector2f& size ) {
            const Rml::Vector2f offset = element->GetAbsoluteOffset( Rml::BoxArea::Border );
            bottom = toast_stack::clear( bottom, { offset.x, offset.y, size.x, size.y }, width, height, dp );
		};
		if( m_hud_visible.load( std::memory_order_relaxed ) ) {
			for( const hud_t& element : m_hud ) {
				if( element.m_document && element.m_visible && element.m_document->IsVisible( ) )
					clear( element.m_document, content_size( element.m_document ) );
			}
		}
		for( const screen_t& screen : m_screens ) {
			if( screen.m_open && screen.m_document )
				clear_marked( screen.m_document, clear );
		}

		if( !jump && std::abs( bottom - m_toast_bottom ) < 0.5f )
			return;

		m_toast_bottom = bottom;
		const Rml::Property target( bottom, Rml::Unit::PX );
		if( jump )
			container->SetProperty( Rml::PropertyId::Bottom, target );
		else
			container->Animate( Rml::PropertyId::Bottom, target, toast_stack::move_seconds, toast_tween, 1, false );
	}
}
