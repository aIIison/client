#pragma once

#include "render/frame_recorder.h"
#include "pointer_cursor.h"
#include "render/present_trace.h"
#include "screen_fade.h"
#include "screen_lines.h"
#include "render/render_d3d9.h"
#include "render/save_back_buffer.h"
#include "spsc_ring.h"
#include "stale_keys.h"
#include "test_pointer.h"
#include "ui.h"
#include "ui_event.h"
#include "ui_scale.h"
#include "ui_sounds.h"
#include "window.h"
#include "render/world_labels.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Rml {
	class Context;
	class ElementDocument;
	class StyleSheetContainer;
}

namespace p2sr {
	// os::key_t to RmlUi's key identifier (Rml::Input::KeyIdentifier), as int
	// so this header needn't include RmlUi's input header. 0 is KI_UNKNOWN.
	int rml_key( os::key_t key ) noexcept;

	// what a key capture takes from one input event (screen_input.h):
	// the key as RmlUi names it, a mouse button or a wheel notch.
	struct ui_capture_t {
		std::int32_t m_key_identifier;  // 0 for none
		std::int32_t m_button;          // 0 left .. 4 the second side button; -1 for none
		std::int32_t m_wheel;           // -1 up, 1 down, 0 for none
	};

	// what push_input does with one window event once the key listeners had
	// it: queue it for the next frame, park it (a pointer move while no
	// screen takes input, see ParkedPointer) or leave it to the game alone.
	enum class input_route_t : std::uint8_t {
		queue,
		park,
		game,
	};

	input_route_t route_input( os::input_kind_t kind, bool wanted ) noexcept;

	// the pointer's latest position while no screen takes input. A game that
	// owns the mouse re-centres the cursor every frame, so the window gets a
	// move or two per frame; queueing them made RmlUi hit-test the HUD on
	// every frame. They are kept here instead, one store each, and a
	// screen that opens takes the last one once. Any thread; lock-free.
	class ParkedPointer {
	public:
		void park( std::int32_t x, std::int32_t y ) noexcept {
			m_packed.store( pack( x ) | ( pack( y ) << 16 ), std::memory_order_relaxed );
		}

		void clear( ) noexcept {
			m_packed.store( none, std::memory_order_relaxed );
		}

		// the last parked position, once: false when none was parked since.
		bool take( std::int32_t& x, std::int32_t& y ) noexcept {
			const std::uint32_t packed = m_packed.exchange( none, std::memory_order_relaxed );
			if( packed == none )
				return false;

			x = static_cast< std::int16_t >( packed & 0xffffu );
			y = static_cast< std::int16_t >( packed >> 16 );

			return true;
		}

	private:
		// both halves at -32768, which pack( ) never makes.
		static constexpr std::uint32_t none{ 0x80008000u };

		static std::uint32_t pack( std::int32_t value ) noexcept {
			const std::int32_t clamped = value < -32767 ? -32767 : value > 32767 ? 32767 : value;
			return static_cast< std::uint16_t >( static_cast< std::int16_t >( clamped ) );
		}

		std::atomic< std::uint32_t > m_packed{ none };
	};

	// false for the events a capture leaves alone: moves, releases, typed
	// text and keys RmlUi has no name for.
	bool capture_input( const os::input_event_t& event, ui_capture_t& capture ) noexcept;

	// the file RmlUi means by path: relative to ui_folder (which ends in '/'),
	// absolute as given, and "/p2sr/theme/<file>" in the client's theme
	// folder from any document, a mod's included.
	std::string ui_file_path( const std::string& ui_folder, const std::string& path );

	// the clock the UI's animations, fades, toasts and world labels read, in
	// seconds: the steady clock unless set_ui_clock gave another. ui_sandbox
	// --record sets one that moves a fixed step per frame, so a recording
	// plays the same however long each frame takes to save. Set it before
	// UiBackend::attach; null goes back to the steady clock.
	using ui_clock_fn_t = double ( * )( ) noexcept;
	void   set_ui_clock( ui_clock_fn_t clock ) noexcept;
	double ui_clock( ) noexcept;

