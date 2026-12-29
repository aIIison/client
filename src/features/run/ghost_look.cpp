#include "run/ghost.h"

#include "colour.h"
#include "maths.h"
#include "vector_maths.h"

#include <cmath>

// how the ghost looks: the run it stands for, its colour, and the trail, figure, model pose and label in it.
namespace p2sr::ghost {
	// -- the run it stands for --

	race_t race_for( timer::comparison_t comparison, bool pb_from_board ) noexcept {
		switch( comparison ) {
		case timer::comparison_t::world_record:
			return race_t::world_record;
		case timer::comparison_t::board_run:
			return race_t::board_run;
		default:
			return pb_from_board ? race_t::board_pb : race_t::local_pb;
		}
	}

	timer::comparison_t race_comparison( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return timer::comparison_t::world_record;
		case race_t::board_run:
			return timer::comparison_t::board_run;
		default:
			return timer::comparison_t::personal_best;
		}
	}

	const char* race_tag( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return "WR";
		case race_t::board_run:
			return "Board run";
		default:
			return "PB";
		}
	}

	std::uint32_t race_colour( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return overlay::gold;
		case race_t::board_run:
			return overlay::mint;
		default:
			return overlay::accent;
		}
	}

	bool label_shown( bool shown, float opacity ) noexcept {
		return shown ? opacity >= label_off : opacity >= label_on;
	}

	const char* race_label( race_t race ) noexcept {
		switch( race ) {
		case race_t::world_record:
			return "WR";
		case race_t::board_run:
			return "board run";
		default:
			return "PB";
		}
	}

	// -- the shapes --

	namespace {
		// the figure, in units over the feet: a body as tall as the standing player's shoulders and as wide as its
		// hull, a head at eye height, and the trail through its middle. ducked, it is as tall as the ducked hull (36
		// units).
		constexpr float body_radius{ 14.0f };
		constexpr float body_bottom{ 14.0f };
		constexpr float body_top{ 40.0f };
		constexpr float ducked_body_top{ 16.0f };
		constexpr float head_radius{ 8.5f };
		constexpr float head_height{ 63.0f };
		constexpr float ducked_head_height{ 28.0f };
		constexpr float beam_length{ 16.0f };
		constexpr float beam_width{ 5.0f };
		constexpr float trail_height{ 30.0f };
		constexpr float trail_width{ 20.0f };

		// the label: over the head, standing or ducked.
		constexpr float label_height{ 84.0f };
		constexpr float ducked_label_height{ 48.0f };

		// in the race's colour (race_colour): a flat fill at half opacity,
		// an outline halfway to white, and the trail.
		constexpr std::int32_t fill_alpha{ 0x80 };
		constexpr std::int32_t rim_alpha{ 0xE6 };
		constexpr std::int32_t trail_alpha{ 0x80 };

		// a ghost slower than this stands, in units a second.
		constexpr float moving_speed{ 15.0f };

		// one channel of a colour (shift 16 red, 8 green, 0 blue) times scale.
		std::uint32_t channel( std::uint32_t colour, std::uint32_t shift, float scale ) noexcept {
			return static_cast< std::uint32_t >( static_cast< float >( ( colour >> shift ) & 0xFFu ) * scale + 0.5f )
			       << shift;
		}

		// halfway to white.
		std::uint32_t lighter( std::uint32_t colour ) noexcept {
			std::uint32_t light{ };

			for( const std::uint32_t shift : { 16u, 8u, 0u } )
				light |= ( ( ( ( colour >> shift ) & 0xFFu ) + 0xFFu ) / 2u ) << shift;

			return light;
		}

		// the player model's tint. the game brightens the model's colour on its way to the screen (about 1.5 times, so
		// the accent's blue clips and it turns cyan, measured in game), so it is tinted with the race's colour at
		// about half its brightness to look like the trail.
		std::uint32_t model_colour( race_t race ) noexcept {
			const std::uint32_t colour = race_colour( race );
			const std::uint32_t tint   = channel( colour, 16, 0.5f ) | channel( colour, 8, 0.5f ) |
			                           channel( colour, 0, 0.5f );

			return with_alpha( tint, fill_alpha );
		}

		vector_t above( const vector_t& feet, float height ) noexcept {
			return { feet.m_x, feet.m_y, feet.m_z + height };
		}
	}

	bool in_air( const sample_t* samples, std::size_t count, std::size_t at ) noexcept {
		const bool air = samples[ at ].m_airborne;

		// from where it has been so, but no further back than it takes to count.
		std::size_t first = at;
		while( first > 0 && samples[ first - 1 ].m_airborne == air &&
		       samples[ at ].m_tick - samples[ first ].m_tick < settled_ticks )
			--first;

		// to where that changes.
		std::size_t after = at + 1;
		while( after < count && samples[ after ].m_airborne == air &&
		       samples[ after ].m_tick - samples[ first ].m_tick < settled_ticks )
			++after;

		const bool settled = after == count || samples[ after ].m_tick - samples[ first ].m_tick >= settled_ticks;
		return settled ? air : !air;
	}

	player_pose_t ghost_pose( const sample_t& sample, const vector_t& velocity, double seconds, float opacity,
	                          race_t race ) noexcept {
		player_pose_t pose{ };
		pose.m_position = sample.m_position;
		pose.m_yaw      = sample.m_angles.m_y;

		// which way it moves, seen from where it faces.
		const float speed  = across( velocity );
		const bool  moving = speed > moving_speed;
		if( moving ) {
			const float yaw = pose.m_yaw * radians_per_degree;
			const float x   = velocity.m_x / speed;
			const float y   = velocity.m_y / speed;
			pose.m_move_x   = x * std::cos( yaw ) + y * std::sin( yaw );
			pose.m_move_y   = x * std::sin( yaw ) - y * std::cos( yaw );
		}

		// what it does there.
		if( sample.m_airborne )
			pose.m_animation = player_animation_t::air;
		else if( sample.m_ducked )
			pose.m_animation = moving ? player_animation_t::crouch_walk : player_animation_t::crouch;
		else
			pose.m_animation = moving ? player_animation_t::run : player_animation_t::stand;

		// how far through the animation it is: a turn takes 1.2 s moving, 3 s standing.
		const double turns = seconds / ( moving ? 1.2 : 3.0 );
		pose.m_cycle       = static_cast< float >( turns - std::floor( turns ) );
		pose.m_colour      = scale_alpha( model_colour( race ), opacity );

		return pose;
	}

	double ghost_clock( double clock, std::int32_t tick, float frame_time, float interval ) noexcept {
		const double latest = static_cast< double >( tick );
		if( !( clock >= latest - 2.0 && clock <= latest ) )
			return latest;

		if( interval > 0.0f && frame_time > 0.0f )
			clock += static_cast< double >( frame_time ) / static_cast< double >( interval );

		// within the tick before the attempt's.
		if( clock < latest - 1.0 )
			return latest - 1.0;

		return clock > latest ? latest : clock;
	}

	float ghost_opacity( float distance ) noexcept {
		// gone within 32 units (the camera is inside it), whole from 112;
		// from 768 out it fades to half by 2560.
		return overlay::smooth( 32.0f, 112.0f, distance ) *
		       ( 1.0f - 0.5f * overlay::smooth( 768.0f, 2560.0f, distance ) );
	}

	void draw_trail( WorldDraw& draw, const vector_t& position, const vector_t* trail, std::size_t trail_count,
	                 float opacity, race_t race ) noexcept {
		const std::uint32_t trail_colour = with_alpha( race_colour( race ), trail_alpha );

		// a ribbon through the points it passed, narrowing and fading out.
		vector_t from = above( position, trail_height );

		for( std::size_t point = 0; trail && point < trail_count; ++point ) {
			const vector_t to       = above( trail[ point ], trail_height );
			const float    near_end = 1.0f - static_cast< float >( point ) / static_cast< float >( trail_count );
			const float    far_end  = 1.0f - static_cast< float >( point + 1 ) / static_cast< float >( trail_count );
			draw.add_ribbon( draw_layer_t::ghost, from, to, trail_width * near_end, trail_width * far_end,
			                 scale_alpha( trail_colour, opacity * near_end ),
			                 scale_alpha( trail_colour, opacity * far_end ) );
			from = to;
		}
	}

	void draw_figure( WorldDraw& draw, const vector_t& position, const vector_t& angles, bool ducked, float opacity,
	                  race_t race ) noexcept {
		const std::uint32_t colour = race_colour( race );
		const std::uint32_t fill   = scale_alpha( with_alpha( colour, fill_alpha ), opacity );
		const std::uint32_t edge   = with_alpha( lighter( colour ), rim_alpha );
		const std::uint32_t rim    = scale_alpha( edge, opacity );

		// the body, then the head.
		const vector_t head = above( position, ducked ? ducked_head_height : head_height );
		draw.add_capsule( draw_layer_t::ghost, above( position, body_bottom ),
		                  above( position, ducked ? ducked_body_top : body_top ), body_radius, fill, rim );
		draw.add_capsule( draw_layer_t::ghost, head, head, head_radius, fill, rim );

		// a short beam from the head along its view.
		const float    pitch = angles.m_x * radians_per_degree;
		const float    yaw   = angles.m_y * radians_per_degree;
		const vector_t view{ std::cos( pitch ) * std::cos( yaw ), std::cos( pitch ) * std::sin( yaw ),
		                     -std::sin( pitch ) };
		const vector_t start{ head.m_x + view.m_x * head_radius, head.m_y + view.m_y * head_radius,
		                      head.m_z + view.m_z * head_radius };
		const vector_t end{ start.m_x + view.m_x * beam_length, start.m_y + view.m_y * beam_length,
		                    start.m_z + view.m_z * beam_length };
		draw.add_ribbon( draw_layer_t::ghost, start, end, beam_width, 0.0f, rim, rim & 0x00FFFFFFu );
	}

	void draw_label( WorldDraw& draw, const vector_t& position, bool ducked, race_t race ) noexcept {
		const char* tag = race_tag( race );
		draw.add_label( draw_layer_t::ghost, above( position, ducked ? ducked_label_height : label_height ), tag,
		                race_colour( race ), text_key( tag ) );
	}
}
