#pragma once

#include "feature.h"
#include "tier1/convar.h"

namespace p2sr {

	// every performance row (FeatureBase::performance) off at once and on again: p2sr_performance, for players' scripts
	// and the benchmarks, and the switch in Settings.
	class PerformanceSwitch : public SelfAdding< PerformanceSwitch, Component > {
	public:
		PerformanceSwitch( );

		void install( ) override;

		// off remembers each row's value, and on brings those back, or the defaults without any.
		void set( bool on );

		// a performance row was set by hand (p2sr_feature), so on brings back the defaults instead of the remembered
		// values.
		void forget( ) noexcept {
			m_off = false;
		}

	private:
		// p2sr_performance 0|1.
		static void command( const sdk::CCommand& command );

		// whether any performance row does something now.
		bool any_on( ) const;

		// the rows it switched off.
		feature_values_t m_saved{ };
		bool             m_off{ };
	};

}
