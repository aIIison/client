#pragma once

#include "events.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// what the client is made of: features (feature.h), HUD elements (hud/hud_element.h) and screens (menus/screen.h). each
// is a class of its own that adds itself to the client, says what it needs, and reaches the rest of the client from
// here. nothing else has to name it.
namespace p2sr {
	class Client;
	class Component;
	class Components;
	class Config;
	class EngineBridge;
	class FeatureBase;
	class Report;
	class ScreenBase;
	class Store;
	class Ui;

	namespace hud {
		class HudElementBase;
	}

	// one class among them. it is there before the client starts, so it keeps no more than how to make the component.
	struct component_entry_t {
		using make_fn_t = std::unique_ptr< Component > ( * )( );

		explicit component_entry_t( make_fn_t make );

		make_fn_t   m_make;
		std::size_t m_place{ };  // among all of them, by name
	};

	// when a component goes in; they go out the other way round. most orders are said with needs( ) and after( ).
	enum class stage_t : std::uint8_t {
		start,    // what the rest stands on: the picture and its input, the rows, and where the player is
		demos,    // what records and plays them: the timers follow a demo from the frame it starts on
		loading,  // the screens over a load and the start, which the engine calls before its first frame
		timer,    // before all that reads the challenge mode timer
		run,
		fullgame,  // it hears a map load and a level start after the rest of the run
		hud,
		settings,  // Settings' navigation is there: pages and rows may join it
		menus,
		mods,         // last of what starts with the client: they see every setting and HUD element
		first_frame,  // it patches the game, whose modules are loaded by then
		display,      // it works with the display adjustments, which are there by then or never will be
	};

	// the parts of the client a component works with. a test gives it only those it uses.
	struct services_t {
		Events*       m_events{ };
		Config*       m_config{ };
		Store*        m_store{ };
		Ui*           m_ui{ };
		EngineBridge* m_game{ };
		Client*       m_client{ };

		const std::unique_ptr< Component >* m_components{ };  // every one, each at its entry's place
	};

	// a client's own.
	services_t services_of( Client& client ) noexcept;

	class Component {
	public:
		virtual ~Component( )                    = default;
		Component( const Component& )            = delete;
		Component& operator=( const Component& ) = delete;

		// what p2sr_status and the log call it: snake_case, and taken by no other of its stage. a feature and its HUD
		// element may share one.
		const char* name( ) const noexcept {
			return m_name;
		}

		stage_t stage( ) const noexcept {
			return m_stage;
		}

		// it went in and works.
		bool works( ) const noexcept {
			return m_works;
		}

		// before install( ).
		void use( const services_t& services ) noexcept {
			m_services = services;
		}

		// why it couldn't start, "" for no reason.
		const std::string& problem( ) const noexcept {
			return m_problem;
		}

		// -- what a component does; each overrides only what it has --

		// goes in: what it needs is there and works. it calls fail( ) when it can't.
		virtual void install( ) {
		}

		// takes out what it put in. listeners it added with listen( ) go by themselves.
		virtual void remove( ) {
		}

		// the first frame, once: the game's console takes commands, and what hooks the game is in.
		virtual void first_frame( ) {
		}

		// a feature's value or the mode changed. most need only set_enabled( ) of feature.h.
		virtual void follow( ) {
		}

		// what p2sr_status says of it, "" for nothing: "ghost: off". one that says more has a line for each.
		virtual std::string status( ) const {
			return { };
		}

		// what it is really doing now, for the demos (report.h): from what is in effect, not from what is set. it is asked once
		// a tick while a demo records, also when it couldn't start.
		virtual void report( Report& ) const {
		}

		// what kind it is; null when it isn't that one.
		virtual FeatureBase* as_feature( ) noexcept {
			return nullptr;
		}

		virtual hud::HudElementBase* as_hud_element( ) noexcept {
			return nullptr;
		}

		virtual ScreenBase* as_screen( ) noexcept {
			return nullptr;
		}

	protected:
		Component( const char* name, stage_t stage ) noexcept : m_name( name ), m_stage( stage ) {
		}

		// -- said in the constructor --

		// goes in after other and out before it; stays off when other couldn't start.
		template < typename other_t >
		void needs( ) {
			m_needs.push_back( &other_t::entry( ) );
		}

		// goes in after other, whether that works or not: the two hear the same event.
		template < typename other_t >
		void after( ) {
			m_after.push_back( &other_t::entry( ) );
		}

		void goes_in( stage_t stage ) noexcept {
			m_stage = stage;
		}

		// -- the rest of the client, from install( ) on --

		Events& events( ) const noexcept {
			return *m_services.m_events;
		}

		Config& config( ) const noexcept {
			return *m_services.m_config;
		}

		Store& store( ) const noexcept {
			return *m_services.m_store;
		}

		Ui& ui( ) const noexcept {
			return *m_services.m_ui;
		}

		EngineBridge& game( ) const noexcept {
			return *m_services.m_game;
		}

		// the mode, the rows, the folders.
		Client& client( ) const noexcept {
			return *m_services.m_client;
		}

		template < typename other_t >
		other_t& get( ) const {
			return static_cast< other_t& >( other( other_t::entry( ) ) );
		}

		// every feature it needs is on.
		bool needed_are_on( ) const;

		// it can't start: p2sr_status and its row say why.
		void fail( const std::string& why );

	private:
		friend class Components;

		template < typename, typename >
		friend class SelfAdding;

		// whether it hears its events now.
		virtual bool hears( ) const noexcept {
			return true;
		}

		Component& other( const component_entry_t& entry ) const noexcept {
			return *m_services.m_components[ entry.m_place ];
		}

		const char* m_name;
		stage_t     m_stage;
		services_t  m_services{ };
		bool        m_works{ };
		std::string m_problem;

		std::vector< const component_entry_t* > m_needs;
		std::vector< const component_entry_t* > m_after;
	};

	// what makes a class add itself: it derives from this through Feature, HudElement or Screen, and that is all.
	template < typename component_t, typename base_t >
	class SelfAdding : public base_t {
	public:
		static const component_entry_t& entry( ) noexcept {
			return m_entry;
		}

	protected:
		// a build only keeps an entry that something uses.
		template < typename... args_t >
		explicit SelfAdding( args_t... args ) : base_t{ args... } {
			static_cast< void >( m_entry );
		}

		// calls a member of the component with each event of its kind, while it is on:
		//     listen< &ButtonStick::on_tick >( );
		template < auto member >
		void listen( ) {
			listen_to< member >( member );
		}

	private:
		template < auto member, typename owner_t, typename event_payload_t >
		void listen_to( void ( owner_t::* )( const event_payload_t& ) ) {
			Component* const self = this;

			if( !this->events( ).template add_listener< event_payload_t >( &hear< member, event_payload_t >, self ) )
				this->fail( "there is no room for its listeners" );
		}

		template < auto member, typename event_payload_t >
		static void hear( void* context, const event_payload_t& event ) {
			auto& self = static_cast< component_t& >( *static_cast< Component* >( context ) );

			if( static_cast< Component* >( context )->hears( ) )
				( self.*member )( event );
		}

		static std::unique_ptr< Component > make( ) {
			return std::make_unique< component_t >( );
		}

		static inline component_entry_t m_entry{ &make };
	};
}
