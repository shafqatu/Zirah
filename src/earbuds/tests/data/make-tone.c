// Makes the test sound: one second of 440 Hz (at 64 000 samples a second, as
// AirPods' microphones run), as AAC-ELD, mono, 480 samples a piece, declared
// as 48 kHz: the microphone's own format. Each piece: 2-byte length + data.
#include <AudioToolbox/AudioToolbox.h>
#include <math.h>
#include <stdio.h>
static float pcm[480]; static long pos;
static OSStatus feed(AudioConverterRef c, UInt32 *n, AudioBufferList *l, AudioStreamPacketDescription **d, void *u) {
    for (int i = 0; i < 480; i++) pcm[i] = 0.1f * sinf(2 * M_PI * 440.0 * (pos++) / 64000.0);
    l->mNumberBuffers = 1; l->mBuffers[0].mNumberChannels = 1; l->mBuffers[0].mData = pcm; l->mBuffers[0].mDataByteSize = sizeof pcm; *n = 480; return 0;
}
int main(void) {
    AudioStreamBasicDescription in = {48000, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked, 4, 1, 4, 1, 32, 0};
    AudioStreamBasicDescription out = {48000, kAudioFormatMPEG4AAC_ELD, 0, 0, 480, 0, 1, 0, 0};
    AudioConverterRef c; OSStatus e = AudioConverterNew(&in, &out, &c);
    if (e) { fprintf(stderr, "new %d\n", (int)e); return 1; }
    UInt32 br = 64000; AudioConverterSetProperty(c, kAudioConverterEncodeBitRate, sizeof br, &br);
    UInt32 sz = 0; AudioConverterGetPropertyInfo(c, kAudioConverterCompressionMagicCookie, &sz, NULL);
    unsigned char ck[256]; AudioConverterGetProperty(c, kAudioConverterCompressionMagicCookie, &sz, ck);
    for (UInt32 i = 0; i < sz; i++) fprintf(stderr, "%02x ", ck[i]); fprintf(stderr, "\n");
    FILE *f = fopen("tone.eld", "wb"); unsigned char b[4096]; long total = 0;
    for (int i = 0; i < 134; i++) {
        AudioBufferList l = {1, {{1, sizeof b, b}}}; UInt32 n = 1; AudioStreamPacketDescription d;
        e = AudioConverterFillComplexBuffer(c, feed, NULL, &n, &l, &d); if (e || !n) { fprintf(stderr, "fill %d\n", (int)e); return 1; }
        unsigned s = d.mDataByteSize; fputc(s & 255, f); fputc(s >> 8, f); fwrite(b + d.mStartOffset, 1, s, f); total += s;
    }
    fclose(f); fprintf(stderr, "%ld bytes\n", total); return 0;
}
