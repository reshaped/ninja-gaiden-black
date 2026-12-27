// the camera's actions, for events and for the map's camera script. each takes
// its mode, points and units as event/actions.h says, and acts on the current
// rig (camera/rig.h)
#ifndef EVENT_ACTION_CAMERA_H
#define EVENT_ACTION_CAMERA_H

// put the rig back in CAMERA_MODE_FOLLOW, unless it is in it already
bool action_camera_follow(unsigned char mode);

// each target action requests its CameraTargetKind and resets the rig's
// slack. path locates an array of count CameraPathPoints in the map file.
// loops = 1 connects the last point to the first
bool action_camera_target_eye(unsigned char mode, float x, float y, float z,
                              unsigned char cut, unsigned char exit_cut,
                              unsigned char exit_begin_from);
bool action_camera_target_eye_target(unsigned char mode, float x, float y,
                                     float z, float look_x, float look_y,
                                     float look_z, unsigned char cut,
                                     unsigned char exit_cut,
                                     unsigned char exit_begin_from);
bool action_camera_target_eye_orbit(unsigned char mode, float x, float y,
                                    float z, unsigned char cut,
                                    unsigned char exit_cut,
                                    unsigned char exit_begin_from);
bool action_camera_target_eye_width(unsigned char mode, float x, float y,
                                    float z, float width, unsigned char cut,
                                    unsigned char exit_cut,
                                    unsigned char exit_begin_from);
// the eye stands distance from the subject. angle_x raises it from level, and
// angle_y turns it from the current map's +z toward its +x
bool action_camera_target_orbit(unsigned char mode, int angle_x, int angle_y,
                                float distance, unsigned char cut,
                                unsigned char exit_cut,
                                unsigned char exit_begin_from);
bool action_camera_target_path(unsigned char mode, int path,
                               unsigned short count, unsigned short loops,
                               unsigned char cut, unsigned char exit_cut,
                               unsigned char exit_begin_from);
bool action_camera_target_path_points(unsigned char mode, int path,
                                      unsigned short count,
                                      unsigned short loops, unsigned char cut,
                                      unsigned char exit_cut,
                                      unsigned char exit_begin_from);
bool action_camera_target_path_width(unsigned char mode, int path,
                                     unsigned short count, float width,
                                     unsigned short loops, unsigned char cut,
                                     unsigned char exit_cut,
                                     unsigned char exit_begin_from);
// both points are in the subject's space
bool action_camera_target_subject_space(float x, float y, float z, float look_x,
                                        float look_y, float look_z,
                                        unsigned char cut,
                                        unsigned char exit_cut,
                                        unsigned char exit_begin_from,
                                        unsigned char mode);
// the point is in the unit's space
bool action_camera_target_unit_space(unsigned char mode, unsigned char family,
                                     unsigned short kind, unsigned char number,
                                     float x, float y, float z,
                                     unsigned char cut, unsigned char exit_cut,
                                     unsigned char exit_begin_from);
bool action_camera_target_crowd(unsigned char mode, float x, float y, float z,
                                unsigned char cut, unsigned char exit_cut,
                                unsigned char exit_begin_from);
// width isn't read
bool action_camera_target_path_crowd(unsigned char mode, int path,
                                     unsigned short count, float width,
                                     unsigned short loops, unsigned char cut,
                                     unsigned char exit_cut,
                                     unsigned char exit_begin_from);
bool action_camera_slack_set(unsigned char mode, float target, float eye);
// allow Ryu to request camera scripts unless value is zero
bool action_ryu_request_script_allowed_set(unsigned char mode,
                                           unsigned char value);
// make a unit the camera's subject at its focus part (camera/subject.h).
// action_camera_subject_reset makes the player the subject again
bool action_camera_subject_set(unsigned char family, unsigned short kind,
                               unsigned char mode, unsigned char number,
                               unsigned char unused);
bool action_camera_subject_reset(unsigned char mode);
// start the current map's camera program at label (camera/script.h). the map
// must supply a program. action_camera_program_run_exit also sets the
// CameraScriptExit. action_camera_script_exit_set changes only the exit. both
// skip the exit update if the rig is inactive or script_exit is at least
// CAMERA_SCRIPT_EXITS
bool action_camera_program_run(unsigned char mode, int label);
bool action_camera_program_run_exit(unsigned char mode, int label,
                                    unsigned char script_exit);
bool action_camera_script_exit_set(unsigned char mode,
                                   unsigned char script_exit);
// scan the map's camera script from the start for a zero-based action index.
// the map must supply a script. only program_run, target_orbit and the four
// target_eye variants report completion. other actions can run again each
// step while the group waits
//
// program_run_exit and script_exit_set always run without advancing the
// count. target_unit_space and subject_set compare count to the unit number
// instead of the requested index
//
// valid opcodes range from EVENT_ACTION_CAMERA_TARGET_EYE to
// EVENT_ACTION_CAMERA_SCRIPT_EXIT_SET, excluding
// EVENT_ACTION_TEMPLATE_REQUEST_SCRIPT_ALLOWED_SET. other opcodes stall
// the scan
bool action_camera_script_run(int index, unsigned char mode);
// shake the rig from a point of the world (camera_rig_shake_at)
bool action_camera_shake_at(unsigned char mode, int shake, float x, float y,
                            float z);
// set the rig's waves that mask names, by CameraWaveIndex, all to the same
// settings (CameraWave, camera/rig.h). they come from a point of the world, or
// from no point where placed is 0
bool action_camera_waves_set(float x, float y, float z, unsigned char placed,
                             int mask, int period, int steps, float amplitude,
                             float scale_from, float scale_to, float jitter,
                             unsigned char mode);

#endif
