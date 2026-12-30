#include "splash.h"

#include "relaunch_linux.h"
#include "splash_messages_linux.h"
#include "user_data.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

// the startup film on Linux: a program that is nobody's child, since p2sr becomes the game (docs/re/loader.md).
namespace p2sr::os {
	namespace {
		using splash_message::message_t;
		using splash_message::question_t;

		// names the film for this process and for the game that a restart starts. process environment only.
		constexpr const char* film_variable = "P2SR_SPLASH";

		// how long the film may take to answer: it does between two pictures. that the game is ready is said only once, so
		// there it may be late.
		constexpr int answer_ms{ 200 };
		constexpr int ready_answer_ms{ 2000 };

		// how long it may take to find out whether it can play here.
		constexpr int report_ms{ 1000 };

		// true once there is something to read, or nobody is left to write it, within the time.
		bool readable( int file, int wait_ms ) {
			pollfd waiting{ file, POLLIN, 0 };
			int    ready = poll( &waiting, 1, wait_ms );
			while( ready < 0 && errno == EINTR )
				ready = poll( &waiting, 1, wait_ms );

			return ready == 1;
		}

		// a socket that never waits by itself.
		int make_socket( ) {
			return socket( AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0 );
		}

		// gives the socket the film's name; false while a film has it.
		bool take_name( int socket, const std::string& film ) {
			const sockaddr_un address = splash_message::address_of( film.c_str( ) );
			return bind( socket, reinterpret_cast< const sockaddr* >( &address ), sizeof( address ) ) == 0;
		}

		// what the film answers; 0 without one, and before it is on screen.
		std::int32_t ask( const message_t& message, int wait_ms = answer_ms ) {
			const std::string film = environment_variable( film_variable );
			if( film.empty( ) )
				return 0;

			const sockaddr_un address    = splash_message::address_of( film.c_str( ) );
			const int         connection = make_socket( );
			std::int32_t      answer{ };

			// a film that is late still reads the question.
			const bool asked =
			    connect( connection, reinterpret_cast< const sockaddr* >( &address ), sizeof( address ) ) == 0 &&
			    send( connection, &message, sizeof( message ), MSG_NOSIGNAL ) == sizeof( message );
			if( asked && readable( connection, wait_ms ) )
				recv( connection, &answer, sizeof( answer ), 0 );

			close( connection );
			return answer;
		}

		// -- its start --

		// this environment without the preloaded libraries: they are the game's, our core and Steam's overlay.
		std::vector< char* > film_environment( ) {
			constexpr char       preload[]{ "LD_PRELOAD=" };
			std::vector< char* > entries;

			for( char** entry = environ; entry && *entry; ++entry ) {
				if( std::strncmp( *entry, preload, sizeof( preload ) - 1 ) != 0 )
					entries.push_back( *entry );
			}

			entries.push_back( nullptr );
			return entries;
		}

		// what the film's program becomes, made before the fork: a copy of a threaded process can't allocate.
		struct program_t {
			std::vector< char* > m_arguments;
			std::vector< char* > m_environment;
			int                  m_socket{ };
			int                  m_report{ };
		};

		// the film's process, with nothing of this one but its two files. it prints to nowhere: whoever reads what p2sr
		// prints would wait for the film's end, too.
		[[noreturn]] void become_film( const program_t& program ) noexcept {
			setsid( );

			const int nowhere = open( "/dev/null", O_RDWR | O_CLOEXEC );
			for( const int file : { STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO } )
				dup2( nowhere, file );

			// out of the way first: one may have the other's number.
			const int own_socket = fcntl( program.m_socket, F_DUPFD, splash_message::report_file + 1 );
			const int own_report = fcntl( program.m_report, F_DUPFD, splash_message::report_file + 1 );
			close_files_on_exec( );
			dup2( own_socket, splash_message::socket_file );
			dup2( own_report, splash_message::report_file );

			execve( program.m_arguments[ 0 ], program.m_arguments.data( ), program.m_environment.data( ) );
			_exit( 127 );
		}

