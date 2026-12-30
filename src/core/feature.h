#pragma once

#include "component.h"
#include "feature_table.h"

#include <atomic>
#include <string>

// something the client does that has a switch. a feature is a class derived from Feature< itself >; its constructor says
// what its row is, whether a run may use it and what it needs, and the rest of the class does it.
namespace p2sr {
	class FeatureBase : public Component {
	public:
		const feature_info_t& info( ) const noexcept {
			return m_info;
		}

		// switched on, working and allowed in the current mode.
		bool on( ) const noexcept {
			return m_on.load( std::memory_order_relaxed );
		}

		// its row's value, whatever the mode: 0 for off.
		int value( ) const noexcept;

		// for report( ): "on", or why it isn't: "unavailable", "off", or "blocked" by the mode.
		const char* state_word( ) const noexcept;

		// the same for what only the server does: "unknown" for a coop guest, who doesn't see the host's.
		const char* server_word( ) const noexcept;

		// it went on or off.
		virtual void set_enabled( bool ) {
		}

		// what it waits for where the player is now, as its row says it; null for nothing.
		virtual const char* waits_for( ) const {
			return nullptr;
		}

		// what a performance fix has done so far, for p2sr_feature; "" for nothing.
		virtual std::string detail( ) const {
			return { };
		}

		// the client's: on( ) from now on.
		void switch_to( bool on );

		FeatureBase* as_feature( ) noexcept final {
			return this;
		}

	protected:
		// name is its row in p2sr_feature and the settings file, help what p2sr_feature says of it.
		FeatureBase( const char* name, const char* help ) noexcept;

		// its row in Settings, at the end of its section or where settings_layout has it. without a description the row
		// says the help.
		void row( const char* section, const char* label, const char* description = nullptr ) noexcept;

		void off_by_default( ) noexcept {
			m_info.m_default = 0;
		}

		// a value and not a switch; its lowest is its off.
		void range( int minimum, int maximum, int default_value ) noexcept {
			m_info.m_minimum = minimum;
			m_info.m_maximum = maximum;
			m_info.m_default = default_value;
		}

		// Run mode takes a value below this as off.
		void run_minimum( int value ) noexcept {
			m_info.m_run_minimum = value;
		}

		// p2sr_performance switches it with the others. group is the switch in Settings that stands for it and a few more
		// (settings/feature_rows.h); null for a row of its own.
		void performance( const char* group = nullptr ) noexcept {
			m_info.m_group      = feature_group_t::performance;
			m_info.m_grouped_in = group;
		}

		// it takes the place of something of the game's own.
		void frontend( ) noexcept {
			m_info.m_group = feature_group_t::frontend;
		}

		// it changes gameplay: Run mode never lets it.
		void practice_only( ) noexcept {
			m_info.m_run_status = run_status_t::practice_only;
			m_info.m_group      = feature_group_t::practice;
		}

	private:
		friend class Components;

		// while it is off it hears nothing.
		bool hears( ) const noexcept override {
			return on( );
		}

		feature_info_t   m_info{ };
		feature_t        m_which{ no_feature };
		std::atomic_bool m_on{ };
	};

	template < typename feature_t_ >
	class Feature : public SelfAdding< feature_t_, FeatureBase > {
	public:
		// its row, for what is asked by row (Client::feature_active). never in a table outside of a function: that is
		// made while the classes still add themselves, and the rows would end there.
		static feature_t which( ) {
			return component_row( Feature::entry( ) );
		}

	protected:
		Feature( const char* name, const char* help ) : SelfAdding< feature_t_, FeatureBase >{ name, help } {
		}
	};
}
