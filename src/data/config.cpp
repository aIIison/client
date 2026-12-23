#include "config_impl.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

// the settings and their values: adding, reading and changing them, and telling the listeners.

namespace p2sr {
	Config::~Config( ) = default;

	Config::Config( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	// -- what a setting can hold --

	// text and choice settings keep a string; the rest a number.
	bool Config::impl_t::stores_text( const setting_info_t& info ) noexcept {
		return info.m_type == setting_type_t::text || info.m_type == setting_type_t::choice;
	}

	// whether the setting's number has a range.
	bool Config::impl_t::bounded( const setting_info_t& info ) noexcept {
		return info.m_type == setting_type_t::integer || info.m_type == setting_type_t::decimal;
	}

	bool Config::impl_t::in_range( const setting_info_t& info, double value ) noexcept {
		return !bounded( info ) || ( value >= info.m_minimum && value <= info.m_maximum );
	}

	// a choice setting's list as it is now ends at the first null id.
	bool Config::impl_t::offered( const setting_info_t& info, const char* id ) noexcept {
		for( std::size_t index = 0; index < info.m_choice_count && info.m_choices[ index ].m_id; ++index )
			if( std::strcmp( info.m_choices[ index ].m_id, id ) == 0 )
				return true;

		return false;
	}

	// whether a setting of this type can read as the value.
	bool Config::impl_t::can_override( const setting_info_t& info, double value ) noexcept {
		switch( info.m_type ) {
		case setting_type_t::toggle:
			return value == 0.0 || value == 1.0;
		case setting_type_t::integer:
			return in_range( info, value ) && value == std::floor( value );
		case setting_type_t::decimal:
			return in_range( info, value );
		default:
			return false;
		}
	}

	// whether a value by place fits the setting.
	bool Config::impl_t::can_take( const setting_info_t& info, const setting_variant_t& variant ) noexcept {
		// text: anything; a choice only takes what its list offers.
		if( stores_text( info ) )
			return variant.m_text && ( info.m_type != setting_type_t::choice || offered( info, variant.m_text ) );

		// a key is the engine's key code, a whole number.
		if( info.m_type == setting_type_t::key )
			return std::isfinite( variant.m_value ) && variant.m_value == std::floor( variant.m_value );

		return std::isfinite( variant.m_value ) && can_override( info, variant.m_value );
	}

	bool Config::impl_t::same_variant( const variant_t& left, const variant_t& right ) {
		return left.m_place == right.m_place && left.m_value == right.m_value && left.m_text == right.m_text;
	}

	// the default of a setting that keeps a number; a toggle's is always 0 or 1.
	double Config::impl_t::default_number( const setting_info_t& info ) noexcept {
		if( info.m_type == setting_type_t::toggle )
			return info.m_default != 0.0 ? 1.0 : 0.0;

		return info.m_default;
	}

	const char* Config::impl_t::default_text( const setting_info_t& info ) noexcept {
		return info.m_default_text ? info.m_default_text : "";
	}

	void Config::impl_t::reset_entry( entry_t& entry ) {
		entry.m_value = default_number( entry.m_info );
		entry.m_text  = default_text( entry.m_info );
		entry.m_variants.clear( );
		entry.m_unfit.clear( );
	}

	// placed: the lines for its values by place, or its own.
	void Config::impl_t::drop_unfit( entry_t& entry, bool placed ) {
		const auto dropped = [ placed ]( const ini_line_t& line ) { return line.m_place.empty( ) != placed; };
		entry.m_unfit.erase( std::remove_if( entry.m_unfit.begin( ), entry.m_unfit.end( ), dropped ),
		                     entry.m_unfit.end( ) );
	}

	// -- finding, reading and changing one --

	Config::impl_t::entry_t* Config::impl_t::find( setting_id_t setting ) noexcept {
		return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
	}

	const Config::impl_t::entry_t* Config::impl_t::find( setting_id_t setting ) const noexcept {
		return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
	}

	double Config::impl_t::number( setting_id_t setting, setting_type_t type ) const noexcept {
		const entry_t* entry = find( setting );
		return entry && entry->m_info.m_type == type ? entry->read( ) : 0.0;
	}

	bool Config::impl_t::set_number( setting_id_t setting, setting_type_t type, double value ) {
		// is it a setting of this type, and does the value fit?
		entry_t* entry = find( setting );
		if( !entry || entry->m_info.m_type != type || !in_range( entry->m_info, value ) )
			return false;

		// a new value has to be saved.
		const double before = entry->read( );

		if( entry->m_value != value ) {
			m_dirty = true;
			drop_unfit( *entry, false );
		}

		entry->m_value = value;

		// behind a stand-in nobody sees the change.
		if( entry->read( ) != before )
			notify( setting );

		return true;
	}

	void Config::impl_t::notify( setting_id_t setting ) {
		for( const listener_t& listener : m_listeners )
			if( listener.m_function )
				listener.m_function( listener.m_context, setting );
	}

	// -- the settings as the client sees them --

	setting_id_t Config::add( const setting_info_t& info ) {
		// the name must be one the file can hold, and not taken.
		if( !config_name_valid( info.m_name ) || find( info.m_name ) != invalid_setting )
			return invalid_setting;

		// the settings screen shows these.
		if( !info.m_owner || !info.m_label || !info.m_description )
			return invalid_setting;

		// a number's range has to hold its default.
		if( !impl_t::in_range( info, info.m_default ) )
			return invalid_setting;

		// a choice needs a list that offers its default.
		if( info.m_type == setting_type_t::choice ) {
			const bool complete = info.m_choices && info.m_default_text;
			if( !complete || !impl_t::offered( info, info.m_default_text ) )
				return invalid_setting;
		}

		// it starts at its default.
		impl_t::entry_t entry{ };
		entry.m_info = info;
		impl_t::reset_entry( entry );

		// then takes the values the files had for it before it was added.
		std::vector< impl_t::kept_line_t >& unknown = m_impl->m_unknown;
		impl_t::apply_lines( entry, unknown );
		m_impl->m_dirty = m_impl->m_dirty || impl_t::misplaced( entry, unknown );

		// those lines have their setting now.
		const auto claimed = [ & ]( const impl_t::kept_line_t& kept ) { return kept.m_line.m_name == info.m_name; };
		unknown.erase( std::remove_if( unknown.begin( ), unknown.end( ), claimed ), unknown.end( ) );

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
		// is it a setting with text?
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !impl_t::stores_text( entry->m_info ) )
			return "";

		// a choice that isn't offered now reads as the default.
		const std::string& value = entry->m_text;
		if( entry->m_info.m_type == setting_type_t::choice && !impl_t::offered( entry->m_info, value.c_str( ) ) )
			return entry->m_info.m_default_text;

		return value.c_str( );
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
		// is it a setting with text?
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !impl_t::stores_text( entry->m_info ) || !value )
			return false;

