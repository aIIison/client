#include "feature_settings.h"

#include "board_submit/board_submit.h"
#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "game_options/portal_funnel.h"
#include "performance_switch.h"
#include "recorded_partner/recorded_partner.h"

#include <cstddef>
#include <cstring>

// what the rows ask of the client, and where their values go.
namespace p2sr::settings {
	void FeatureSettings::install( ) {
		// the Session settings panel's rows keep their values there.
		if( !m_session_rows )
			m_session_rows.emplace( config( ) );

		use_session( &*m_session_rows );

		// load the rows' saved values, before anything reads them.
		client( ).require( install( config( ), client_sources( ) ),
		                   "feature settings: the config refused a feature row's setting" );

		m_ready_binds.set_source( engine_callback< &EngineBridge::key_binding >, &client( ) );

		listen< &FeatureSettings::on_frame >( );
	}

	// the Coop rows go back to their defaults when a coop session starts or ends. on a split-screen restart the role
	// briefly goes away, but both players are still connected.
	void FeatureSettings::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		m_session->coop( state.m_coop_role != coop_role_t::none || state.m_splitscreen );
	}

	FeatureSettings::sources_t FeatureSettings::client_sources( ) const {
		sources_t sources{ };
		sources.m_context = &client( );

		// a changed row.
		sources.m_apply           = component_callback< &FeatureSettings::apply_row >;
		sources.m_set_performance = component_callback< &FeatureSettings::set_performance >;

		// whether a row can be used, and what it says when it can't.
		sources.m_available   = member_callback< &Client::feature_available >;
		sources.m_reason      = component_callback< &FeatureSettings::unavailable_reason >;
		sources.m_need        = component_callback< &FeatureSettings::row_need >;
		sources.m_mode        = member_callback< &Client::mode >;
		sources.m_run_allowed = component_callback< &FeatureSettings::run_allowed >;
		sources.m_locked      = component_callback< &FeatureSettings::row_lock >;

		return sources;
	}

	void FeatureSettings::report( Report& report ) const {
		m_ready_binds.report( report );
	}

	// value is what counts here: a place or a hold bind may stand in for the player's own.
	void FeatureSettings::apply_row( feature_t which, int value, bool chosen ) {
		client( ).features( )[ static_cast< std::size_t >( which ) ] = value;

		// a performance row set by hand ends what switching them all off remembered.
		if( chosen && performance_row( which ) )
			get< PerformanceSwitch >( ).forget( );

		// the start applies them all at its end, and the shutdown none any more.
		if( client( ).started( ) )
			client( ).apply_enabled_state( );
	}

	const char* FeatureSettings::unavailable_reason( feature_t which ) const {
		return feature_reason( which, client( ).errors( ) );
	}

	// a feature of its own says what it waits for.
	const char* FeatureSettings::row_need( feature_t which ) const {
		const FeatureBase* const feature = client( ).components( ).feature( which );

		return feature ? feature->waits_for( ) : nullptr;
	}

	// submitting runs waits for the boards, and the recorded partner plays in challenge mode only.
	const char* FeatureSettings::row_lock( const char* setting ) const {
		if( const char* why = get< board_submit::BoardSubmit >( ).row_lock( setting ) )
			return why;

		if( client( ).game_state( ).m_challenge_mode )
			return nullptr;

		if( std::strcmp( setting, recorded_partner::row_setting ) != 0 )
			return nullptr;

		return recorded_partner::needs_challenge_mode;
	}

	// the one practice only row that some runs may switch.
	bool FeatureSettings::run_allowed( feature_t which ) const {
		using game_options::PortalFunnel;

		return which == PortalFunnel::which( ) && get< PortalFunnel >( ).run_allowed( );
	}

	void FeatureSettings::set_performance( bool on ) {
		PerformanceSwitch& performance = get< PerformanceSwitch >( );

		if( performance.works( ) )
			performance.set( on );
	}
}
