/* The places between two steps of the world, for 60 or 120 pictures a second (frame_rate_poses.cpp).
   Without HALO2_PORT_FRAME_RATE these do nothing. */

#ifndef PORT_FRAME_RATE_POSES_H
#define PORT_FRAME_RATE_POSES_H

/* before the steps of a picture (frame_rate_controls.cpp) */
void port_poses_note(void);

/* around the drawing of a picture (held_frames.cpp) */
void port_poses_begin(void);
void port_poses_end(void);

/* While a picture is drawn: how much of the way from the last step to this one it shows, 1: all. */
float port_poses_part(void);

/* the same for what moves by a step a drawing (frame_rate_effects.cpp): stepped, whether the world has gone on */
void port_fades_begin(bool stepped);
void port_fades_end(void);

#endif
