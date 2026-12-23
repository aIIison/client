#include "trigger_editor.h"

#include "files.h"
#include "text.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::triggers {
	namespace {
		constexpr float degrees_to_radians{ 3.14159265f / 180.0f };

		vector_t add( const vector_t& a, const vector_t& b ) noexcept {
			return { a.m_x + b.m_x, a.m_y + b.m_y, a.m_z + b.m_z };
		}

		vector_t scaled( const vector_t& a, float by ) noexcept {
			return { a.m_x * by, a.m_y * by, a.m_z * by };
		}

		float dot( const vector_t& a, const vector_t& b ) noexcept {
			return a.m_x * b.m_x + a.m_y * b.m_y + a.m_z * b.m_z;
		}

		// a face handle's axis in the world (unit length, pointing out of
		// the face) and the zone's half size along it.
		vector_t face_axis( const zone_t& zone, handle_t handle, float& half ) noexcept {
			const float radians = zone.m_angle * degrees_to_radians;
			const float cosine  = std::cos( radians );
			const float sine    = std::sin( radians );

			switch( handle ) {
			case handle_t::right:
			case handle_t::left:
				half = zone.m_size.m_x / 2.0f;

				return handle == handle_t::right ? vector_t{ cosine, sine, 0.0f } : vector_t{ -cosine, -sine, 0.0f };
			case handle_t::front:
			case handle_t::back:
				half = zone.m_size.m_y / 2.0f;

				return handle == handle_t::front ? vector_t{ -sine, cosine, 0.0f } : vector_t{ sine, -cosine, 0.0f };
			case handle_t::top:
			case handle_t::bottom:
				half = zone.m_size.m_z / 2.0f;

				return { 0.0f, 0.0f, handle == handle_t::top ? 1.0f : -1.0f };
			default:
				half = 0.0f;

				return { };
			}
		}

		// the size component a face handle changes.
		float& face_size( zone_t& zone, handle_t handle ) noexcept {
			if( handle == handle_t::right || handle == handle_t::left )
				return zone.m_size.m_x;

			if( handle == handle_t::front || handle == handle_t::back )
				return zone.m_size.m_y;

			return zone.m_size.m_z;
		}

		// an angle in [0, 360).
		float wrap_degrees( float degrees ) noexcept {
			degrees = std::fmod( degrees, 360.0f );
			return degrees < 0.0f ? degrees + 360.0f : degrees;
		}
	}

	// ---- zones ------------------------------------------------------------------

	zone_t zone_at( const vector_t& feet ) noexcept {
		return { { feet.m_x, feet.m_y, feet.m_z + dropped_zone_size.m_z / 2.0f }, dropped_zone_size, 0.0f };
	}

	vector_t handle_point( const zone_t& zone, handle_t handle ) noexcept {
		float          half{ };
		const vector_t axis = face_axis( zone, handle, half );

		return add( zone.m_center, scaled( axis, half ) );
	}

	handle_t pick_handle( const zone_t& zone, const view_matrix_t& view, float width, float height, float x, float y,
	                      float radius ) noexcept {
		handle_t found   = handle_t::count;
		float    nearest = radius * radius;

		for( std::size_t index = 0; index < static_cast< std::size_t >( handle_t::count ); ++index ) {
			const auto handle = static_cast< handle_t >( index );
			float      screen_x{ };

			float screen_y{ };
			if( !world_to_screen( view, handle_point( zone, handle ), width, height, screen_x, screen_y ) )
				continue;

			const float distance = ( screen_x - x ) * ( screen_x - x ) + ( screen_y - y ) * ( screen_y - y );
			if( distance <= nearest ) {
				nearest = distance;
				found   = handle;
			}
		}

		return found;
	}

	float zone_distance( const zone_t& zone, const vector_t& ray_origin, const vector_t& ray_direction ) noexcept {
		const vector_t from{ ray_origin.m_x - zone.m_center.m_x, ray_origin.m_y - zone.m_center.m_y,
		                     ray_origin.m_z - zone.m_center.m_z };
		float          enter = -1e9f;
		float          leave = 1e9f;

		for( const handle_t side : { handle_t::right, handle_t::front, handle_t::top } ) {
			float          half{ };
			const vector_t axis  = face_axis( zone, side, half );
			const float    place = dot( from, axis );

			const float speed = dot( ray_direction, axis );
			if( std::fabs( speed ) < 1e-6f ) {
				if( std::fabs( place ) > half )
					return -1.0f;

				continue;
			}

			const float one   = ( -half - place ) / speed;
			const float other = ( half - place ) / speed;
			enter             = std::fmax( enter, std::fmin( one, other ) );
			leave             = std::fmin( leave, std::fmax( one, other ) );
		}

		if( enter > leave || leave < 0.0f )
			return -1.0f;

		return enter >= 0.0f ? enter : leave;
	}

	bool drag_handle( zone_t& zone, handle_t handle, const vector_t& ray_origin,
	                  const vector_t& ray_direction ) noexcept {
		if( handle == handle_t::centre ) {
			// where the ray meets the horizontal plane through the centre.
			if( std::fabs( ray_direction.m_z ) < 1e-4f )
				return false;

			const float distance = ( zone.m_center.m_z - ray_origin.m_z ) / ray_direction.m_z;
			if( distance < 0.0f )
				return false;

			zone.m_center.m_x = ray_origin.m_x + ray_direction.m_x * distance;
			zone.m_center.m_y = ray_origin.m_y + ray_direction.m_y * distance;

			return true;
		}

		if( handle >= handle_t::count )
			return false;

		// the point of the axis line (centre + t * axis) nearest the ray.
		float          half{ };
		const vector_t axis      = face_axis( zone, handle, half );
		const vector_t offset    = { zone.m_center.m_x - ray_origin.m_x, zone.m_center.m_y - ray_origin.m_y,
		                             zone.m_center.m_z - ray_origin.m_z };
		const float    along     = dot( axis, ray_direction );
		const float    reach     = dot( ray_direction, ray_direction );
		const float    axis_part = dot( axis, offset );
		const float    ray_part  = dot( ray_direction, offset );

		const float divisor = reach - along * along;
		if( std::fabs( divisor ) < 1e-6f * reach )
			return false;

		// the face moves to t; the opposite one stays at -half.
		float t = ( along * ray_part - reach * axis_part ) / divisor;
		if( t + half < min_zone_size )
			t = min_zone_size - half;

		face_size( zone, handle ) = t + half;
		zone.m_center             = add( zone.m_center, scaled( axis, ( t - half ) / 2.0f ) );

		return true;
	}

	// ---- the inputs that just fired -------------------------------------------------

	void InputLog::add( const entity_input_event_t& event ) noexcept {
		logged_input_t input{ };
		copy_text( input.m_target_name, event.m_target_name );
		copy_text( input.m_class_name, event.m_class_name );
		copy_text( input.m_input_name, event.m_input_name );
		copy_text( input.m_parameter, event.m_parameter );
		input.m_tick = event.m_tick;

		// the same input again moves to the front; otherwise the oldest goes.
		std::size_t last = m_count < capacity ? m_count : capacity - 1;

		for( std::size_t index = 0; index < m_count; ++index ) {
			const logged_input_t& old = m_inputs[ index ];
			if( std::strcmp( old.m_target_name, input.m_target_name ) == 0 &&
			    std::strcmp( old.m_class_name, input.m_class_name ) == 0 &&
			    std::strcmp( old.m_input_name, input.m_input_name ) == 0 &&
			    std::strcmp( old.m_parameter, input.m_parameter ) == 0 ) {
				last = index;
				break;
			}
		}

		if( last == m_count )
			++m_count;

		for( std::size_t index = last; index > 0; --index )
			m_inputs[ index ] = m_inputs[ index - 1 ];

		m_inputs[ 0 ] = input;
	}

	// ---- the set being edited ---------------------------------------------------

	void Editor::begin( const char* map, const trigger_set_t* set, set_origin_t origin ) {
		m_map = map ? map : "";

		if( set ) {
			m_set    = *set;
			m_origin = origin;
		}
		else {
			m_set        = { };
			m_set.m_name = m_map;
			m_set.m_maps = { m_map };
			m_origin     = set_origin_t::none;
		}

		m_dirty    = false;
		m_selected = m_set.m_rules.empty( ) ? -1 : 0;
		m_undo.clear( );
		seal( );
	}

	// the undo steps stay: after an import is kept, undo puts back the set
	// from before it.
	void Editor::replace( const trigger_set_t& set, bool dirty ) {
		m_set      = set;
		m_dirty    = dirty;
		m_selected = m_set.m_rules.empty( ) ? -1 : 0;
	}

	bool Editor::set_name( const char* name ) {
		if( !name || !name[ 0 ] )
			return false;

		if( m_set.m_name != name ) {
			m_set.m_name = name;
			m_dirty      = true;
		}

		return true;
	}

	void Editor::end( ) {
		m_map.clear( );
		m_set      = { };
		m_origin   = set_origin_t::none;
		m_dirty    = false;
		m_selected = -1;
		m_undo.clear( );
		seal( );
	}

	bool Editor::select( std::int32_t index ) noexcept {
		if( index < -1 || ( index >= 0 && static_cast< std::size_t >( index ) >= m_set.m_rules.size( ) ) )
			return false;

		m_selected = index;
		return true;
	}

	const zone_t* Editor::selected_zone( ) const noexcept {
		if( m_selected < 0 || static_cast< std::size_t >( m_selected ) >= m_set.m_rules.size( ) )
			return nullptr;

		const rule_t& rule = m_set.m_rules[ static_cast< std::size_t >( m_selected ) ];
		return has_zone( rule.m_kind ) ? &rule.m_zone : nullptr;
	}

	bool Editor::add_zone( const vector_t& feet ) {
		if( m_set.m_rules.size( ) >= Matcher::max_rules )
			return false;

		rule_t rule;
		rule.m_name = numbered_name( "Split" );
		rule.m_kind = rule_kind_t::zone;
		rule.m_zone = zone_at( feet );
		append( std::move( rule ) );

		return true;
	}

	bool Editor::add_crouch_fly( ) {
		if( m_set.m_rules.size( ) >= Matcher::max_rules )
			return false;

		rule_t rule;
		rule.m_name   = numbered_name( "Crouch fly" );
		rule.m_kind   = rule_kind_t::crouch_fly;
		rule.m_action = action_t::split;
		rule.m_player = 0;
		append( std::move( rule ) );

		return true;
	}

	bool Editor::add_input( const logged_input_t& input ) {
		if( m_set.m_rules.size( ) >= Matcher::max_rules || !input.m_input_name[ 0 ] ||
		    ( !input.m_target_name[ 0 ] && !input.m_class_name[ 0 ] ) )
			return false;

		// a named entity is matched by its name, an unnamed one by its class.
		rule_t rule;
		rule.m_kind = rule_kind_t::entity;

		rule.m_target_name = input.m_target_name;
		if( !input.m_target_name[ 0 ] )
			rule.m_class_name = input.m_class_name;

		rule.m_input_name    = input.m_input_name;
		rule.m_parameter     = input.m_parameter;
		rule.m_has_parameter = input.m_parameter[ 0 ] != '\0';
		rule.m_name = unique_name( ( input.m_target_name[ 0 ] ? rule.m_target_name : rule.m_class_name ) + " " +
		                           rule.m_input_name );
		append( std::move( rule ) );

		return true;
	}

	void Editor::append( rule_t rule ) {
		remember( "Added " + rule.m_name );
		m_set.m_rules.push_back( std::move( rule ) );
		m_selected = static_cast< std::int32_t >( m_set.m_rules.size( ) - 1 );
		m_dirty    = true;
	}

	bool Editor::remove( std::size_t index ) {
		if( index >= m_set.m_rules.size( ) )
			return false;

		const std::string name = m_set.m_rules[ index ].m_name;
		remember( "Removed " + name );
		m_set.m_rules.erase( m_set.m_rules.begin( ) + static_cast< std::ptrdiff_t >( index ) );

		for( rule_t& rule : m_set.m_rules ) {
			if( rule.m_after == name )
				rule.m_after.clear( );
		}

		const auto count = static_cast< std::int32_t >( m_set.m_rules.size( ) );
		if( m_selected >= count )
			m_selected = count - 1;

		m_dirty = true;
		return true;
	}

	bool Editor::reorder( std::size_t index, std::int32_t by ) {
		const auto target = static_cast< std::int64_t >( index ) + by;
		if( index >= m_set.m_rules.size( ) || target < 0 ||
		    target >= static_cast< std::int64_t >( m_set.m_rules.size( ) ) )
			return false;

		remember( "Moved " + m_set.m_rules[ index ].m_name + ( by < 0 ? " up" : " down" ) );
		rule_t rule = std::move( m_set.m_rules[ index ] );
		m_set.m_rules.erase( m_set.m_rules.begin( ) + static_cast< std::ptrdiff_t >( index ) );
		m_set.m_rules.insert( m_set.m_rules.begin( ) + static_cast< std::ptrdiff_t >( target ), std::move( rule ) );
		m_selected = static_cast< std::int32_t >( target );
		m_dirty    = true;

		return true;
	}

	bool Editor::rename( std::size_t index, const char* name ) {
		if( index >= m_set.m_rules.size( ) || !name || !name[ 0 ] || name_taken( name, index ) )
			return false;

		std::string& current = m_set.m_rules[ index ].m_name;
		if( current == name )
			return true;

		remember( "Renamed " + current, merge_t::rename, index );

		for( rule_t& rule : m_set.m_rules ) {
			if( rule.m_after == current )
				rule.m_after = name;
		}

		current = name;
		m_dirty = true;

		return true;
	}

	bool Editor::set_action( std::size_t index, action_t action ) {
		if( index >= m_set.m_rules.size( ) || action >= action_t::count )
			return false;

		rule_t& rule = m_set.m_rules[ index ];
		if( rule.m_action == action )
			return true;

		remember( "Changed " + rule.m_name + "'s action" );
		rule.m_action = action;
		m_dirty       = true;

		return true;
	}

	bool Editor::set_zone( std::size_t index, const zone_t& zone ) {
		return apply_zone( index, zone, merge_t::zone, "Changed " );
	}

	bool Editor::apply_zone( std::size_t index, const zone_t& zone, merge_t merge, const char* verb ) {
		rule_t* rule = zone_rule( index );
		if( !rule || !( zone.m_size.m_x > 0.0f ) || !( zone.m_size.m_y > 0.0f ) || !( zone.m_size.m_z > 0.0f ) )
			return false;

		remember( verb + rule->m_name + ( merge == merge_t::zone ? "'s zone" : "" ), merge, index );
		rule->m_zone         = zone;
		rule->m_zone.m_angle = wrap_degrees( zone.m_angle );
		m_dirty              = true;

		return true;
	}

	bool Editor::move_zone( std::size_t index, const vector_t& by ) {
		const rule_t* rule = zone_rule( index );
		if( !rule )
			return false;

		zone_t zone   = rule->m_zone;
		zone.m_center = add( zone.m_center, by );

		return set_zone( index, zone );
	}

	bool Editor::rotate_zone( std::size_t index, float degrees ) {
		const rule_t* rule = zone_rule( index );
		if( !rule )
			return false;

		zone_t zone = rule->m_zone;
		zone.m_angle += degrees;

		return apply_zone( index, zone, merge_t::turn, "Turned " );
	}

	bool Editor::save( const char* user_data, std::string& error ) {
		error.clear( );

		if( !editing( ) || !user_data || !user_data[ 0 ] ) {
			error = "nothing is being edited";
			return false;
		}

		if( !validate( m_set, error ) )
			return false;

		// only ever the user's own file: the base set stays as installed.
		const std::string path = user_path( user_data, m_map.c_str( ) );
		std::error_code   folder_error;
		std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), folder_error );

		if( !write_file( path, write_set( m_set ) ) ) {
			error = path + " couldn't be written";
			return false;
		}

		m_origin = set_origin_t::user;
		m_dirty  = false;

		// the file holds this set now: any step back differs from it.
		for( undo_step_t& step : m_undo )
			step.m_dirty = true;

		seal( );
		return true;
	}

	const std::string& Editor::undo_label( ) const noexcept {
		static const std::string none;
		return m_undo.empty( ) ? none : m_undo.back( ).m_label;
	}

	bool Editor::undo( ) {
		if( m_undo.empty( ) )
			return false;

		undo_step_t& step = m_undo.back( );
		m_set             = std::move( step.m_set );
		m_selected        = step.m_selected;
		m_dirty           = step.m_dirty;
		m_undo.pop_back( );
		seal( );

		return true;
	}

	void Editor::remember( std::string label, merge_t merge, std::size_t index ) {
		if( merge != merge_t::none && merge == m_merge && index == m_merge_index && !m_undo.empty( ) )
			return;

		if( m_undo.size( ) >= undo_depth )
			m_undo.erase( m_undo.begin( ) );

		m_undo.push_back( { m_set, m_selected, m_dirty, std::move( label ) } );
		m_merge       = merge;
		m_merge_index = index;
	}

	rule_t* Editor::zone_rule( std::size_t index ) noexcept {
		if( index >= m_set.m_rules.size( ) || !has_zone( m_set.m_rules[ index ].m_kind ) )
			return nullptr;

		return &m_set.m_rules[ index ];
	}

	bool Editor::name_taken( const std::string& name, std::size_t except ) const noexcept {
		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			if( index != except && m_set.m_rules[ index ].m_name == name )
				return true;
		}

		return false;
	}

	std::string Editor::numbered_name( const std::string& name ) const {
		std::size_t number = 1;
		while( name_taken( name + " " + std::to_string( number ), m_set.m_rules.size( ) ) )
			++number;

		return name + " " + std::to_string( number );
	}

	std::string Editor::unique_name( const std::string& name ) const {
		std::string candidate = name;
		for( std::size_t number = 2; name_taken( candidate, m_set.m_rules.size( ) ); ++number )
			candidate = name + " " + std::to_string( number );

		return candidate;
	}

	// ---- the world overlay ------------------------------------------------------

	void draw_set( WorldDraw& draw, const trigger_set_t& set, std::int32_t selected, bool handles ) noexcept {
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t& rule = set.m_rules[ index ];
			if( !has_zone( rule.m_kind ) )
				continue;

			const bool          chosen = static_cast< std::int32_t >( index ) == selected;
			const std::uint32_t colour = chosen                               ? selected_colour
			                             : rule.m_kind == rule_kind_t::portal ? portal_colour
			                                                                  : zone_colour;
			const zone_t&       zone   = rule.m_zone;
			const std::uint32_t key    = text_key( rule.m_name.c_str( ) );
			const vector_t label{ zone.m_center.m_x, zone.m_center.m_y, zone.m_center.m_z + zone.m_size.m_z / 2.0f };

			if( !draw.add_box( draw_layer_t::triggers, zone.m_center, zone.m_size, zone.m_angle, colour, key,
			                   chosen ) ||
			    !draw.add_label( draw_layer_t::triggers, label, rule.m_name.c_str( ), colour, key, chosen ) )
				return;

			if( !chosen || !handles )
				continue;

			for( std::size_t handle = 0; handle < static_cast< std::size_t >( handle_t::count ); ++handle ) {
				if( !draw.add_dot( draw_layer_t::triggers, handle_point( zone, static_cast< handle_t >( handle ) ),
				                   handle_radius, overlay::text, selected_colour, key ) )
					return;
			}
		}
	}
}
