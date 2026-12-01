#pragma once

#include "config.h"

#include <cstddef>

// the fields of view across game restarts (#249). cl_fov and cl_viewmodelfov
// have no archive flag, so the game starts at 90 and 50 every launch, and the
// client never writes the game's config.cfg. instead it keeps the player's
// values in its own config, in settings the Settings screen doesn't list (the
// Video page's rows stay the one control), and the client sets them again on
// its first frame. Game thread only.
namespace p2sr::game_options {
	// one remembered field of view: the cvar, its hidden setting (the '.'
	// keeps it off the Settings screen) and the Video page row's range.
	// 0 is "none".
	struct remembered_fov_t {
		const char* m_cvar;
		const char* m_setting;
		const char* m_label;
		float       m_minimum;
		float       m_maximum;
	};

	// the field of view (#210) and the portal gun's (#248).
	inline constexpr remembered_fov_t remembered_fov{ "cl_fov", "game_options.fov", "Remembered field of view", 45.0f, 140.0f };
	inline constexpr remembered_fov_t remembered_viewmodel_fov{ "cl_viewmodelfov", "game_options.viewmodel_fov", "Remembered portal gun field of view", 40.0f, 90.0f };

	class RememberedFov {
	public:
		// registers fov's hidden setting; false when Config refused it.
		bool install( Config& config, const remembered_fov_t& fov );
		void remove( ) noexcept;

		// the cvar this one keeps; null before install.
		const char* cvar( ) const noexcept {
			return m_fov ? m_fov->m_cvar : nullptr;
		}

		// the command that sets the remembered value again ("cl_fov 105");
		// false when nothing is remembered.
		bool restore_command( char* line, std::size_t size ) const;

		// keeps fov when it is in range and differs from what is kept, and
		// saves the config then. false when nothing changed.
		bool remember( float fov );

		// the kept value; 0 for none.
		float remembered( ) const noexcept;

	private:
		Config*                 m_config{ };
		const remembered_fov_t* m_fov{ };
		setting_id_t            m_setting{ invalid_setting };
	};
}