	// the screens by id: one entry for each. adding an id that is
	// there replaces its entry, and removing one erases it; drop runs on the
	// entry going away first (the backend closes its document). templates so
	// the tests can run them without RmlUi.
	template < typename screen_t, typename drop_fn_t >
	void put_screen( std::vector< screen_t >& screens, screen_t screen, drop_fn_t drop ) {
		for( screen_t& entry : screens ) {
			if( entry.m_id == screen.m_id ) {
				drop( entry );
				entry = std::move( screen );

				return;
			}
		}

		screens.push_back( std::move( screen ) );
	}

	template < typename screen_t, typename drop_fn_t >
	bool erase_screen( std::vector< screen_t >& screens, const std::string& id, drop_fn_t drop ) {
		for( auto it = screens.begin( ); it != screens.end( ); ++it ) {
			if( it->m_id == id ) {
				drop( *it );
				screens.erase( it );

				return true;
			}
		}

		return false;
	}

	// a command queued by Ui on the game thread for the render thread.
	struct ui_command_t {
		enum class kind_t : std::uint8_t {
			add_screen,
			open,
			close,
			close_all,
			create_model,
			destroy_model,
			bind,
			bind_list,
			bind_event,
			toast,
			add_hud,
			remove_hud,
			hud_visible,
			hud_position,
			add_stylesheet,
			remove_stylesheet,
			add_font,
			hud_anchor,
			hud_style,  // set_hud_element_style
			probe,
			release_image,  // the texture of a picture ui_images.h dropped
			remove_screen,  // Ui::remove_screen
			preload,        // UiBackend::preload
		};

		// one field of a bound list row, with its name copied.
		struct field_t {
			std::string m_name;
			ui_value_t  m_type;
			std::size_t m_offset;
			std::size_t m_capacity;
		};

		kind_t        m_kind;
		std::string   m_name;  // screen, model, variable, element or stylesheet id
		std::string   m_text;  // document, stylesheet or font path, or toast text
		ui_model_t    m_model{ };
		ui_value_t    m_type{ };
		void*         m_pointer{ };
		std::size_t   m_capacity{ };
		ui_event_fn_t m_event{ };
		std::uint32_t m_generation{ };  // bind_event: the model's (ui_event_binding_t)
		std::int32_t  m_value{ };       // toast kind, visibility, add_font's fallback, a HUD style's panel
		float         m_x{ };           // a position or anchor; a HUD style's scale
		float         m_y{ };           // a position or anchor; a HUD style's opacity

		// bind_list: the row layout, the row size and the live row count.
		std::vector< field_t > m_fields;
		std::size_t            m_row_size{ };
		const std::size_t*     m_row_count{ };
	};

	// the one RmlUi host in the process. Ui (any instance) queues work here;
	// the platform's present hook, or ui_sandbox, drives it from the thread
	// that presents. nothing here blocks that thread: commands are taken with
	// try_lock, input arrives through a lock-free ring, and the screens'
	// bound events leave through another one for the game thread.
	class UiBackend {
	public:
		static constexpr std::size_t max_models{ 64 };
		static constexpr std::size_t max_variables{ 80 };
		static constexpr std::size_t input_capacity{ 256 };

		// bound events waiting for the game thread; past this many, new
		// ones are dropped and counted in warnings( ).
		static constexpr std::size_t event_capacity{ 128 };

		// commands wait here until a device is attached (and forever in
		// tests); past this many, new ones are dropped and counted.
		static constexpr std::size_t max_queued_commands{ 4096 };

		static UiBackend& instance( ) noexcept;

		// false once instance( ) was destroyed at process exit; then nothing
		// may call it any more.
		static bool alive( ) noexcept;

		// --- the presenting thread ---

		// start RmlUi on this device, loading documents relative to
		// ui_folder; window gets input routing when the OS supports it.
		// false when RmlUi can't start. calling again with the same device
		// only adds the window's input when it had none (the boot screen
		// draws before the engine's window handlers are in).
		bool attach( IDirect3DDevice9* device, void* window, const char* ui_folder );

		// stop routing input and shut RmlUi down. blocks until no frame is in
		// progress; call from the game thread at shutdown.
		void detach( );

