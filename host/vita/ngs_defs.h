/* SceNgs declarations for host/vita/sndngs.c (a copy of tools/ngsproto/ngs_defs.h, proved on the console 2026-12-13).  vitasdk ships the stubs
 * (libSceNgsUser_stub) but not these structs, so they are transcribed from the Vita3K emulator's reverse-engineered
 * layouts (vita3k/ngs/include/ngs/types.h, modules/player.h, envelope.h; vita3k/modules/SceNgsUser/SceNgs.cpp,
 * definitions.cpp; GPL-2.0-or-later, read 2026-12-13).  Checking them on the console is part of the prototype's job. */
#ifndef KH1_NGS_DEFS_H
#define KH1_NGS_DEFS_H
#include <psp2/types.h>

typedef SceUInt32 SceNgsHSynSystem;
typedef SceUInt32 SceNgsHRack;
typedef SceUInt32 SceNgsHVoice;
typedef SceUInt32 SceNgsHPatch;
typedef struct SceNgsVoiceDefinition SceNgsVoiceDefinition;

typedef struct {
    SceInt32 max_racks;
    SceInt32 max_voices;
    SceInt32 granularity;
    SceInt32 sample_rate;
    SceInt32 unk16;
} SceNgsSystemInitParams;

typedef struct {
    const SceNgsVoiceDefinition *definition;
    SceInt32 voice_count;
    SceInt32 channels_per_voice;
    SceInt32 max_patches_per_input;
    SceInt32 patches_per_output;
    void *unk14;
} SceNgsRackDescription;

typedef struct {
    void *data;
    SceUInt32 size;
} SceNgsBufferInfo;

typedef struct {
    SceNgsHVoice source;
    SceInt32 source_output_index;
    SceInt32 source_output_subindex;
    SceNgsHVoice dest;
    SceInt32 dest_input_index;
} SceNgsPatchSetupInfo;

typedef struct {
    SceUInt32 id;
    SceUInt32 size;
} SceNgsParamsDescriptor;

typedef struct {
    const void *buffer;
    SceInt32 bytes_count;
    SceInt16 loop_count;        /* 0: once, then next_buffer_index; -1: for ever */
    SceInt16 next_buffer_index; /* -1: the end */
} SceNgsPlayerBufferParams;

typedef struct {
    SceNgsParamsDescriptor descriptor;
    SceNgsPlayerBufferParams buffer_params[4];
    SceFloat32 playback_frequency; /* the buffer's sample rate */
    SceFloat32 playback_scalar;    /* pitch: 0 .. 10 */
    SceInt32 lead_in_samples;
    SceInt32 limit_number_of_samples_played;
    SceInt32 start_bytes;
    SceInt8 channels;
    SceInt8 channel_map[2];
    SceInt8 type; /* 0 PCM (16 bits), 1 HE-ADPCM (HEVAG, not the PS2's VAG) */
    SceInt8 res;
    SceInt8 start_buffer;
    SceInt8 padding[2];
} SceNgsPlayerParams;

typedef struct {
    SceInt32 current_byte_position_in_buffer;
    SceInt32 current_buffer;
    SceInt32 samples_generated_since_key_on;
    SceInt32 bytes_consumed_since_key_on;
    SceInt32 samples_generated_total;
    SceInt32 total_bytes_consumed;
} SceNgsPlayerStates;

typedef struct {
    SceUInt32 msecs_to_next;
    SceFloat32 amplitude;
    SceUInt32 curve; /* 0 linear, 1 curved */
} SceNgsEnvelopePoint;

typedef struct {
    SceNgsParamsDescriptor desc;
    SceNgsEnvelopePoint points[4];
    SceUInt32 release_msecs;
    SceUInt32 num_points;
    SceUInt32 loop_start;
    SceInt32 loop_end;
} SceNgsEnvelopeParams;

#define SCE_NGS_PLAYER_PARAMS_STRUCT_ID 0x01015CE6
#define SCE_NGS_ENVELOPE_PARAMS_STRUCT_ID 0x01015CE3

/* SimpleVoice's modules (definitions.cpp): player, EQ, envelope, pauser, filter, filter; 2 outputs.
 * MasterBuss: input mixer, output (int16 stereo, `granularity` frames, read through sceNgsVoiceGetStateData). */
#define SIMPLE_PLAYER 0
#define SIMPLE_EQ 1
#define SIMPLE_ENVELOPE 2
#define SIMPLE_PAUSER 3
#define SIMPLE_FILTER1 4
#define SIMPLE_FILTER2 5
#define MASTER_OUTPUT 1

SceInt32 sceNgsSystemGetRequiredMemorySize(const SceNgsSystemInitParams *params, SceUInt32 *size);
SceInt32 sceNgsSystemInit(void *mem, SceUInt32 size, const SceNgsSystemInitParams *params, SceNgsHSynSystem *sys);
SceInt32 sceNgsSystemUpdate(SceNgsHSynSystem sys);
SceInt32 sceNgsSystemRelease(SceNgsHSynSystem sys);
SceInt32 sceNgsRackGetRequiredMemorySize(SceNgsHSynSystem sys, const SceNgsRackDescription *d, SceUInt32 *size);
SceInt32 sceNgsRackInit(SceNgsHSynSystem sys, SceNgsBufferInfo *mem, const SceNgsRackDescription *d, SceNgsHRack *rack);
SceInt32 sceNgsRackGetVoiceHandle(SceNgsHRack rack, SceUInt32 index, SceNgsHVoice *voice);
SceInt32 sceNgsVoiceInit(SceNgsHVoice voice, const void *preset, SceUInt32 flags);
SceInt32 sceNgsVoicePlay(SceNgsHVoice voice);
SceInt32 sceNgsVoiceKeyOff(SceNgsHVoice voice);
SceInt32 sceNgsVoiceKill(SceNgsHVoice voice);
SceInt32 sceNgsVoiceLockParams(SceNgsHVoice voice, SceUInt32 module, SceUInt32 id, SceNgsBufferInfo *buf);
SceInt32 sceNgsVoiceUnlockParams(SceNgsHVoice voice, SceUInt32 module);
SceInt32 sceNgsVoiceGetStateData(SceNgsHVoice voice, SceUInt32 module, void *mem, SceUInt32 size);
SceInt32 sceNgsVoiceBypassModule(SceNgsHVoice voice, SceUInt32 module, SceUInt32 bypass);
SceInt32 sceNgsPatchCreateRouting(const SceNgsPatchSetupInfo *info, SceNgsHPatch *patch);
SceInt32 sceNgsVoicePatchSetVolumes(SceNgsHPatch patch, SceInt32 out_ch, const SceFloat32 *vols, SceInt32 n);
SceInt32 sceNgsVoicePatchSetVolume(SceNgsHPatch patch, SceInt32 out_ch, SceInt32 in_ch, SceFloat32 vol);
const SceNgsVoiceDefinition *sceNgsVoiceDefGetSimpleVoice(void);
const SceNgsVoiceDefinition *sceNgsVoiceDefGetMasterBuss(void);

#endif
