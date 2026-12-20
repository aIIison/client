#pragma once

#include <cstdint>
#include <string>
#include <vector>

// the demo links in a speedrun.com run's comment (#1421). speedrun.com has
// no attachments: runners link their demos, and the rules allow Google
// Drive and MediaFire; Dropbox shows up too.
namespace p2sr::run_demos {
	enum class host_t : std::uint8_t {
		drive_file,
		drive_folder,
		dropbox,    // a file, or a shared folder, which comes as a zip
		mediafire,  // a file's page, which links the download
		video,      // YouTube, Twitch and the like: not demos, passed over
		unknown,    // a host the client doesn't fetch from
	};

	struct link_t {
		host_t      m_host{ };
		std::string m_url;  // as written, unwrapped from a redirect link
		std::string m_id;   // Drive: the file or folder id
	};

	// the links in text, in order, each once. a Steam link filter
	// (steamcommunity.com/linkfilter/?u=...) counts as the link it wraps.
	std::vector< link_t > find_links( const std::string& text );

	// whether text can be a Drive file or folder id.
	bool drive_id( const std::string& text ) noexcept;

	// %XX escapes decoded; '+' stays.
	std::string percent_decoded( const std::string& text );

	// the URLs a link is fetched from.
	std::string drive_file_url( const std::string& id );    // where drive.google.com/uc?export=download redirects to, without the redirect
	std::string drive_folder_url( const std::string& id );  // the public folder view (not an API)
	std::string dropbox_url( const std::string& url );      // dl=1: the file itself

	// the file name at the end of a URL's path, decoded; empty for none.
	std::string url_file_name( const std::string& url );
}