		bool attached( ) const noexcept {
			return m_attached.load( std::memory_order_acquire );
		}

		// one frame on a back buffer of width x height: apply commands and
		// input, update and draw. returns at once when nothing is visible,
		// so a hidden UI costs one check.
		void frame( std::int32_t width, std::int32_t height );

		// around IDirect3DDevice9::Reset.
		void device_lost( );

		// --- any thread ---

		void queue( ui_command_t command );

		// the kinds and names of the queued commands, oldest first, for the
		// tests (nothing drains the queue without a device).
		std::vector< std::pair< ui_command_t::kind_t, std::string > > queued_commands( );

		// reserve a model slot; invalid_model when all are taken. the model
		// itself is created when the queued create_model command runs.
		ui_model_t allocate_model( ) noexcept;

		// record a bound variable's name so mark_dirty can find it without
		// allocating. false when the model is full or the name too long.
		bool add_variable( ui_model_t model, const char* name ) noexcept;

		// a value of a bound model changed; per-frame safe (no lock, no
		// allocation).
		void mark_dirty( ui_model_t model, const char* name ) noexcept;
		void mark_all_dirty( ui_model_t model ) noexcept;

		// --- bound events ---
		// RmlUi raises a screen's events where it handles input, on the
		// thread that presents; Ui promises them on the game thread. so
		// raising one only queues it with its arguments copied, and the game
		// thread runs the queue once a frame, oldest first: one frame later.

		// the game thread: the generation a bind_event records for model.
		// destroying the model moves it on.
		std::uint32_t model_generation( ui_model_t model ) const noexcept;

		// the thread that presents (or whichever runs frame( )): queue an
		// event. holds: it came from a form control that keeps its own value
		// (a text field), so the model's values aren't pushed to the
		// documents until it ran; a value the handler hasn't caught up on
		// yet would overwrite what was typed since. false, dropping it and
		// counting a warning, when the queue is full.
		bool raise_event( const ui_event_binding_t& binding, const char* const* arguments, std::size_t count,
		                  bool holds ) noexcept;

		// the game thread, once a frame (ui_sandbox: its loop): run every
		// event raised since, oldest first; how many ran. two atomic loads
		// while none waits.
		std::size_t run_events( );

		void set_hud_visible( bool visible ) noexcept {
			m_hud_visible.store( visible, std::memory_order_relaxed );
		}

		// true while a screen is open: input goes to the UI then.
		bool wants_input( ) const noexcept {
			return m_open_screens.load( std::memory_order_relaxed ) > 0;
		}

		// the world drawing: its triangles and labels, drawn every
		// frame under the documents.
		// set once at startup; null draws none.
		void set_screen_lines( ScreenLines* lines ) noexcept {
			m_screen_lines = lines;
		}

		// the world drawing's frame against the scene's depth, on the
		// thread that renders, where the 3D view ended (engine/world/scene_depth.h,
		// whose draw_fn_t context is this object). The next present
		// composites it; false when it couldn't be drawn there, and that
		// present draws the frame over everything instead.
		static bool DrawScene( void* context, const screen_frame_t& frame );

		// the window thread's input, consumed when the UI wants it.
		bool push_input( const os::input_event_t& event ) noexcept;

		// keys that act over every screen and over the game (the console
		// key) go to one listener before anything else, except while a
		// key capture waits for a key: ui_key is RmlUi's key identifier, down
		// is false on release, and it returns true to keep the key from the
		// game and the screens. called on the window thread when no screen
		// is open, on the presenting thread otherwise, so it only sets flags.
		// null removes it.
		using key_listener_fn_t = bool ( * )( void* context, std::int32_t ui_key, bool down );
		void set_shortcut_listener( key_listener_fn_t listener, void* context ) noexcept {
			m_shortcut_listener_context.store( context, std::memory_order_relaxed );
			m_shortcut_listener.store( listener, std::memory_order_release );
		}

		// a load's presents: from now on every frame records whether
		// the screen with this id was drawn on it fully opaque, until
		// trace_presents( nullptr ). game thread; the stats can be read at
		// any time.
		void            trace_presents( const char* screen ) noexcept;
		present_stats_t present_stats( ) const noexcept {
			return m_present_trace.read( );
		}

