#include "config.h"

#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {

	// the in-memory model: registered settings, one value per profile, and
	// listeners. task 1.4 adds the config file on top of it.
	struct Config::impl_t {
		struct entry_t {
			setting_info_t                                  m_info;
			std::array< double, config_profile_count >      m_values;
			std::array< std::string, config_profile_count > m_texts;
		};

		struct listener_t {
			listener_fn_t m_function;
			void*         m_context;
		};

		std::vector< entry_t >                  m_entries;
		std::array< listener_t, max_listeners > m_listeners{ };
		config_profile_t                        m_profile{ config_profile_t::challenge_mode };

		entry_t* find( setting_id_t setting ) noexcept {
			return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
		}

		const entry_t* find( setting_id_t setting ) const noexcept {
			return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
		}

		// shared settings keep their value in the first slot.
		std::size_t slot( const entry_t& entry ) const noexcept {
			return entry.m_info.m_per_profile ? static_cast< std::size_t >( m_profile ) : 0;
		}

		double number( setting_id_t setting, setting_type_t type ) const noexcept {
			const entry_t* entry = find( setting );
			return entry && entry->m_info.m_type == type ? entry->m_values[ slot( *entry ) ] : 0.0;
		}

		void notify( setting_id_t setting ) {
			for( const listener_t& listener : m_listeners )
				if( listener.m_function )
					listener.m_function( listener.m_context, setting );
		}

		bool set_number( setting_id_t setting, setting_type_t type, double value ) {
			entry_t* entry = find( setting );
			if( !entry || entry->m_info.m_type != type )
				return false;

			const bool bounded = type == setting_type_t::integer || type == setting_type_t::decimal;
			if( bounded && ( value < entry->m_info.m_minimum || value > entry->m_info.m_maximum ) )
				return false;

			double& current = entry->m_values[ slot( *entry ) ];
			if( current != value ) {
				current = value;
				notify( setting );
			}

			return true;
		}
	};

	Config::~Config( ) = default;

	Config::Config( )
	    : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Config::load( const char* folder ) {
		// no file format yet (task 1.4): the defaults stay in effect, which is
		// what a missing file means.
		return folder && folder[ 0 ];
	}

	bool Config::save( ) {
		return false;
	}

	setting_id_t Config::add( const setting_info_t& info ) {
		if( !info.m_name || !info.m_name[ 0 ] || !info.m_owner || !info.m_label || !info.m_description ||
		    find( info.m_name ) != invalid_setting )
			return invalid_setting;

		const bool bounded = info.m_type == setting_type_t::integer || info.m_type == setting_type_t::decimal;
		if( bounded && ( info.m_minimum > info.m_maximum || info.m_default < info.m_minimum || info.m_default > info.m_maximum ) )
			return invalid_setting;

		impl_t::entry_t entry{ };
		entry.m_info = info;
		entry.m_values.fill( info.m_type == setting_type_t::toggle ? ( info.m_default != 0.0 ? 1.0 : 0.0 ) : info.m_default );
		entry.m_texts.fill( info.m_default_text ? info.m_default_text : "" );
		m_impl->m_entries.push_back( std::move( entry ) );
		return static_cast< setting_id_t >( m_impl->m_entries.size( ) - 1 );
	}

	setting_id_t Config::find( const char* name ) const noexcept {
		if( !name )
			return invalid_setting;

		for( std::size_t index = 0; index < m_impl->m_entries.size( ); ++index )
			if( std::strcmp( m_impl->m_entries[ index ].m_info.m_name, name ) == 0 )
				return static_cast< setting_id_t >( index );
		return invalid_setting;
	}

	std::size_t Config::count( ) const noexcept {
		return m_impl->m_entries.size( );
	}

	const setting_info_t* Config::info( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry ? &entry->m_info : nullptr;
	}

	bool Config::toggle( setting_id_t setting ) const noexcept {
		return m_impl->number( setting, setting_type_t::toggle ) != 0.0;
	}

	std::int32_t Config::integer( setting_id_t setting ) const noexcept {
		return static_cast< std::int32_t >( m_impl->number( setting, setting_type_t::integer ) );
	}

	float Config::decimal( setting_id_t setting ) const noexcept {
		return static_cast< float >( m_impl->number( setting, setting_type_t::decimal ) );
	}

	std::int32_t Config::key( setting_id_t setting ) const noexcept {
		return static_cast< std::int32_t >( m_impl->number( setting, setting_type_t::key ) );
	}

	const char* Config::text( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || entry->m_info.m_type != setting_type_t::text )
			return "";

		return entry->m_texts[ m_impl->slot( *entry ) ].c_str( );
	}

	bool Config::set_toggle( setting_id_t setting, bool value ) {
		return m_impl->set_number( setting, setting_type_t::toggle, value ? 1.0 : 0.0 );
	}

	bool Config::set_integer( setting_id_t setting, std::int32_t value ) {
		return m_impl->set_number( setting, setting_type_t::integer, value );
	}

	bool Config::set_decimal( setting_id_t setting, float value ) {
		return std::isfinite( value ) && m_impl->set_number( setting, setting_type_t::decimal, value );
	}

	bool Config::set_key( setting_id_t setting, std::int32_t value ) {
		return m_impl->set_number( setting, setting_type_t::key, value );
	}

	bool Config::set_text( setting_id_t setting, const char* value ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || entry->m_info.m_type != setting_type_t::text || !value )
			return false;

		std::string& current = entry->m_texts[ m_impl->slot( *entry ) ];
		if( current != value ) {
			current = value;
			m_impl->notify( setting );
		}

		return true;
	}

	bool Config::reset( setting_id_t setting ) {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry )
			return false;

		const setting_info_t& info = entry->m_info;
		switch( info.m_type ) {
		case setting_type_t::toggle:
			return set_toggle( setting, info.m_default != 0.0 );
		case setting_type_t::text:
			return set_text( setting, info.m_default_text ? info.m_default_text : "" );
		default:
			return m_impl->set_number( setting, info.m_type, info.m_default );
		}
	}

	config_profile_t Config::profile( ) const noexcept {
		return m_impl->m_profile;
	}

	void Config::set_profile( config_profile_t profile ) {
		if( profile >= config_profile_t::count || profile == m_impl->m_profile )
			return;

		const auto previous = static_cast< std::size_t >( m_impl->m_profile );
		const auto next     = static_cast< std::size_t >( profile );
		m_impl->m_profile   = profile;
		for( std::size_t index = 0; index < m_impl->m_entries.size( ); ++index ) {
			const impl_t::entry_t& entry = m_impl->m_entries[ index ];
			if( !entry.m_info.m_per_profile )
				continue;

			const bool changed = entry.m_info.m_type == setting_type_t::text ? entry.m_texts[ previous ] != entry.m_texts[ next ]
			                                                                 : entry.m_values[ previous ] != entry.m_values[ next ];
			if( changed )
				m_impl->notify( static_cast< setting_id_t >( index ) );
		}
	}

	bool Config::add_listener( listener_fn_t listener, void* context ) noexcept {
		if( !listener )
			return false;

		impl_t::listener_t* free_slot{ };
		for( impl_t::listener_t& slot : m_impl->m_listeners ) {
			if( slot.m_function == listener && slot.m_context == context )
				return false;
			if( !slot.m_function && !free_slot )
				free_slot = &slot;
		}
		if( !free_slot )
			return false;

		*free_slot = { listener, context };
		return true;
	}

	void Config::remove_listener( listener_fn_t listener, void* context ) noexcept {
		for( impl_t::listener_t& slot : m_impl->m_listeners )
			if( slot.m_function == listener && slot.m_context == context )
				slot = { };
	}

}
