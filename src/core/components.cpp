#include "components.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/game_part.h"
#include "report.h"

#include <algorithm>
#include <cstring>
#include <random>
#include <utility>

namespace p2sr {
	namespace {
		// what the classes put themselves into before the client starts, in no particular order.
		std::vector< component_entry_t* >& entries( ) {
			static std::vector< component_entry_t* > all;
			return all;
		}

		void ignore_state( void*, const char*, const char* ) {
		}

		// what the components say of themselves, the same in every client: asked once, of one of each.
		struct known_t {
			std::vector< feature_info_t > m_rows;
			std::vector< std::string >    m_names;   // by place
			std::vector< feature_t >      m_row_of;  // and no_feature for what isn't a feature
		};

		using made_t = std::pair< std::unique_ptr< Component >, component_entry_t* >;

		// by name, then by stage, so that every start has the same order.
		bool goes_before( const made_t& a, const made_t& b ) {
			const int names = std::strcmp( a.first->name( ), b.first->name( ) );

			return names ? names < 0 : a.first->stage( ) < b.first->stage( );
		}

		known_t ask_components( ) {
			std::vector< made_t > all;

			for( component_entry_t* entry : entries( ) )
				all.emplace_back( entry->m_make( ), entry );

			std::sort( all.begin( ), all.end( ), &goes_before );

			known_t known;

			for( const auto& [ component, entry ] : all ) {
				const FeatureBase* const feature = component->as_feature( );

				entry->m_place = known.m_names.size( );
				known.m_names.push_back( component->name( ) );
				known.m_row_of.push_back( feature ? static_cast< feature_t >( known.m_rows.size( ) ) : no_feature );

				if( feature )
					known.m_rows.push_back( feature->info( ) );
			}

			return known;
		}

		const known_t& known( ) {
			static const known_t all = ask_components( );
			return all;
		}
	}

	component_entry_t::component_entry_t( make_fn_t make ) : m_make( make ) {
		entries( ).push_back( this );
	}

	const std::vector< feature_info_t >& feature_rows( ) {
		return known( ).m_rows;
	}

	std::vector< std::unique_ptr< Component > > make_components( ) {
		std::vector< std::unique_ptr< Component > > all( known( ).m_names.size( ) );

		for( const component_entry_t* entry : entries( ) )
			all[ entry->m_place ] = entry->m_make( );

		return all;
	}

	const std::vector< std::string >& component_names( ) {
		return known( ).m_names;
	}

	feature_t row_named( const char* name ) {
		for( std::size_t index = 0; name && index < feature_count( ); ++index ) {
			if( std::strcmp( feature_rows( )[ index ].m_name, name ) == 0 )
				return static_cast< feature_t >( index );
		}

		return no_feature;
	}

	feature_t component_row( const component_entry_t& entry ) {
		return known( ).m_row_of[ entry.m_place ];
	}

	// -- a component --

	Component& Component::other( const component_entry_t& entry ) const {
		return client( ).components( ).at( entry );
	}

	bool Component::needed_are_on( ) const {
		for( const component_entry_t* const entry : m_needs ) {
			const FeatureBase* const feature = other( *entry ).as_feature( );

			if( feature && !feature->on( ) )
				return false;
		}

		return true;
	}

	void Component::fail( const std::string& why ) {
		// the first reason is the one that counts.
		if( m_problem.empty( ) )
			m_problem = why;
	}

	// -- a feature --

	FeatureBase::FeatureBase( const char* name, const char* help ) noexcept : Component( name, stage_t::run ) {
		m_info.m_name       = name;
		m_info.m_help       = help;
		m_info.m_default    = 1;
		m_info.m_maximum    = 1;
		m_info.m_run_status = run_status_t::allowed;
		m_info.m_group      = feature_group_t::client;
	}

	void FeatureBase::row( const char* section, const char* label, const char* description ) noexcept {
		m_info.m_section     = section;
		m_info.m_label       = label;
		m_info.m_description = description;
	}

	int FeatureBase::value( ) const noexcept {
		return client( ).feature( m_which );
	}

	const char* FeatureBase::state_word( ) const noexcept {
		if( !works( ) )
			return "unavailable";

		if( on( ) )
			return "on";

		return value( ) ? "blocked" : "off";
	}

	const char* FeatureBase::server_word( ) const noexcept {
		return client( ).game_state( ).m_coop_role == coop_role_t::guest ? "unknown" : state_word( );
	}

	void FeatureBase::switch_to( bool on ) {
		if( m_on.exchange( on, std::memory_order_relaxed ) != on )
			set_enabled( on );
	}

	// -- all of them --

	services_t services_of( Client& client ) noexcept {
		return { &client.events( ), &client.config( ), &client.store( ), &client.ui( ), &client.game( ).m_engine, &client };
	}