		// a choice only takes what its list offers.
		if( entry->m_info.m_type == setting_type_t::choice && !impl_t::offered( entry->m_info, value ) )
			return false;

		if( entry->m_text == value )
			return true;

		entry->m_text   = value;
		m_impl->m_dirty = true;
		impl_t::drop_unfit( *entry, false );
		m_impl->notify( setting );

		return true;
	}

	bool Config::reset( setting_id_t setting ) {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry )
			return false;

		const setting_info_t& info = entry->m_info;
		if( impl_t::stores_text( info ) )
			return set_text( setting, impl_t::default_text( info ) );

		return m_impl->set_number( setting, info.m_type, impl_t::default_number( info ) );
	}

	bool Config::add_listener( listener_fn_t listener, void* context ) noexcept {
		if( !listener )
			return false;

		// find a free place, and make sure it isn't in the table already.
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

	bool Config::set_override( setting_id_t setting, double value ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !impl_t::can_override( entry->m_info, value ) )
			return false;

		// put the stand-in in place, and tell the listeners if that changes what is read.
		const double before = entry->read( );
		entry->m_override   = value;
		entry->m_overridden = true;

		if( entry->read( ) != before )
			m_impl->notify( setting );

		return true;
	}

	bool Config::clear_override( setting_id_t setting ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !entry->m_overridden )
			return false;

		// take the stand-in away, and tell the listeners if that changes what is read.
		const double before = entry->read( );
		entry->m_overridden = false;

		if( entry->read( ) != before )
			m_impl->notify( setting );

		return true;
	}

	bool Config::overridden( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry && entry->m_overridden;
	}

	double Config::saved( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry && !impl_t::stores_text( entry->m_info ) ? entry->m_value : 0.0;
	}

	std::size_t Config::variant_count( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry ? entry->m_variants.size( ) : 0;
	}

	bool Config::variant( setting_id_t setting, std::size_t index, setting_variant_t& variant ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || index >= entry->m_variants.size( ) )
			return false;

		const impl_t::variant_t& stored = entry->m_variants[ index ];
		variant                         = { stored.m_place.c_str( ), stored.m_value, stored.m_text.c_str( ) };

		return true;
	}

	bool Config::set_variants( setting_id_t setting, const setting_variant_t* list, std::size_t count ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || ( count && !list ) )
			return false;

		// every one has to name a place and fit the setting, or none is set.
		const bool                       text = impl_t::stores_text( entry->m_info );
		std::vector< impl_t::variant_t > variants;

		for( std::size_t index = 0; index < count; ++index ) {
			const setting_variant_t& given = list[ index ];

			std::string place = given.m_place ? given.m_place : "";
			if( !normalize_place( place ) || !impl_t::can_take( entry->m_info, given ) )
				return false;

			impl_t::variant_t& variant = variants.emplace_back( );
			variant.m_place            = std::move( place );

			if( text )
				variant.m_text = given.m_text;
			else
				variant.m_value = given.m_value;
		}

		// is it the list the setting has already?
		const std::vector< impl_t::variant_t >& before = entry->m_variants;
		if( std::equal( variants.begin( ), variants.end( ), before.begin( ), before.end( ), impl_t::same_variant ) )
			return true;

		entry->m_variants = std::move( variants );
		m_impl->m_dirty   = true;
		impl_t::drop_unfit( *entry, true );
		m_impl->notify( setting );

		return true;
	}

	void Config::set_file_order( file_order_fn_t order, void* context ) noexcept {
		m_impl->m_order         = order;
		m_impl->m_order_context = context;
	}

	std::size_t Config::skipped_count( ) const noexcept {
		return m_impl->m_skipped.size( );
	}

	const char* Config::skipped( std::size_t index ) const noexcept {
		return index < m_impl->m_skipped.size( ) ? m_impl->m_skipped[ index ].c_str( ) : nullptr;
	}
}