		// the process between ends at once, so the film isn't a child of this one: outside Steam's container p2sr becomes
		// Steam's reaper, which would wait for the film, and the film for the reaper.
		void start_program( const program_t& program ) {
			const pid_t between = fork( );
			if( between == 0 ) {
				if( fork( ) == 0 )
					become_film( program );

				_exit( 0 );
			}

			while( between > 0 && waitpid( between, nullptr, 0 ) < 0 && errno == EINTR ) {
			}
		}

		bool executable( const std::string& path ) {
			return access( path.c_str( ), X_OK ) == 0;
		}
	}

	bool splash_installed( const std::string& client_folder ) {
		const std::string film = client_folder + "/splash/film";
		return executable( client_folder + "/p2sr_splash" ) &&
		       ( access( ( film + ".webm" ).c_str( ), R_OK ) == 0 || access( ( film + ".mp4" ).c_str( ), R_OK ) == 0 );
	}

	bool start_splash( const std::string& client_folder, const std::string& user_data, std::int32_t volume,
	                   const std::string& caption, const splash_question_t* question ) {
		if( !splash_installed( client_folder ) )
			return false;

		const std::string          process = std::to_string( getpid( ) );
		std::vector< std::string > arguments{ client_folder + "/p2sr_splash", client_folder + "/splash", user_data,
		                                      std::to_string( volume ), process, caption };
		if( question )
			arguments.insert( arguments.end( ), { question->m_game_folder, std::to_string( question->m_menu_volume ) } );

		program_t program;
		program.m_environment = film_environment( );
		for( std::string& argument : arguments )
			program.m_arguments.push_back( argument.data( ) );

		program.m_arguments.push_back( nullptr );

		// its name is taken from here on, so that nobody misses a film that isn't on screen yet.
		program.m_socket = make_socket( );
		int report[ 2 ];
		if( !take_name( program.m_socket, process ) || pipe2( report, O_CLOEXEC ) != 0 ) {
			close( program.m_socket );
			return false;
		}

		program.m_report = report[ 1 ];
		start_program( program );
		close( program.m_socket );
		close( report[ 1 ] );

		// one that finds no decoder or no compositor ends without a word, and one that nobody waits for any more ends too.
		char       word{ };
		const bool plays = readable( report[ 0 ], report_ms ) && read( report[ 0 ], &word, 1 ) == 1;
		close( report[ 0 ] );

		if( plays )
			set_environment_variable( film_variable, process );

		return plays;
	}

	// -- while it plays --

	bool splash_plays( ) {
		const std::string film = environment_variable( film_variable );
		if( film.empty( ) )
			return false;

		// the film ends with its name free.
		const int  probe = make_socket( );
		const bool plays = !take_name( probe, film ) && errno == EADDRINUSE;
		close( probe );

		return plays;
	}

	bool splash_covers( ) {
		return ask( { question_t::covers } ) != 0;
	}

	choice_t wait_for_splash_answer( ) {
		constexpr std::chrono::milliseconds look_time{ 15 };

		while( splash_plays( ) ) {
			if( const std::int32_t answer = ask( { question_t::choice } ) )
				return static_cast< choice_t >( answer - 1 );

			std::this_thread::sleep_for( look_time );
		}

		return choice_t::unavailable;
	}

	void hand_over_splash( std::uint32_t process ) {
		ask( { question_t::game, static_cast< std::int32_t >( process ) } );
	}

	bool say_on_splash( const std::string& text ) {
		message_t message{ question_t::text };
		std::snprintf( message.m_text, sizeof( message.m_text ), "%s", text.c_str( ) );

		return ask( message ) != 0;
	}

	bool prepare_splash_end( ) {
		return ask( { question_t::nearly } ) != 0;
	}

	float end_splash( ) {
		return static_cast< float >( ask( { question_t::ready }, ready_answer_ms ) ) / 1000.0f;
	}

	void close_splash( ) {
		ask( { question_t::close } );
	}
}
