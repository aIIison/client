#include "demo_stamps.h"

#include "bridge/engine_bridge.h"
#include "client.h"

// what happens in the level, in a demo: entity inputs in groups, and each of the rest as it comes.
namespace p2sr::demos {
	namespace {
		// a group of inputs goes out after this many ticks at the latest.
		constexpr std::int32_t group_ticks{ 60 };
	}

	// also after a savestate load took the file back: what is there is told anew, and what waited is of a time that is
	// undone.
	void DemoStamps::start_gameplay( ) {
		m_inputs.clear( );
		m_sight_written = false;
		game( ).gameplay( ).look_again( );
	}

	// what the server says, a guest's client doesn't hear.
	gameplay_sight_t DemoStamps::sight_now( ) const {
		constexpr const char* guest_reason{ "a guest doesn't see the server" };
		constexpr const char* hook_reason{ "the client didn't find it in this version of the game" };

		const Events& events = this->events( );

		gameplay_sight_t sight{ };
		sight.m_role = client( ).game_state( ).m_coop_role;

		if( sight.m_role == coop_role_t::guest ) {
			sight.m_inputs     = guest_reason;
			sight.m_portals    = guest_reason;
			sight.m_crouch_fly = guest_reason;

			return sight;
		}

		sight.m_inputs     = events.available( event_t::entity_input ) ? nullptr : hook_reason;
		sight.m_crouch_fly = events.available( event_t::crouch_fly ) ? nullptr : hook_reason;
		sight.m_portals    = events.available( event_t::portal_placed ) ? game( ).gameplay( ).portals_problem( ) : hook_reason;

		return sight;
	}

	void DemoStamps::follow_gameplay( ) {
		const std::int32_t ticks = m_tick - m_inputs.first_tick( );

		if( ticks < 0 || ticks >= group_ticks )
			write_inputs( );

		// what the client sees, once it is in a level.
		if( !m_playing )
			return;

		const gameplay_sight_t sight = sight_now( );

		if( m_sight_written && sight == m_sight )
			return;

		m_sight         = sight;
		m_sight_written = true;
		write( stamp::gameplay_sight( sight ), stream_t::gameplay );
	}

	// -- entity inputs --

	void DemoStamps::entity_input( const seen_input_t& input ) {
		if( !watching( ) || m_inputs.add( input ) )
			return;

		write_inputs( );
		m_inputs.add( input );
	}

	void DemoStamps::write_inputs( ) {
		if( m_inputs.empty( ) )
			return;

		write( m_inputs.message( ), stream_t::entity_inputs );
		m_inputs.clear( );
	}

	// -- the rest --

	void DemoStamps::portal_seen( const seen_portal_t& portal ) {
		write( stamp::portal( portal ), stream_t::gameplay );
	}

	void DemoStamps::crouch_fly_seen( const seen_crouch_fly_t& crouch_fly ) {
		write( stamp::crouch_fly( crouch_fly ), stream_t::gameplay );
	}

	// comes before the timer's stop, which ends the run.
	void DemoStamps::challenge_finished( const cm_finish_t& finish, std::int32_t tick ) {
		m_finish_told = true;
		write( stamp::challenge_finish( finish, tick ), stream_t::gameplay );
	}

	// the partner's client ends a guest's run before the guest sees its end.
	void DemoStamps::partner_finished( const timer_finish_event_t& event ) {
		const bool challenge = event.m_timer == timer_kind_t::challenge_mode && m_challenge.m_running;

		if( challenge && !m_finish_told && m_sight.m_role == coop_role_t::guest )
			write( stamp::challenge_finish( { finish_source_t::partner }, m_tick ), stream_t::gameplay );
	}

	void DemoStamps::serial_applied( std::int32_t slot, std::int32_t serial ) {
		write( stamp::entity_serial( slot, serial, m_tick ), stream_t::gameplay );
	}
}
