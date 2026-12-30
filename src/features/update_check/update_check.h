#pragma once

#include "component.h"
#include "config.h"
#include "release_check.h"
#include "settings/settings_layout.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace p2sr {
	class Events;
	class Leaderboard;
	class Ui;
	enum class toast_t : std::uint8_t;
	struct frame_event_t;

	namespace settings {
		class AboutRows;
		class SettingsScreen;
	}
}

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

		struct sources_t {
			Leaderboard*         m_leaderboard;
			Events*              m_events;
			Config*              m_config;
			Ui*                  m_ui;     // the toast; null in tests
			settings::AboutRows* m_about;  // the About line; may be null

			// the Updates heading's install button on a development build; null: none.
			settings::SettingsScreen* m_settings;
			const char*               m_user_data;
			const char*               m_version;        // this client's version
			const char*               m_client_folder;  // the folder p2sr and the core run from; null: never installs
			const package_kind_t*     m_package;        // this OS's package; null: never installs
			bool                      m_test_mode;
			fetch_fn_t                m_fetch;  // null: os::http_get
			void*                     m_fetch_context;
			std::int64_t              m_now;  // unix seconds

			// one log line when the answer arrives (console_print_line's shape); may be null.
			void ( *m_log )( void* context, const char* line );
		};

		UpdateCheck( );
		~UpdateCheck( ) override;

		void        install( ) override;
		std::string status( ) const override;

		// adds the setting and, when it is on and this is a release, queues the check. false when the setting
		// can't be added or the worker won't take the check; the About line then says the check is off.
		bool install( const sources_t& sources );

		// the leaderboard's worker, which may still run the check, stops before it.
		void remove( ) override;

		// the last answer; valid once done( ).
		bool done( ) const noexcept {
			return m_done;
		}

		const check_result_t& result( ) const noexcept {
			return m_shown;
		}

		bool enabled( ) const noexcept {
			return m_enabled;
		}

		// the line Settings > General shows for state.
		static std::string about_line( const check_result_t& result, bool enabled );

		// a development build's About line: the version it installs at the next start (staged), why the last
		// try failed (problem, at the download, or apply_problem, at the start), else the plain line.
		static std::string dev_line( const std::string& staged, const std::string& problem,
		                             const std::string& apply_problem );

		// the Updates heading's button on a development build for this step and version; empty for none.
		static std::string install_label( dev_install_t step, const std::string& version );

		// a development build's offers, once read; null before.
		const offers_t* offers( ) const noexcept {
			return m_has_offers ? &m_offers : nullptr;
		}

		dev_install_t install_step( ) const noexcept {
			return m_step;
		}

		// the chosen version staged for the next start; empty for none.
		const std::string& staged( ) const noexcept {
			return m_staged;
		}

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

		void reset( const sources_t& sources );

		// adds the settings and reads them; false when one can't be added.
		bool read_settings( Config& config );

		// where the releases are, or a scripted test's own address and key.
		void read_test_address( Config& config );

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
		void show_toast( const std::string& text, toast_t kind ) const;
		void log( const std::string& line ) const;

		sources_t                      m_sources{ };
		std::string                    m_user_data;
		std::string                    m_version;
		std::string                    m_url;
		std::string                    m_client_folder;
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
