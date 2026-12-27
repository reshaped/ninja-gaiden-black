#pragma once

// frame_task takes a reference of the screen's surfaces each time it starts,
// and keeps it. Count the starts of the booted game, one look after each turn.
void watch_frame_task_starts();
void count_frame_task_starts();
// device_destroy frees these pages with the rest of the device.
void release_reports();
// Close the pads that the game opened.
void close_pads();
