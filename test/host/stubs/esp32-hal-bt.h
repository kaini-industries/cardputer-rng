#pragma once

inline bool radioCanStart = true;
inline bool radioRunning = false;
inline bool btStart() { return radioRunning = radioCanStart; }
inline bool btStarted() { return radioRunning; }
