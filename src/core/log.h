#pragma once

namespace bruma::core {

// Appends one line to %LOCALAPPDATA%\Bruma\logs\bruma.log.
// Cheap enough for diagnostics, not for per-frame tracing.
void Log(const wchar_t* fmt, ...);

// Full path of the log file, for diagnostics surfaces. Empty if unavailable.
const wchar_t* LogPath();

} // namespace bruma::core
