#ifndef NDL_DIRECTMEDIA_V2_H
#define NDL_DIRECTMEDIA_V2_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NDL_DIRECTMEDIA_APP_STATE_FOREGROUND = 0,
    NDL_DIRECTMEDIA_APP_STATE_BACKGROUND = 1
} NDL_DIRECTMEDIA_APP_STATE_T;

typedef enum {
    NDL_DIRECTVIDEO_SRC_NONE = 0,
    NDL_DIRECTVIDEO_SRC_H264 = 1,
    NDL_DIRECTVIDEO_SRC_H265 = 2,
    NDL_DIRECTVIDEO_SRC_VP9  = 3,
    NDL_DIRECTVIDEO_SRC_AV1  = 4
} NDL_DIRECTVIDEO_SRC_TYPE_T;

typedef enum {
    NDL_DIRECTAUDIO_SRC_NONE = 0,
    NDL_DIRECTAUDIO_SRC_PCM  = 1,
    NDL_DIRECTAUDIO_SRC_AC3  = 2,
    NDL_DIRECTAUDIO_SRC_EAC3 = 3,
    NDL_DIRECTAUDIO_SRC_AAC  = 4
} NDL_DIRECTAUDIO_SRC_TYPE_T;

typedef enum {
    NDL_DIRECTAUDIO_SAMPLING_FREQ_NONE = 0,
    NDL_DIRECTAUDIO_SAMPLING_FREQ_48KHZ = 48000,
    NDL_DIRECTAUDIO_SAMPLING_FREQ_44KHZ = 44100,
    NDL_DIRECTAUDIO_SAMPLING_FREQ_32KHZ = 32000
} NDL_DIRECTAUDIO_SAMPLING_FREQ_T;

typedef enum {
    NDL_DIRECTAUDIO_CH_NONE   = 0,
    NDL_DIRECTAUDIO_CH_MONO   = 1,
    NDL_DIRECTAUDIO_CH_STEREO = 2,
    NDL_DIRECTAUDIO_CH_6CH    = 6
} NDL_DIRECTAUDIO_CH_T;

typedef struct {
    int width;
    int height;
    int framerate;
    NDL_DIRECTVIDEO_SRC_TYPE_T source;
} NDL_DIRECTVIDEO_DATA_INFO_T;

typedef struct {
    NDL_DIRECTAUDIO_SAMPLING_FREQ_T samplingFreq;
    NDL_DIRECTAUDIO_CH_T numberOfChannels;
    int bitPerSample;
} NDL_DIRECTAUDIO_PCM_INFO_T;

typedef struct {
    NDL_DIRECTAUDIO_SRC_TYPE_T type;
    NDL_DIRECTAUDIO_PCM_INFO_T pcm;
} NDL_DIRECTAUDIO_DATA_INFO_T;

typedef struct {
    NDL_DIRECTVIDEO_DATA_INFO_T video;
    NDL_DIRECTAUDIO_DATA_INFO_T audio;
} NDL_DIRECTMEDIA_DATA_INFO_T;

typedef void (*NDL_DIRECTMEDIA_CALLBACK_T)(int type, long long numValue, const char *strValue);

typedef int (*PFN_NDL_DirectMediaInit)(const char *appId, NDL_DIRECTMEDIA_CALLBACK_T cb);
typedef void (*PFN_NDL_DirectMediaQuit)(void);
typedef int (*PFN_NDL_DirectMediaSetAppState)(NDL_DIRECTMEDIA_APP_STATE_T state);
typedef int (*PFN_NDL_DirectMediaLoad)(const NDL_DIRECTMEDIA_DATA_INFO_T *info, void *cb);
typedef int (*PFN_NDL_DirectMediaUnload)(void);
typedef int (*PFN_NDL_DirectMediaFlushRenderBuffer)(void);
typedef int (*PFN_NDL_DirectMediaSetDisplayWindow)(int x, int y, int width, int height, int isFullScreen);
typedef int (*PFN_NDL_DirectVideoPlay)(const void *buffer, unsigned int size, long long pts);
typedef int (*PFN_NDL_DirectAudioPlay)(const void *buffer, unsigned int size, long long pts);
typedef int (*PFN_NDL_DirectMediaPause)(void);
typedef int (*PFN_NDL_DirectMediaResume)(void);

#ifdef __cplusplus
}
#endif

#endif /* NDL_DIRECTMEDIA_V2_H */