		// one of the trace's presents, frame by frame.
		present_frame_t present_frame( std::size_t index ) const noexcept {
			return m_present_trace.frame( index );
		}

		// errors RmlUi reported, for p2sr_status. render thread writes, any
		// thread reads the count.
		std::uint32_t warnings( ) const noexcept {
			return m_warnings.load( std::memory_order_relaxed );
		}

		// how long the last still (p2sr-open="still") took to read back, in
		// microseconds, for the load's detail line.
		std::uint32_t still_us( ) const noexcept {
			return m_still_us.load( std::memory_order_relaxed );
		}

		// how long the last backdrop capture took on the presenting thread,
		// in microseconds: the copy and the blur passes, sent to the
		// GPU once per screen that opens. 0 before the first.
		std::uint32_t backdrop_us( ) const noexcept {
			return m_backdrop_us.load( std::memory_order_relaxed );
		}

		// save the back buffer, UI included, as a 32-bit BMP once the UI has
		// been drawing for delay_ms more milliseconds: the in-game check for
		// -p2sr_ui_test and the background test runner. Requests run in
		// order, each counting from the one before. Time, not frames: a
		// hidden game's frame rate swings from thousands to a handful.
		void request_capture( const char* path, std::uint32_t delay_ms );

		// p2sr_test_pointer (test mode only): steps for the UI's own
		// scripted pointer, run after the ones queued before, through the
		// same input path as the window's events, with an arrow drawn where
		// it is. any thread.
		void queue_test_pointer( std::vector< test_pointer_step_t > steps );

		// p2sr_test_record (test mode only): the presenting thread
		// runs it after every frame.
		FrameRecorder& recorder( ) noexcept {
			return m_recorder;
		}

		// the game's window (os/window.h), null before it is known.
		void* window( ) const noexcept {
			return m_window;
		}

		// the game tests' click check: the next frame writes a report of
		// the documents shown, top first, and, for every clickable element
		// (data-event-click) of the open screen, what a click at its centre
		// lands on. click names an element by its action ("play()") to click
		// there through RmlUi the way the mouse does; empty clicks none. the
		// report also lists the screen's text fields, and click can instead
		// type into one: "type <n> <text>" (probe_text_fields), or turn the
		// mouse wheel over an element: "wheel <action> <notches>".
		// probe_report( ) hands the report over once.
		void request_probe( const char* screen, const char* click );
		bool probe_report( std::string& report );

		// loads a screen's document ahead, hidden, so the first time it opens
		// doesn't wait for it. Queued screens load in the order given,
		// one at a time while open screens sit still (preload_next); a
		// document's lists make a few rows a frame while it stays hidden
		// (third_party/rmlui/P2SR_PATCHES.md), and the next loads once
		// they're all made. An unknown or loaded screen is passed over.
		void preload( const char* screen );

		// the centre, in back buffer pixels, of the open screen's nth (from
		// 0) shown element whose click action (data-event-click) is action,
		// or starts with it when action ends in '*' (spaces don't count;
		// "change:<action>" finds a text field by its change action instead,
		// and "<action>~<text>" only an element whose content has the text):
		// where the probe would click it, transforms included. false when
		// the screen isn't open or has no such element.
		// the render thread, between frames: ui_sandbox --timeline aims its
		// pointer with it.
		bool clickable_centre( const char* screen, const char* action, std::size_t nth, float& x, float& y );

		// the menus' sounds: what plays them, whether they are on and
		// their volume. run_events plays the one asked for since.
		UiSounds& sounds( ) noexcept {
			return m_sounds;
		}

		// also send RmlUi's warnings and errors here (ui_sandbox prints them).
		using log_fn_t = void ( * )( const char* line );
		static void set_log_sink( log_fn_t sink ) noexcept;

		// a HUD element's content size and the screen's, in pixels, as the
		// last frame drawn with a screen open measured them (the HUD layout
		// editor's). false for an unknown id or one not measured yet.
		bool hud_size( const char* id, float& width, float& height, float& screen_width, float& screen_height ) const;

