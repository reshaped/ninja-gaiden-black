// D3DDevice_Swap services frame capture requests from the debug monitor
#ifndef D3D8_MOVIE_CAPTURE_H
#define D3D8_MOVIE_CAPTURE_H

// temporarily override D3DRS_PRESENTATIONINTERVAL if the capture specifies an
// interval. the next movie_capture_service restores the game setting
void movie_interval_override();
// handle movie_command or capture or play back the next frame. the monitor has
// unlimited time to clear MOVIE_CAPTURE_NEXT and about ten seconds to accept a
// frame
void movie_capture_service();

#endif
