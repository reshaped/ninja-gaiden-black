// pieces shown by the chapter, and pieces that fade. some fade by the camera's
// height, and some while a line is near the camera or between it and the
// player
#ifndef STAGE_PIECE_FADE_H
#define STAGE_PIECE_FADE_H

struct StagePiece;

// each start stores a piece in use. the piece's new kind runs the step of the
// same name. each step runs for a piece in use

void piece_chapter_range_start(StagePiece *pieces, int stage_index, int index);
// show the piece only in its chapter range. a paused world changes nothing
void piece_chapter_range_step(StagePiece *pieces, int stage_index, int index);
void piece_line_fade_start(StagePiece *pieces, int stage_index, int index);
// fade out when the line is near the camera or between the camera and player.
// fade in otherwise. keep full opacity in scenes other than 0x7a and 0x85.
// pausing freezes the fade. requires a node
void piece_line_fade_step(StagePiece *pieces, int stage_index, int index);
void piece_height_fade_start(StagePiece *pieces, int stage_index, int index);
// fade out as the camera rises from HeightFade.bottom to HeightFade.top.
// the piece must have a node
void piece_height_fade_step(StagePiece *pieces, int stage_index, int index);

#endif