	private:
		struct variable_t {
			char             m_name[ 64 ]{ };
			std::atomic_bool m_dirty{ };
		};

		struct model_t {
			std::atomic_bool                        m_used{ };
			std::atomic< std::uint32_t >            m_generation{ };  // moved on by destroy_model, game thread
			std::atomic< std::uint32_t >            m_held{ };        // holding events raised, not yet run
			std::atomic_bool                        m_all_dirty{ };
			std::atomic< std::size_t >              m_variable_count{ };
			std::array< variable_t, max_variables > m_variables;
			std::string                             m_name;
			void*                                   m_handle{ };  // Rml::DataModelConstructor, render thread only
			void* m_hud_handle{ };                                // the same model in the HUD's context (m_hud_context)

			// what RmlUi reads bound lists through; kept until the model goes.
			// render thread only.
			// type-erased so this header doesn't need ui_list.h; shared_ptr keeps each list's own deleter.
			std::vector< std::shared_ptr< void > > m_lists;
		};

		// a document's own stylesheets, copied when it loads, so the added
		// ones can be combined with them and taken off again.
		// RmlUi's own name for the container its factory returns (Rml::SharedPtr is std::shared_ptr).
		using style_t = Rml::SharedPtr< Rml::StyleSheetContainer >;

		struct screen_t {
			std::string           m_id;
			std::string           m_path;
			Rml::ElementDocument* m_document{ };
			bool                  m_open{ };
			style_t               m_style;

			// opening and closing fade. a closed screen stays drawn,
			// taking no input, until it has faded out.
			screen_fade_t m_fade;
			bool          m_fading{ };
		};

		struct hud_t {
			std::string           m_id;
			std::string           m_path;
			Rml::ElementDocument* m_document{ };
			bool                  m_visible{ true };
			float                 m_x{ };
			float                 m_y{ };
			style_t               m_style;

			// set_hud_element_anchor: the point of the content that sits at
			// (m_x, m_y). anchored elements are placed in pixels from their
			// measured content size, for the screen size they were placed at.
			float        m_anchor_x{ };
			float        m_anchor_y{ };
			float        m_width{ };
			float        m_height{ };
			std::int32_t m_placed_width{ };
			std::int32_t m_placed_height{ };

			// set_hud_element_visible fades it in and out, as a
			// screen fades; a hidden one stays drawn until it has faded.
			// m_fading (counted in m_hud_fading) also covers its style's
			// scale and opacity tweening.
			screen_fade_t m_fade{ };
			bool          m_fading{ };

			// set_hud_element_style: the scale it is drawn at about its
			// anchor point and its opacity, tweened from the last ones and
			// settled at 1 when added, and whether its panel shows (the body
			// has .hud-bare without). the fade filter stays on while the
			// opacity is below 1 (m_filtered), and the transform while the
			// scale isn't 1 (m_scaled); otherwise neither costs anything.
			screen_fade_t m_scale{ };
			screen_fade_t m_opacity{ };
			bool          m_panel{ true };
			bool          m_filtered{ };
			bool          m_scaled{ };
		};

		// one measured HUD element, published for hud_size( ).
		struct hud_size_t {
			std::string m_id;
			float       m_width{ };
			float       m_height{ };
		};

		// one add_stylesheet, in the order they were added.
		struct stylesheet_t {
			std::string m_id;
			style_t     m_sheet;
		};

		struct toast_t {
			void*  m_element{ };  // Rml::Element*: its .toast-slot, which grows in and folds away
			void*  m_toast{ };    // Rml::Element*: the .toast in it
			double m_expires{ };  // when it starts fading out, then when it goes
			float  m_height{ };   // the slot's height it grows to, in pixels: the toast's
			bool   m_leaving{ };  // fading out (.toast.leaving)
		};

		// the world drawing's part of a frame.
		struct world_frame_t {
			const shape_vertex_t* m_vertices{ };  // drawn over everything; null when the scene has them already
			std::size_t           m_triangles{ };
			const screen_label_t* m_labels{ };
			std::size_t           m_label_count{ };
			bool                  m_in_scene{ };  // drawn against the scene's depth: only composited here

