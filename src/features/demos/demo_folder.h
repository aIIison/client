#pragma once

#include "callback.h"
#include "store.h"
#include "ticks.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

// the demos folder: the one place that gives a recording its file, and that file its row. a row only exists once its
// file is there, under the name the file really has.
namespace p2sr::demos {
	// where the game records, below the demos folder.
	inline constexpr const char* recording_folder{ "recording" };

	// deletes demos' files, as the index names them, and a run's folder with its last one. returns the ones that are gone.
	std::vector< std::string > remove_demos( const std::string& folder, const std::vector< std::string >& files );

	// one worker calls everything here but open( ) and take( ), which are the game thread's.
	class DemoFolder {
	public:
		// what became of an attempt's recording.
		struct filed_attempt_t {
			std::uint32_t m_attempt;  // the number it was filed with
			std::string   m_file;     // the name it got, empty when it couldn't be moved
		};

		// what the worker did and the index doesn't know yet: only the game thread changes the store.
		struct changes_t {
			std::vector< std::string > m_gone;   // no longer there, under this name
			std::vector< demo_t >      m_filed;  // there now
			std::vector< demo_t >      m_found;  // there without a row; whether one is a PB is still open

			std::vector< filed_attempt_t > m_attempts;
			bool                           m_stuck{ };  // a recording couldn't be moved, and waits
		};

		// before anything is recorded: looks up what an earlier game left where it recorded, for file_left( ). true when
		// there is any: no new recording may get the name of one. print may be null.
		bool open( const std::string& folder, print_fn_t print );

		// an attempt's recording gets the name in demo, or that one with a number when another demo has it.
		void file_attempt( const std::string& source, demo_t demo, std::uint32_t attempt );

		// a run's recording goes into the run's folder, which its first one takes. its row waits for the run's end.
		void file_run_demo( const std::string& source, demo_t demo );

		// the run is over. a finished one's files move into the folder with its time; ticks < 0 is a reset.
		void end_run( std::int32_t ticks, bool pb, float interval_per_tick );

		// the run that ended last, as a reset, wasn't over: its folder gets the next ones as well.
		void go_on( );

		// tries the recordings again that couldn't be moved, as every new one does first.
		void file_waiting( );

		// false when none waits. the worker's, or anyone's while it has nothing to do.
		bool waiting( ) const noexcept {
			return !m_waiting.empty( );
		}

		void remove( const std::vector< std::string >& files );

		// a recording, by its path, that never becomes a demo.
		static void discard( const std::string& recording );

		// the worker's first job: what an earlier start left undone, given the index. demos without a row get one, and a
		// finished run's that couldn't get into the folder with its time are tried again.
		void catch_up( const std::vector< demo_t >& index );

		// after it: what open( ) found. every attempt's recording that was over becomes a demo, the others go.
		void file_left( );

		// false when nothing changed.
		bool take( changes_t& changes );

	private:
		// whose a recording is, and with that where its row comes from.
		enum class owner_t {
			index,     // an attempt's, or a run's that is over
			run,       // the run's that is going
			last_game  // an earlier game's: whether it is a PB is still open
		};

		// a recording that couldn't be moved yet.
		struct waiting_t {
			std::string m_source;
			demo_t      m_demo;
			owner_t     m_owner;
		};

		// moves a recording to the name in demo, and has its row written. false when it couldn't be moved.
		bool file_recording( const std::string& source, demo_t& demo, owner_t owner );
		void add_row( const demo_t& demo, owner_t owner );

		// what couldn't be moved waits, and the console and the screen say so.
		void keep_waiting( const std::string& source, const demo_t& demo, owner_t owner );

		// a recording an earlier game left. false when there is nothing in it to keep.
		bool read_left( const std::string& source, demo_t& demo ) const;

		std::string free_name( const std::string& file ) const;
		std::string free_run_folder( const std::string& folder ) const;
		bool        run_folder_taken( const std::string& folder ) const;

		// into another folder below this one, where no file is replaced.
		std::error_code move_demo( demo_t& demo, const std::string& folder ) const;
		std::error_code move_run( std::vector< demo_t >& run, const std::string& folder ) const;
		bool            follow_run( demo_t& demo ) const;

		std::string path( const std::string& file ) const {
			return m_folder + "/" + file;
		}

		std::string m_folder;
		print_fn_t  m_print{ };

		// the run that is going: its folder, from its first file on, and its demos in play order.
		std::string           m_run_folder;
		std::vector< demo_t > m_run;

		// the one before it, for go_on( ).
		std::string           m_last_run_folder;
		std::vector< demo_t > m_last_run;

		std::vector< std::string > m_left;  // recordings of an earlier game, until file_left( )
		std::vector< waiting_t >   m_waiting;

		std::mutex          m_mutex;
		changes_t           m_changes;
		std::atomic< bool > m_changed{ };
	};
}
