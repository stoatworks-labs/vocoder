#include "Diag.h"

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <mutex>

#if defined( _WIN32 )
	#include <windows.h>
#else
	#include <sys/stat.h>
#endif

namespace vocoder::diag
{
namespace
{
constexpr const char* kAppName = "vocoder";

std::mutex g_mutex;
std::string g_path;
bool g_wanted = false;///< init() has been called: log when there is something to say
bool g_ready  = false;///< the folder exists and g_path names today's file

std::string environmentVariable( const char* name )
{
	const char* value = std::getenv( name );
	return value ? std::string( value ) : std::string();
}

std::string homeDirectory()
{
#if defined( _WIN32 )
	std::string local = environmentVariable( "LOCALAPPDATA" );
	if( !local.empty() )
		return local;
	return environmentVariable( "USERPROFILE" );
#else
	return environmentVariable( "HOME" );
#endif
}

/// Same locations the rest of the fleet uses, so one folder holds everything.
std::string logDirectory()
{
	const std::string override_ = environmentVariable( "VOCODER_LOG_DIR" );
	if( !override_.empty() )
		return override_;

	const std::string home = homeDirectory();
#if defined( _WIN32 )
	return home + "\\" + kAppName + "\\logs";
#elif defined( __APPLE__ )
	return home + "/Library/Logs/" + kAppName;
#else
	const std::string state = environmentVariable( "XDG_STATE_HOME" );
	return ( state.empty() ? home + "/.local/state" : state ) + "/" + kAppName + "/logs";
#endif
}

/// `mkdir -p`, one component at a time, with no shell.
///
/// This used to be `std::system( "mkdir -p '" + path + "'" )`. That forks a
/// shell -- 3 to 8 ms, and it ran in the plugin's CONSTRUCTOR, which Arena
/// calls at its startup scan and, in 7.29, races against deinitialising the
/// previous instance on another thread -- and it built a shell command out of
/// $HOME, so a home folder with a single quote in its name made the command a
/// syntax error and the log folder was never created at all.
void createDirectories( const std::string& path )
{
	std::string partial;
	for( char c : path )
	{
		partial += c;
		if( ( c == '\\' || c == '/' ) && partial.size() > 1 )
		{
#if defined( _WIN32 )
			CreateDirectoryA( partial.c_str(), nullptr );
#else
			::mkdir( partial.c_str(), 0755 );//EEXIST is the usual answer, and fine
#endif
		}
	}
#if defined( _WIN32 )
	CreateDirectoryA( path.c_str(), nullptr );
#else
	::mkdir( path.c_str(), 0755 );
#endif
}

std::string timestamp( const char* format )
{
	const std::time_t now = std::time( nullptr );
	std::tm local {};
#if defined( _WIN32 )
	localtime_s( &local, &now );
#else
	localtime_r( &now, &local );
#endif
	char buffer[ 64 ] {};
	std::strftime( buffer, sizeof( buffer ), format, &local );
	return buffer;
}

void appendLine( const char* level, const std::string& message )
{
	// Opened and closed per line rather than held open. An effect logs a
	// handful of lines per session, and a plugin holding a file handle open
	// for the life of the host is a worse trade than the open() cost. It also
	// means nothing is buffered when the host exits.
	std::ofstream file( g_path, std::ios::app );
	if( !file )
		return;
	file << timestamp( "%Y-%m-%dT%H:%M:%S" ) << " " << level << " " << kAppName << ": " << message
		 << std::endl;
}

void write( const char* level, const std::string& message )
{
	std::lock_guard<std::mutex> lock( g_mutex );
	if( !g_wanted )
		return;

	// The folder and the file are made here, on the first line there is to
	// write -- not in init(), which runs in the constructor. See init().
	if( !g_ready )
	{
		const std::string directory = logDirectory();
		createDirectories( directory );
#if defined( _WIN32 )
		g_path = directory + "\\" + kAppName + "." + timestamp( "%Y-%m-%d" ) + ".log";
#else
		g_path = directory + "/" + kAppName + "." + timestamp( "%Y-%m-%d" ) + ".log";
#endif
		g_ready = true;
		appendLine( "INFO ", std::string( "plugin loaded build=" ) + __DATE__ + " " + __TIME__ );
	}

	appendLine( level, message );
}
} // namespace

void init()
{
	// Nothing but a flag. This is called from the plugin's constructor, and a
	// constructor has to take microseconds: Arena constructs every installed
	// plugin at its startup scan, and Arena 7.29 builds a new instance on one
	// thread while it deinitialises the old one -- deleting the SDK's prototype
	// -- on another, so a slow constructor is overtaken and Arena crashes in
	// instantiateGL. The folder, the file and the "plugin loaded" line all wait
	// for the first line there is to write (InitGL's GL strings, in practice),
	// so a plugin that is only scanned leaves nothing on disk at all.
	std::lock_guard<std::mutex> lock( g_mutex );
	g_wanted = true;
}

void info( const std::string& message )
{
	write( "INFO ", message );
}

void warn( const std::string& message )
{
	write( "WARN ", message );
}

void error( const std::string& message )
{
	write( "ERROR", message );
}

std::string logPath()
{
	std::lock_guard<std::mutex> lock( g_mutex );
	return g_path;
}

} // namespace vocoder::diag
