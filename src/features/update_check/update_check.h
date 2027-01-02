#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "release_check.h"
#include "settings/settings_layout.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace p2sr::update_check {
	// how far a development build's chosen install got.
	enum class dev_install_t : std::uint8_t {
		idle,        // the heading offers "Install <version>"
		confirming,  // pressed once: "Confirm install <version>"
		installing,  // downloading and checking on the worker
	};

	// the client's side of the update check: the "update_check" setting and its two companions. install queues the check once on a worker;
	// a frame listener, which exists only while it runs, takes its answer. a development build reads the offers
	// instead, for the Updates heading's button. game thread, except where it says otherwise.
	class UpdateCheck : public SelfAdding< UpdateCheck, Component > {
	public:
		static constexpr const char* section{ settings::updates_section };

		UpdateCheck( );

		// adds the settings and, with the check on, queues it.
		void        install( ) override;
		std::string status( ) const override;

		// the leaderboard's worker, which may still run the check, stops before it.
		void remove( ) override;

		// what reads the releases, before install: a test's own. null is os::http_get.
		void set_transport( fetch_fn_t fetch, void* context ) noexcept;

		// the line Settings > General shows for state.
		static std::string about_line( const check_result_t& result, bool enabled );

		// a development build's About line: the version it installs at the next start (staged), why the last
		// try failed (problem, at the download, or apply_problem, at the start), else the plain line.
		static std::string dev_line( const std::string& staged, const std::string& problem,
		                             const std::string& apply_problem );

		// the Updates heading's button on a development build for this step and version; empty for none.
		static std::string install_label( dev_install_t step, const std::string& version );

		// the Updates heading's button: the first press asks, the second downloads the offer on the worker.
		// false when there's nothing to do.
		bool press_install( );

	private:
		// what the worker runs next.
		enum class job_t : std::uint8_t {
			check,    // a release's check, at every start
			offers,   // a development build reads what it can install
			install,  // and stages the one the player confirmed
		};

		// a development build's answer from the worker.
		struct dev_result_t {
			offers_t    m_offers;
			bool        m_read{ };
			std::string m_staged;         // a chosen version staged
			std::string m_problem;        // why the download failed
			std::string m_apply_problem;  // why the boot couldn't install m_staged
		};

		// -- installing --

		// no answer yet, and nothing a development build could install.
		void reset( );

		// adds the settings and reads them; false when one can't be added.
		bool read_settings( );

		// where the releases are, or a scripted test's own address and key.
		void read_test_address( );

		// what this start asks for; false when the worker won't take it.
		bool ask( );

		// hands the worker a job, and listens to the frames until it is done.
		bool queue( job_t job );
		void stop_listening( );

		// -- the worker --

		check_options_t options( const std::atomic_bool& cancel ) const;
		void            work( const std::atomic_bool& cancel );
		void            work_check( const check_options_t& options );
		void            work_offers( const check_options_t& options );
		void            work_install( check_options_t options );

		// -- the game thread --

		void on_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );

		// a release's answer, and a development build's: the offers, or how the chosen install went.
		void deliver( );
		void deliver_dev( );

		// the toast for the answer; empty for none.
		std::string toast_line( ) const;

		// what the Updates heading offers now; null for nothing.
		const release_t* current_offer( ) const;

		void show_about( );
		void show_button( );

		// this client: its version, the folder p2sr and the core run from, and this OS's package.
		std::string           m_version;
		std::string           m_client_folder;
		const package_kind_t* m_package;

		fetch_fn_t m_fetch{ };
		void*      m_fetch_context{ };

		std::string                    m_url;
		std::string                    m_test_origin;
		std::array< std::uint8_t, 32 > m_test_key{ };
		bool                           m_has_test_key{ };
		bool                           m_prereleases{ };
		bool                           m_install{ };
		bool                           m_enabled{ };
		bool                           m_listening{ };
		bool                           m_done{ };
		check_result_t                 m_shown;

		// a development build's side, game thread only.
		setting_id_t  m_prereleases_id{ invalid_setting };
		bool          m_watching{ };   // the config listener
		bool          m_button{ };     // the heading's button is set
		bool          m_offer_pre{ };  // "Test versions too" as it is now
		bool          m_has_offers{ };
		offers_t      m_offers;
		dev_install_t m_step{ dev_install_t::idle };
		std::string   m_choice;  // the version being confirmed or installed
		std::string   m_staged;
		std::string   m_dev_problem;
		std::string   m_apply_problem;

		// the worker's job, set before it is queued, and its answer, handed over under m_mutex.
		job_t            m_job{ job_t::check };
		release_t        m_chosen;
		std::mutex       m_mutex;
		check_result_t   m_result;
		dev_result_t     m_dev;
		std::atomic_bool m_ready{ };
	};
}