			bool empty( ) const noexcept {
				return m_triangles == 0 && m_label_count == 0 && !m_in_scene;
			}
		};

		struct capture_t {
			std::string                           m_path;
			std::chrono::milliseconds             m_delay;
			std::chrono::steady_clock::time_point m_due{ };  // set when it reaches the front
		};

		UiBackend( ) = default;
		~UiBackend( );

		// ui_backend.cpp: start, stop and one frame
		bool          start_rml( );
		void          subscribe_window( void* window );
		bool          visible( ) const noexcept;
		std::uint16_t draw( std::int32_t width, std::int32_t height, bool& still );
		bool          follow_size( std::int32_t width, std::int32_t height );  // true when it changed
		void          apply_commands( );
		void          apply_input( );
		void          preload_next( bool busy, double now );
		bool          apply_dirty( );  // marks what the models changed dirty in RmlUi; true when anything was
		world_frame_t world_frame( );
		void          update_documents( bool toasts, double now );
		bool          draw_layers( const world_frame_t& world, bool documents );
		void          take_still( );
		bool          still_frame( );
		std::uint16_t traced_screen_opacity( ) const noexcept;
		void          save_captures( std::chrono::steady_clock::time_point frame_started );

		// ui_backend_commands.cpp; the drops with m_command_mutex held
		bool drop_unbuilt_model( ui_model_t model );
		bool drop_unbuilt_hud( const std::string& id );
		void apply( ui_command_t& command );

		// ui_backend_models.cpp
		void        create_model( const ui_command_t& command );
		void        destroy_model( ui_model_t id );
		static void free_constructors( model_t& model );
		void        bind_value( const ui_command_t& command );
		void        bind_list( const ui_command_t& command );
		void        bind_event( const ui_command_t& command );

		// ui_backend_input.cpp
		void deliver_input( const os::input_event_t& event );
		void press_button( std::int32_t button, int modifiers );
		bool deliver_capture( const os::input_event_t& event );
		bool deliver_shortcut( const os::input_event_t& event ) const;
		void to_back_buffer( std::int32_t& x, std::int32_t& y ) const noexcept;

		// ui_backend_screens.cpp
		void      load( screen_t& screen );
		void      open_screen( const std::string& id );
		void      show_screen( screen_t& screen );
		void      hide_screen( screen_t& screen );
		void      drop_screen( screen_t& screen );
		void      route_pointer( );
		screen_t* top_screen( const screen_t* below = nullptr );  // the open screen in front, or the one under below
		void      start_fade( screen_t& screen, float target );
		void      end_fade( screen_t& screen );
		void      update_fades( );
		float     fade_opacity( const void* document ) const noexcept;
		style_t   adopt( Rml::ElementDocument* document ) const;
		void      restyle( Rml::ElementDocument* document, const style_t& own ) const;
		void      restyle_all( ) const;
		void      add_stylesheet( const std::string& id, const std::string& path );
		void      remove_stylesheet( const std::string& id );

		// ui_backend_hud.cpp
		void add_hud( const std::string& id, const std::string& path );
		void remove_hud( const std::string& id );
		void change_hud( hud_t& element, const ui_command_t& command );
		void show_hud( hud_t& element, bool visible );
		void style_hud( hud_t& element, float scale, float opacity, bool panel );
		void start_fade( hud_t& element, bool filter );
		void end_fade( hud_t& element );
		void filter_hud( hud_t& element, bool filter ) const;
		void scale_hud( hud_t& element ) const;
		void place_hud( hud_t& element ) const;
		bool measure_hud( );

		// ui_backend_toasts.cpp
		void load_toasts( );
		void show_toast( const std::string& text, std::int32_t kind );
		void leave_toast( toast_t& toast, double now );
		void expire_toasts( );
		void place_toasts( bool jump );

		// ui_backend_probe.cpp
		std::string document_name( const Rml::ElementDocument* document ) const;
		void        probe( const std::string& id, const std::string& click );
		void        probe_screen( const screen_t& screen, const std::string& click, std::string& report );

