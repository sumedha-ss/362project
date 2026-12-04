#ifndef SPEAKER_H
#define SPEAKER_H

/* Sound effects used by the golf game. */
typedef enum {
    SND_PUTT,
    SND_BOUNCE,
    SND_WATER,
    SND_HOLE,
    SND_HOLE_IN_ONE,
    SND_COUNT
} Sound;

/* Configure the speaker PWM pin and the sequencer timer. Call once at startup. */
void speaker_init(void);

/* Start a sound effect. Non-blocking: returns immediately and the sound plays
 * in the background. Starting a new sound replaces the one currently playing. */
void sound_play(Sound s);

/* Silence the speaker immediately. */
void speaker_stop(void);

#endif