	Components::Components( Client& client ) : m_client( client ), m_all( make_components( ) ) {
		const services_t services = services_of( client );

		for( std::size_t place = 0; place < m_all.size( ); ++place ) {
			m_all[ place ]->use( services );

			if( FeatureBase* const feature = m_all[ place ]->as_feature( ) )
				feature->m_which = known( ).m_row_of[ place ];
		}

		put_in_order( );
	}

	FeatureBase* Components::feature( feature_t which ) const noexcept {
		for( Component* const component : m_order ) {
			FeatureBase* const feature = component->as_feature( );

			if( feature && feature->m_which == which )
				return feature;
		}

		return nullptr;
	}

	// -- the order --

	bool Components::placed( const std::vector< const component_entry_t* >& others ) const {
		return std::all_of( others.begin( ), others.end( ), [ this ]( const component_entry_t* other ) {
			return std::find( m_order.begin( ), m_order.end( ), &at( *other ) ) != m_order.end( );
		} );
	}

	// stage by stage, each one as soon as what it needs or comes after is in.
	void Components::put_in_order( ) {
		std::vector< Component* > waiting;

		for( const std::unique_ptr< Component >& component : m_all )
			waiting.push_back( component.get( ) );

		if( shuffled ) {
			std::minstd_rand random{ shuffled };
			std::shuffle( waiting.begin( ), waiting.end( ), random );
		}

		std::stable_sort( waiting.begin( ), waiting.end( ), []( const Component* a, const Component* b ) {
			return a->m_stage < b->m_stage;
		} );

		while( !waiting.empty( ) ) {
			const stage_t stage = waiting.front( )->m_stage;
			const auto    next  = std::find_if( waiting.begin( ), waiting.end( ), [ & ]( const Component* component ) {
                return component->m_stage == stage && placed( component->m_needs ) && placed( component->m_after );
            } );

			// nothing of this stage can go in any more.
			if( next == waiting.end( ) ) {
				m_misplaced.push_back( waiting.front( ) );
				waiting.erase( waiting.begin( ) );
				continue;
			}

			m_order.push_back( *next );
			waiting.erase( next );
		}
	}

	// -- in and out --

	void Components::install( stage_t stage ) {
		for( const Component* component : m_misplaced ) {
			if( component->m_stage == stage )
				m_client.require( false, ( std::string{ component->m_name } + ": what it needs goes in after it" ).c_str( ) );
		}

		for( Component* const component : m_order ) {
			if( component->m_stage == stage )
				install( *component );
		}
	}

	void Components::install( Component& component ) {
		component.m_problem.clear( );

		// is all that it needs there?
		for( const component_entry_t* entry : component.m_needs ) {
			const Component& needed = at( *entry );

			if( !needed.m_works )
				component.fail( std::string{ "it needs " } + needed.m_name + ", which couldn't start" );
		}

		if( component.m_problem.empty( ) )
			component.install( );

		component.m_works = component.m_problem.empty( );

		if( !component.m_works ) {
			remove( component );
			m_client.require( false, ( component.m_name + std::string{ ": " } + component.m_problem ).c_str( ) );
		}

		if( const FeatureBase* const feature = component.as_feature( ) )
			m_client.available( )[ static_cast< std::size_t >( feature->m_which ) ] = component.m_works;
	}

	void Components::remove( stage_t stage ) {
		for( auto component = m_order.rbegin( ); component != m_order.rend( ); ++component ) {
			if( ( *component )->m_stage == stage && ( *component )->m_works )
				remove( **component );
		}
	}

	void Components::remove( Component& component ) {
		component.remove( );
		component.m_works = false;
		m_client.events( ).remove_listeners( &component );

		if( FeatureBase* const feature = component.as_feature( ) )
			feature->m_on = false;
	}

	void Components::first_frame( ) {
		for( Component* const component : m_order ) {
			if( component->m_works )
				component->first_frame( );
		}
	}

	void Components::follow( ) {
		for( Component* const component : m_order ) {
			if( FeatureBase* const feature = component->as_feature( ) )
				feature->switch_to( component->m_works && m_client.feature_active( feature->m_which ) );
		}

		for( Component* const component : m_order ) {
			if( component->m_works )
				component->follow( );
		}
	}

	void Components::report( Report& report ) {
		if( m_reporters.empty( ) )
			find_reporters( );

		for( const Component* const component : m_reporters )
			component->report( report );
	}

	// most have nothing to say and never will, and a pass that calls them all is mostly spent waiting for memory.
	void Components::find_reporters( ) {
		Report asked;
		asked.start( &ignore_state, nullptr );

		for( const Component* const component : m_order ) {
			const std::size_t before = asked.states( );
			component->report( asked );

			if( asked.states( ) != before )
				m_reporters.push_back( component );
		}

		asked.finish( );
	}
}
