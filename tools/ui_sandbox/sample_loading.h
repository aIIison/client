#pragma once

#include "client.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"

#include "../../tests/fake_game/fake_display.h"

#include <cstdint>
#include <initializer_list>
#include <string>

// ui_sandbox --loading, --boot and --switching: the client's loading screens. --loading's load of Laser Over Goo
// moves through the engine's progress stages, two a second, and starts again at the end; with a picture it is a workshop
// map's.
namespace p2sr::sandbox {
	class SampleLoading {
	public:
		~SampleLoading( );
		SampleLoading( )                                 = default;
		SampleLoading( const SampleLoading& )            = delete;
		SampleLoading& operator=( const SampleLoading& ) = delete;

		// badge: the --badge state the tag shows; fullgame: a run's time shows; hung: a coop load that stands still, with its
		// Leave button; picture: a workshop map loads, and this file is its picture.
		bool start( const std::string& badge, bool fullgame, bool hung, const std::string& picture );

		// the boot screen, its bar easing to the stage's percentage.
		bool start_boot( const std::string& stage );

		// a restart's switching screen, for runs or instant savestates.
		bool start_switching( bool instant );

		// moves the load on; called once a frame with the sandbox's clock.
		void tick( double seconds );

	private:
		// puts these into the client.
		bool install( std::initializer_list< Component* > components );

		// a workshop map in a folder of its own, with its name, author and picture.
		void add_workshop_map( const std::string& picture );

		// frames in which nothing loads, until the Leave button shows.
		void stand_still( );

		Client                    m_client;
		tests::FakeDisplay        m_display{ m_client };
		loading::LoadingScreen&   m_screen{ m_client.get< loading::LoadingScreen >( ) };
		loading::BootScreen&      m_boot{ m_client.get< loading::BootScreen >( ) };
		loading::SwitchingScreen& m_switching{ m_client.get< loading::SwitchingScreen >( ) };
		const char*               m_level{ "sp_a2_laser_over_goo" };
		std::string               m_folder;  // the workshop map's, gone at the end
		std::int32_t              m_stage{ };
		bool                      m_hung{ };
		double                    m_last_stage{ -1.0 };  // seconds, -1 before the first tick
	};
}
