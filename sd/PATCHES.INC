/*
 * UzeTracker default patches (demo song "Orbit Seven" + general purpose)
 * Use with: InitMusicPlayer(patches);
 */

//Sky Lead (tremolo)
const char patch00[] PROGMEM ={
0,PC_WAVE,9,
0,PC_ENV_VOL,105,
0,PC_TREMOLO_LEVEL,56,
0,PC_TREMOLO_RATE,28,
1,PC_NOTE_HOLD,0,
1,PC_ENV_SPEED,-10,
0,PATCH_END
};

//Twang Guitar
const char patch01[] PROGMEM ={
0,PC_WAVE,1,
0,PC_ENV_VOL,105,
0,PC_ENV_SPEED,-16,
0,PATCH_END
};

//Echo Guitar
const char patch02[] PROGMEM ={
0,PC_WAVE,7,
0,PC_ENV_VOL,84,
0,PC_ENV_SPEED,-24,
3,PC_ENV_VOL,49,
0,PC_ENV_SPEED,-12,
4,PC_ENV_VOL,28,
0,PC_ENV_SPEED,-6,
0,PATCH_END
};

//Space Bass
const char patch03[] PROGMEM ={
0,PC_WAVE,2,
0,PC_ENV_VOL,133,
0,PC_ENV_SPEED,-5,
0,PATCH_END
};

//Organ Pad
const char patch04[] PROGMEM ={
0,PC_WAVE,6,
0,PC_ENV_VOL,28,
0,PC_ENV_SPEED,12,
10,PC_ENV_SPEED,0,
0,PC_ENV_VOL,77,
0,PC_NOTE_HOLD,0,
1,PC_ENV_SPEED,-8,
0,PATCH_END
};

//Kick
const char patch05[] PROGMEM ={
0,PC_NOISE_PARAMS,8,
0,PC_ENV_VOL,105,
0,PC_ENV_SPEED,-40,
1,PC_NOISE_PARAMS,11,
1,PC_NOISE_PARAMS,14,
3,PC_NOTE_CUT,0,
0,PATCH_END
};

//Snare
const char patch06[] PROGMEM ={
0,PC_NOISE_PARAMS,5,
0,PC_ENV_VOL,91,
0,PC_ENV_SPEED,-22,
2,PC_NOISE_PARAMS,1,
0,PATCH_END
};

//Closed Hat
const char patch07[] PROGMEM ={
0,PC_NOISE_PARAMS,1,
0,PC_ENV_VOL,56,
0,PC_ENV_SPEED,-40,
5,PC_NOTE_CUT,0,
0,PATCH_END
};

//Crash
const char patch08[] PROGMEM ={
0,PC_NOISE_PARAMS,0,
0,PC_ENV_VOL,84,
0,PC_ENV_SPEED,-12,
2,PC_ENV_SPEED,-3,
0,PC_NOISE_PARAMS,1,
0,PATCH_END
};

//Space Whoosh
const char patch09[] PROGMEM ={
0,PC_NOISE_PARAMS,1,
0,PC_ENV_VOL,0,
0,PC_ENV_SPEED,3,
40,PC_NOISE_PARAMS,2,
30,PC_NOISE_PARAMS,3,
10,PC_ENV_SPEED,-2,
30,PC_NOISE_PARAMS,5,
30,PC_NOISE_PARAMS,8,
0,PATCH_END
};

//Piano
const char patch10[] PROGMEM ={
0,PC_WAVE,8,
0,PC_ENV_VOL,168,
0,PC_ENV_SPEED,-7,
0,PATCH_END
};

//Soft Strings
const char patch11[] PROGMEM ={
0,PC_WAVE,0,
0,PC_ENV_VOL,21,
0,PC_ENV_SPEED,8,
18,PC_ENV_SPEED,0,
0,PC_TREMOLO_LEVEL,24,
0,PC_TREMOLO_RATE,20,
0,PC_NOTE_HOLD,0,
1,PC_ENV_SPEED,-6,
0,PATCH_END
};

//Square Lead
const char patch12[] PROGMEM ={
0,PC_WAVE,4,
0,PC_ENV_VOL,140,
0,PC_NOTE_HOLD,0,
1,PC_ENV_SPEED,-12,
0,PATCH_END
};

//Pluck Bass
const char patch13[] PROGMEM ={
0,PC_WAVE,3,
0,PC_ENV_VOL,178,
0,PC_ENV_SPEED,-14,
0,PATCH_END
};

//Bell
const char patch14[] PROGMEM ={
0,PC_WAVE,0,
0,PC_ENV_VOL,178,
0,PC_ENV_SPEED,-4,
1,PC_NOTE_UP,12,
1,PC_NOTE_DOWN,12,
0,PATCH_END
};

//Laser FX
const char patch15[] PROGMEM ={
0,PC_WAVE,5,
0,PC_ENV_VOL,154,
0,PC_ENV_SPEED,-10,
0,PC_SLIDE_SPEED,16,
0,PC_SLIDE,-24,
14,PC_NOTE_CUT,0,
0,PATCH_END
};

const struct PatchStruct patches[] PROGMEM = {
{0,0,patch00,0,0},
{0,0,patch01,0,0},
{0,0,patch02,0,0},
{0,0,patch03,0,0},
{0,0,patch04,0,0},
{1,0,patch05,0,0},
{1,0,patch06,0,0},
{1,0,patch07,0,0},
{1,0,patch08,0,0},
{1,0,patch09,0,0},
{0,0,patch10,0,0},
{0,0,patch11,0,0},
{0,0,patch12,0,0},
{0,0,patch13,0,0},
{0,0,patch14,0,0},
{0,0,patch15,0,0}
};
