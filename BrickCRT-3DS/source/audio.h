#pragma once
#include <stdbool.h>
bool audio_start(void);
void audio_stop(void);
bool audio_running(void);
unsigned audio_packets(void);
unsigned audio_drops(void);

bool audio_connected(void);
unsigned audio_error(void);

unsigned audio_underruns(void);

unsigned audio_gain(void);
void audio_set_gain(unsigned percent);