		std::mutex                  m_frame_mutex;    // held while a frame runs
		std::mutex                  m_command_mutex;  // guards m_commands
		std::vector< ui_command_t > m_commands;
		std::atomic_bool            m_has_commands{ };

		std::atomic< key_listener_fn_t > m_shortcut_listener{ };
		std::atomic< void* >             m_shortcut_listener_context{ };

		ScreenLines* m_screen_lines{ };

		SpscRing< os::input_event_t, input_capacity > m_input;  // the window thread to the frame
		ParkedPointer                                 m_parked_pointer;
		StaleKeys                                     m_stale_keys;
		SpscRing< ui_event_t, event_capacity >        m_events;  // the frame to the game thread
		UiSounds                                      m_sounds;

		std::array< model_t, max_models > m_models;

		std::atomic_bool             m_attached{ };
		std::atomic< std::int32_t >  m_open_screens{ };
		std::atomic< std::uint32_t > m_warnings{ };
		std::atomic_bool             m_hud_visible{ true };

		// trace_presents: the screen's id is written only while disarmed.
		PresentTrace m_present_trace;
		char         m_traced_screen[ 32 ]{ };

		// render thread only.
		std::unique_ptr< D3d9RenderInterface > m_render;
		WorldLabels                            m_world_labels;
		Rml::Context*                          m_context{ };

		// the HUD elements' own context, drawn under m_context at the HUD's
		// fixed scale (ui_hud_dp_ratio); every data model is in both.
		Rml::Context*               m_hud_context{ };
		Rml::ElementDocument*       m_toast_document{ };
		style_t                     m_toast_style;
		std::vector< stylesheet_t > m_stylesheets;
		std::vector< screen_t >     m_screens;
		std::size_t                 m_fading{ };      // screens fading in or out
		std::size_t                 m_hud_fading{ };  // HUD elements fading in or out
		double                      m_fade_now{ };    // seconds, read by fade_opacity( )
		double m_update_due{ };                // RmlUi seconds: when the context next needs an update with nothing new
		std::vector< std::string > m_preload;  // screens to load ahead (preload), first first
		double                     m_busy_at{ };  // RmlUi seconds: the last frame with a command, input or fade
		std::vector< hud_t >       m_hud;
		std::vector< toast_t >     m_toasts;
		float                      m_toast_bottom{ };  // the stack's bottom offset, in pixels
		std::string                m_folder;
		void*                      m_window{ };
		std::int32_t               m_width{ };
		std::int32_t               m_height{ };
		bool                       m_rml_started{ };

		// a screen opened or the size changed while one is open: the next
		// frame copies and blurs the game's frame for documents that show
		// it (D3d9RenderInterface::backdrop_source). render thread only.
		bool m_backdrop_wanted{ };

		// a screen that fades in over a still of the frame before it
		// (p2sr-open="still"): its document while the still shows under it,
		// and whether the next frame takes the still. render thread only.
		const Rml::ElementDocument*  m_still_document{ };
		bool                         m_still_wanted{ };
		std::atomic< std::uint32_t > m_still_us{ };
		std::atomic< std::uint32_t > m_backdrop_us{ };
		std::vector< capture_t >     m_captures;  // guarded by m_command_mutex

		// p2sr_test_pointer: steps waiting (guarded by m_command_mutex), the
		// pointer and its arrow (render thread), and p2sr_test_record.
		std::vector< test_pointer_step_t > m_pointer_steps;
		std::atomic_bool                   m_pointer_pending{ };
		TestPointer                        m_test_pointer;
		std::vector< os::input_event_t >   m_pointer_events;
		PointerCursor                      m_cursor;
		FrameRecorder                      m_recorder;
		std::string                        m_probe_report;  // guarded by m_command_mutex
		std::atomic_bool                   m_capture_pending{ };

		// what hud_size( ) answers from: written by the render thread (with
		// try_lock, only when a measurement changed), read by the game thread.
		mutable std::mutex        m_size_mutex;
		std::vector< hud_size_t > m_sizes;
		std::int32_t              m_size_width{ };
		std::int32_t              m_size_height{ };
		bool                      m_sizes_stale{ };  // render thread only: a change not published yet
	};
}
