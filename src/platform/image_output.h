#pragma once
#include <string>

#include "platform/screen_capture.h"

namespace bruma::platform {

// Where a screenshot goes. Both take the picture as it is and never keep it.

// Puts the picture on the clipboard as a bitmap (CF_DIB), which every app that pastes images
// reads. False when another app holds the clipboard open.
bool CopyFrameToClipboard(const Frame& frame);

// The folder screenshots are saved in: Pictures\Screenshots, which Windows' own tool uses too.
// Created when missing; empty on failure.
std::wstring ScreenshotsFolder();

// A folder chosen in Settings; empty goes back to Pictures\Screenshots. A folder that cannot be created falls back too.
void SetScreenshotsFolder(const std::wstring& folder);

// Writes the picture as a PNG at `path`. False on any failure (the file is not left half-written).
bool SaveFrameAsPng(const Frame& frame, const std::wstring& path);

// "Screenshot 2026-11-27 143205.png" in the screenshots folder, local time, never a file that
// already exists. Empty when there is no folder.
std::wstring NewScreenshotPath();

} // namespace bruma::platform
