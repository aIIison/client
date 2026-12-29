#pragma once

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

// the SAR setup import's reader: runs a player's cfg files as the game with SAR would at its start, with no
// engine, and keeps what they set; what it can't follow is listed with why. press( ) plays a key press later.
// only the meaning of the commands is SAR's (its docs and runners' configs); the code is our own. never per frame.
namespace p2sr::sar_import {
	// where a command came from: a file as exec names it ("srconfigs/aliases.cfg") and its line.
	struct origin_t {
		std::string m_file;
		std::size_t m_line{ };
	};

	// an alias (alias, sar_alias) or a sar_function.
	struct definition_t {
		std::string m_body;
		bool        m_sar{ };       // made by SAR: it is gone without SAR
		bool        m_function{ };  // a sar_function: $1... are its arguments
		bool        m_srconfigs{ };
		origin_t    m_origin;
	};

	// a cvar given a value, game or SAR (sar_...).
	struct cvar_line_t {
		std::string m_name;
		std::string m_value;
		origin_t    m_origin;
		bool        m_sar{ };  // only SAR ran it (cond, sar_function, sar_on_config_exec...)
		bool        m_srconfigs{ };
	};

	// a sar_on_load command, as it runs at each load.
	struct load_line_t {
		std::string m_command;
		origin_t    m_origin;
		bool        m_srconfigs{ };
	};

	// something the reader can't carry over, and why.
	struct note_t {
		std::string m_what;
		std::string m_reason;
		origin_t    m_origin;
		bool        m_srconfigs{ };
	};

	// a bind a file makes: it is made again at every start.
	struct bind_line_t {
		std::string m_command;  // empty: unbind
		origin_t    m_origin;
	};

	// a file exec named.
	struct file_read_t {
		std::string m_name;
		bool        m_found{ };
		bool        m_srconfigs{ };
		std::string m_by;       // the file whose command ran it; empty for one run on its own
		bool        m_copy{ };  // a loose copy of one of srconfigs' files
	};

	// what the files set up.
	struct script_t {
		std::map< std::string, definition_t > m_definitions;  // by name, lowercase
		std::map< std::string, std::string >  m_svars;
		std::set< std::string >               m_player_svars;  // svars set outside srconfigs' own files
		std::map< std::string, std::string >  m_cvars;         // each cvar's last value, lowercase names
		std::vector< cvar_line_t >            m_cvar_lines;
		std::map< std::string, bind_line_t >  m_binds;          // the files' binds, by lowercase key name
		bool                                  m_unbind_all{ };  // a file ran unbindall: the game's binds are gone
		std::vector< load_line_t >            m_loads;
		std::string                           m_triggers;       // trigger set lines, as one cfg
		std::set< std::string >               m_trigger_files;  // the files they are in
		std::vector< note_t >                 m_skipped;
		std::vector< file_read_t >            m_files;
		bool                                  m_srconfigs{ };  // a srconfigs/ file was run
	};

	// what one command of a key's bind does once SAR's words are gone.
	struct effect_t {
		enum class kind_t : unsigned char {
			cvar,     // m_name set to m_value
			command,  // a game command: m_name ("+jump", "restart_level"), m_value its words
			rebind,   // a bind the press runs: m_name the key ("mwheelup"), m_value its new command
			place,    // a condition on where the player is, which a press can't answer: m_name
		};

		kind_t      m_kind{ kind_t::cvar };
		std::string m_name;
		std::string m_value;
	};

	// reads a file exec names, relative to the cfg folder, ".cfg" added;
	// false when there is none.
	using read_fn_t = bool ( * )( void* context, const std::string& name, std::string& text );

	// a game cvar's value now (sensitivity, fps_max), for svar_from_cvar
	// and the values a toggle goes back to; false when unknown. may be null.
	using cvar_fn_t = bool ( * )( void* context, const std::string& name, std::string& value );

	struct reader_t {
		read_fn_t m_read{ };
		cvar_fn_t m_cvar{ };
		void*     m_context{ };
	};

	// whether a file belongs to srconfigs (its srconfigs/ folder).
	bool srconfigs_file( const std::string& name ) noexcept;

	// the file exec reads for a name: "/" separators, ".cfg" added.
	std::string cfg_name( const std::string& name );

	class Interpreter {
	public:
		// the most commands one run may take: a loop in the configs stops there.
		static constexpr std::size_t max_steps{ 200000 };
		static constexpr std::size_t max_depth{ 48 };

		Interpreter( script_t& script, const reader_t& reader );
		Interpreter( const Interpreter& )            = delete;
		Interpreter& operator=( const Interpreter& ) = delete;

		// runs a file by its exec name as the game would at its start; a file
		// already running (an exec cycle) is skipped and noted.
		void exec( const std::string& name );

		// runs one key event's commands ("+scrollup 112") and gives what they do; svars and aliases they change stay
		// changed, so a toggle's next press does the other half. a condition on where the player is counts as false
		// here and is among the effects, so the import refuses it.
		std::vector< effect_t > press( const std::string& line );

		// the last press went through SAR: a sar_alias, a function, cond,
		// an svar. a bind that didn't still works as it is.
		bool used_sar( ) const noexcept {
			return m_used_sar;
		}

	private:
		struct frame_t {
			origin_t    m_origin;
			bool        m_sar{ };
			bool        m_srconfigs{ };
			std::size_t m_depth{ };
		};

		static bool shipped_triggers( const frame_t& frame ) noexcept;
		void        run_line( const std::string& line, const frame_t& frame );
		void        run( const std::vector< std::string >& words, const frame_t& frame );

		// run( )'s families of commands; false when the name isn't one of theirs.
		bool run_flow( const std::string& name, const std::vector< std::string >& words, const frame_t& frame );
		bool run_svar( const std::string& name, const std::vector< std::string >& words, const frame_t& frame );
		bool run_event( const std::string& name, const std::vector< std::string >& words, const frame_t& frame );
		bool run_bind( const std::string& name, const std::vector< std::string >& words, const frame_t& frame );
		void run_file( const std::string& name, const frame_t& frame, bool optional = false );
		bool copied_from_srconfigs( const std::string& file, const std::string& text ) const;
		bool read_already( const std::string& file ) const;
		void define( const std::string& name, const std::vector< std::string >& words, const frame_t& frame );
		void run_conds( const std::vector< std::string >& words, const frame_t& frame, const frame_t& sar );
		void run_other( const std::string& name, const std::vector< std::string >& words, const frame_t& frame );
		void call( const definition_t& definition, const std::vector< std::string >& words, const frame_t& frame );
		void set_cvar( const std::string& name, const std::string& value, const frame_t& frame );
		void skip( const std::string& what, const char* reason, const frame_t& frame );
		bool holds( const std::string& condition, const frame_t& frame );

		std::string cvar_value( const std::string& name );
		std::string expand_svars( const std::string& text ) const;

		script_t&                  m_script;
		reader_t                   m_reader;
		std::vector< std::string > m_running;  // the files being run, for exec cycles
		std::vector< effect_t >*   m_effects{ };
		std::size_t                m_steps{ };
		bool                       m_used_sar{ };
	};

	// a definition's body run with arguments, as SAR expands a sar_function:
	// $1... the arguments, $+1 the first and the rest, $# how many, $' a
	// quote, $$ a dollar, $- nothing, $name an svar.
	std::string expand_function( const std::string& body, const std::vector< std::string >& arguments,
	                             const std::map< std::string, std::string >& svars );
}
