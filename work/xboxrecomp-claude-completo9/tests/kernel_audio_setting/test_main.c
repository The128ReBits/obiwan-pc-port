/* XC_AUDIO, the console's speaker setting, as the title's DirectSound reads
 * it (issue #6: no surround in gameplay on 5.1/7.1 speakers).
 *
 * Obi-Wan's statically linked DirectSound decides at startup:
 *   surround = (cfg & 0xFFFF) == 2 || (cfg & 0x80010000) == 0x10000
 *   ac3      = (cfg & 0x80010000) == 0x10000
 * Without surround, every 3D sound gets its rear volume set to -10000
 * (sub_003AE07D), so nothing reaches the rear speakers whatever the mixer
 * does. With AC3 it downloads the Dolby encoder program (sub_003B1C97),
 * which the port does not run. So: stereo by default, surround when the host
 * says its output is 5.1, and never an encoded format. */
#include "kernel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* This settings-only test must never dispatch guest code. */
void *recomp_lookup(ULONG address) { (void)address; abort(); }
void *recomp_lookup_manual(ULONG address) { (void)address; abort(); }

static int failures;

static void check(int ok, const char *what)
{
    printf("  %-66s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

/* The game's two tests on the value (DSOUND sub_003AE07D / sub_003B1C97). */
static int game_surround(ULONG cfg)
{
    return (cfg & 0xFFFFu) == 2 || (cfg & 0x80010000u) == 0x10000u;
}
static int game_ac3(ULONG cfg)
{
    return (cfg & 0x80010000u) == 0x10000u;
}

static ULONG query(ULONG *type, ULONG *length, NTSTATUS *status)
{
    ULONG value = 0xdeadbeef;
    *type = 0;
    *length = 0;
    *status = xbox_ExQueryNonVolatileSetting(XC_AUDIO, type, &value, sizeof value, length);
    return value;
}

static ULONG block_audio(void)
{
    uint8_t blk[0x60];
    ULONG type = 0, len = 0, v = 0xdeadbeef;
    memset(blk, 0xCC, sizeof blk);
    if (xbox_ExQueryNonVolatileSetting(XC_MAX_OS, &type, blk, sizeof blk, &len))
        return 0xdeadbeef;
    memcpy(&v, blk + 0x38, 4);
    return v;
}

int main(void)
{
    ULONG type, length, value;
    NTSTATUS status;
    char what[96];
    static const struct { ULONG set, want; const char *name; } cases[] = {
        { XC_AUDIO_FLAGS_SURROUND, XC_AUDIO_FLAGS_SURROUND, "surround" },
        { XC_AUDIO_FLAGS_SURROUND | XC_AUDIO_FLAGS_ENABLE_AC3 | XC_AUDIO_FLAGS_ENABLE_DTS,
          XC_AUDIO_FLAGS_SURROUND, "surround+AC3+DTS -> surround only" },
        { XC_AUDIO_FLAGS_ENABLE_AC3, XC_AUDIO_FLAGS_STEREO, "AC3 alone -> stereo" },
        { XC_AUDIO_FLAGS_MONO, XC_AUDIO_FLAGS_MONO, "mono" },
        { 7, XC_AUDIO_FLAGS_STEREO, "unknown speaker value 7 -> stereo" },
        { XC_AUDIO_FLAGS_STEREO, XC_AUDIO_FLAGS_STEREO, "back to stereo" },
    };
    size_t i;

    setvbuf(stdout, NULL, _IONBF, 0);

    /* Default, before the host says anything: stereo, as 0.5.0 answered. */
    value = query(&type, &length, &status);
    check(!status && value == XC_AUDIO_FLAGS_STEREO && type == 4 && length == sizeof value,
          "default: stereo PCM, REG_DWORD, 4 bytes");
    check(!game_surround(value), "default: game mutes the rear of 3D sounds (stereo host)");
    check(block_audio() == value, "default: XC_MAX_OS +0x38 matches XC_AUDIO");

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        xbox_SetAudioSpeakerConfig(cases[i].set);
        value = query(&type, &length, &status);
        snprintf(what, sizeof what, "%s: XC_AUDIO 0x%lX", cases[i].name, (unsigned long)value);
        check(!status && value == cases[i].want && type == 4 && length == sizeof value, what);
        snprintf(what, sizeof what, "%s: XC_MAX_OS +0x38 the same", cases[i].name);
        check(block_audio() == value, what);
        check(xbox_GetAudioSpeakerConfig() == value, "getter agrees");
        snprintf(what, sizeof what, "%s: game never takes the AC3 encoder path", cases[i].name);
        check(!game_ac3(value), what);
    }

    /* Issue #6: a 5.1 host makes the game keep the rear of 3D sounds. */
    xbox_SetAudioSpeakerConfig(XC_AUDIO_FLAGS_SURROUND);
    check(game_surround(query(&type, &length, &status)),
          "5.1 host: game computes rear volumes (surround in gameplay)");
    xbox_SetAudioSpeakerConfig(XC_AUDIO_FLAGS_STEREO);
    check(!game_surround(query(&type, &length, &status)),
          "stereo host: game keeps the front-only mix");

    printf("%s: %d failure(s)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
