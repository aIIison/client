#include "components.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/game_part.h"

#include <algorithm>
#include <cstring>

namespace p2sr {
	namespace {
		// what the classes put themselves into before the client starts, in no particular order.
		std::vector< component_entry_t* >& entries( ) {
			static std::vector< component_entry_t* > all;
			return all;
		}

		bool by_name( const std::unique_ptr< Component >& a, const std::unique_ptr< Component >& b ) {
			return std::strcmp( a->name( ), b->name( ) ) < 0;
		}

		// one of each, by name.
		std::vector< std::unique_ptr< Component > > make_all( ) {
			std::vector< std::unique_ptr< Component > > all;

			for( const component_entry_t* entry : entries( ) )
				all.push_back( entry->m_make( ) );

			std::sort( all.begin( ), all.end( ), by_name );
			return all;
		}

		// the features' rows, and which entry has which.
		struct known_t {
			std::vector< feature_info_t > m_rows{ std::begin( feature_table ), std::end( feature_table ) };
			std::vector< feature_t >      m_row_of;  // by place; no_feature for what isn't one
		};

		// asked once, of components made for it: what they say of themselves is the same in every client.
		known_t ask_components( ) {
			known_t known;

			// by name, so every start has the same order.
			std::vector< std::pair< const char*, component_entry_t* > > named;

			for( component_entry_t* entry : entries( ) )
				named.emplace_back( entry->m_make( )->name( ), entry );

			std::sort( named.begin( ), named.end( ), []( const auto& a, const auto& b ) {
				return std::strcmp( a.first, b.first ) < 0;
			} );

			for( const auto& [ name, entry ] : named ) {
				const std::unique_ptr< Component > component = entry->m_make( );
				const FeatureBase* const           feature   = component->as_feature( );

				entry->m_place = known.m_row_of.size( );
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

	feature_t component_row( const component_entry_t& entry ) {
		return known( ).m_row_of[ entry.m_place ];
	}

	// -- a component --

	Events& Component::events( ) const {
		return m_client->events( );
	}

	Config& Component::config( ) const {
		return m_client->config( );
	}

	Store& Component::store( ) const {
		return m_client->store( );
	}

	Ui& Component::ui( ) const {
		return m_client->ui( );
	}

	EngineBridge& Component::game( ) const {
		return m_client->game( ).m_engine;
	}

	Component& Component::other( const component_entry_t& entry ) const {
		return m_client->components( ).at( entry );
	}

	void Component::fail( const std::string& why ) {
		// the first reason is the one that counts.
		if( m_problem.empty( ) )
			m_problem = why;
	}

	// -- a feature --

	FeatureBase::FeatureBase( const char* name, const char* help ) noexcept : Component( name, stage_t::run ) {
		m_info.m_name         = name;
		m_info.m_help         = help;
		m_info.m_default      = 1;
		m_info.m_maximum      = 1;
		m_info.m_run_status   = run_status_t::allowed;
		m_info.m_group        = feature_group_t::client;
	}

	void FeatureBase::row( const char* section, const char* label, const char* description ) noexcept {
		m_info.m_section     = section;
		m_info.m_label       = label;
		m_info.m_description = description;
	}

	int FeatureBase::value( ) const noexcept {
		return client( ).feature( m_which );
	}

	void FeatureBase::switch_to( bool on ) {
		if( m_on.exchange( on, std::memory_order_relaxed ) != on )
			set_enabled( on );
	}

	// -- all of them --

	Components::Components( Client& client, std::uint32_t shuffle ) : m_client( client ), m_all( make_all( ) ) {
		known( );

		for( std::size_t place = 0; place < m_all.size( ); ++place ) {
			m_all[ place ]->m_client = &m_client;

			if( FeatureBase* const feature = m_all[ place ]->as_feature( ) )
				feature->m_which = known( ).m_row_of[ place ];
		}

		put_in_order( shuffle );
	}

	bool Components::placed( const std::vector< const component_entry_t* >& others ) const {
		return std::all_of( others.begin( ), others.end( ), [ this ]( const component_entry_t* other ) {
			return std::find( m_order.begin( ), m_order.end( ), &at( *other ) ) != m_order.end( );
		} );
	}

	// stage by stage, each one as soon as what it needs or comes after is in.
	void Components::put_in_order( std::uint32_t shuffle ) {
		std::vector< Component* > waiting;

		for( const std::unique_ptr< Component >& component : m_all )
			waiting.push_back( component.get( ) );

		if( shuffle ) {
			std::minstd_rand random{ shuffle };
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
}
