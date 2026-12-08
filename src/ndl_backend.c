#include "ndl_backend.h"
#include "NDL_directmedia_v2.h"
#include "log.h"

#include <dlfcn.h>
#include <pthread.h>
#include <string.h>

static struct {
    void *lib;
    bool initialized;
    bool loaded;
    bool available;
    pthread_mutex_t lock;

    PFN_NDL_DirectMediaInit init;
    PFN_NDL_DirectMediaQuit quit;
    PFN_NDL_DirectMediaSetAppState set_app_state;
    PFN_NDL_DirectMediaLoad load;
    PFN_NDL_DirectMediaUnload unload;
    PFN_NDL_DirectMediaFlushRenderBuffer flush;
    PFN_NDL_DirectMediaSetDisplayWindow set_window;
    PFN_NDL_DirectVideoPlay play_video;
    PFN_NDL_DirectAudioPlay play_audio;
    PFN_NDL_DirectMediaPause pause;
    PFN_NDL_DirectMediaResume resume;
} g_ndl = {
    .lock = PTHREAD_MUTEX_INITIALIZER
};

static void ndl_event_callback(int type, long long num_value, const char *str_value) {
    LOG_DBG("NDL event: type=%d num=%lld str=%s",
            type, num_value, str_value ? str_value : "(null)");
}

static void *load_sym(void *handle, const char *name) {
    dlerror();
    void *sym = dlsym(handle, name);
    const char *err = dlerror();
    if (err != NULL) {
        LOG_WARN("dlsym(%s) missing: %s", name, err);
        return NULL;
    }
    return sym;
}

static NDL_DIRECTVIDEO_SRC_TYPE_T map_vcodec(ndl_video_codec_t codec) {
    switch (codec) {
        case NDL_VCODEC_H264: return NDL_DIRECTVIDEO_SRC_H264;
        case NDL_VCODEC_HEVC: return NDL_DIRECTVIDEO_SRC_H265;
        case NDL_VCODEC_VP9:  return NDL_DIRECTVIDEO_SRC_VP9;
        case NDL_VCODEC_AV1:  return NDL_DIRECTVIDEO_SRC_AV1;
        default:              return NDL_DIRECTVIDEO_SRC_NONE;
    }
}

bool ndl_init(const char *app_id) {
    pthread_mutex_lock(&g_ndl.lock);
    if (g_ndl.initialized) {
        pthread_mutex_unlock(&g_ndl.lock);
        return true;
    }

    const char *candidates[] = {
        "libNDL_directmedia2.so",
        "libNDL_directmedia2.so.1",
        "libNDL_directmedia.so.2",
        "libNDL_directmedia.so.1"
    };

    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        g_ndl.lib = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (g_ndl.lib) {
            LOG_INFO("Loaded NDL library: %s", candidates[i]);
            break;
        }
    }

    if (!g_ndl.lib) {
        LOG_WARN("NDL DirectMedia library not found (%s); running in stub mode", dlerror());
        g_ndl.available = false;
        g_ndl.initialized = true;
        pthread_mutex_unlock(&g_ndl.lock);
        return true;
    }

    g_ndl.init          = (PFN_NDL_DirectMediaInit)load_sym(g_ndl.lib, "NDL_DirectMediaInit");
    g_ndl.quit          = (PFN_NDL_DirectMediaQuit)load_sym(g_ndl.lib, "NDL_DirectMediaQuit");
    g_ndl.set_app_state = (PFN_NDL_DirectMediaSetAppState)load_sym(g_ndl.lib, "NDL_DirectMediaSetAppState");
    g_ndl.load          = (PFN_NDL_DirectMediaLoad)load_sym(g_ndl.lib, "NDL_DirectMediaLoad");
    g_ndl.unload        = (PFN_NDL_DirectMediaUnload)load_sym(g_ndl.lib, "NDL_DirectMediaUnload");
    g_ndl.flush         = (PFN_NDL_DirectMediaFlushRenderBuffer)load_sym(g_ndl.lib, "NDL_DirectMediaFlushRenderBuffer");
    g_ndl.set_window    = (PFN_NDL_DirectMediaSetDisplayWindow)load_sym(g_ndl.lib, "NDL_DirectMediaSetDisplayWindow");
    g_ndl.play_video    = (PFN_NDL_DirectVideoPlay)load_sym(g_ndl.lib, "NDL_DirectVideoPlay");
    g_ndl.play_audio    = (PFN_NDL_DirectAudioPlay)load_sym(g_ndl.lib, "NDL_DirectAudioPlay");
    g_ndl.pause         = (PFN_NDL_DirectMediaPause)load_sym(g_ndl.lib, "NDL_DirectMediaPause");
    g_ndl.resume        = (PFN_NDL_DirectMediaResume)load_sym(g_ndl.lib, "NDL_DirectMediaResume");

    if (!g_ndl.init || !g_ndl.load || !g_ndl.play_video) {
        LOG_ERR("NDL library missing required symbols; falling back to stub mode");
        dlclose(g_ndl.lib);
        g_ndl.lib = NULL;
        g_ndl.available = false;
        g_ndl.initialized = true;
        pthread_mutex_unlock(&g_ndl.lock);
        return true;
    }

    int rc = g_ndl.init(app_id ? app_id : "org.webosbrew.mpv", ndl_event_callback);
    if (rc != 0) {
        LOG_ERR("NDL_DirectMediaInit failed with %d", rc);
        dlclose(g_ndl.lib);
        g_ndl.lib = NULL;
        g_ndl.available = false;
        g_ndl.initialized = true;
        pthread_mutex_unlock(&g_ndl.lock);
        return false;
    }

    if (g_ndl.set_app_state) {
        g_ndl.set_app_state(NDL_DIRECTMEDIA_APP_STATE_FOREGROUND);
    }

    g_ndl.available = true;
    g_ndl.initialized = true;
    LOG_INFO("NDL DirectMedia initialized");
    pthread_mutex_unlock(&g_ndl.lock);
    return true;
}

void ndl_quit(void) {
    pthread_mutex_lock(&g_ndl.lock);
    if (g_ndl.loaded && g_ndl.unload) {
        g_ndl.unload();
        g_ndl.loaded = false;
    }
    if (g_ndl.available && g_ndl.quit) {
        g_ndl.quit();
    }
    if (g_ndl.lib) {
        dlclose(g_ndl.lib);
        g_ndl.lib = NULL;
    }
    g_ndl.available = false;
    g_ndl.initialized = false;
    pthread_mutex_unlock(&g_ndl.lock);
}

bool ndl_is_available(void) {
    return g_ndl.available;
}

bool ndl_load(ndl_video_codec_t vcodec, int width, int height, int fps,
              int sample_rate, int channels) {
    pthread_mutex_lock(&g_ndl.lock);
    if (!g_ndl.available) {
        g_ndl.loaded = true;
        pthread_mutex_unlock(&g_ndl.lock);
        LOG_INFO("[NDL stub] load %dx%d @%dfps codec=%d audio=%dHz/%dch",
                 width, height, fps, (int)vcodec, sample_rate, channels);
        return true;
    }

    if (g_ndl.loaded && g_ndl.unload) {
        g_ndl.unload();
        g_ndl.loaded = false;
    }

    NDL_DIRECTMEDIA_DATA_INFO_T info;
    memset(&info, 0, sizeof(info));

    info.video.width     = width;
    info.video.height    = height;
    info.video.framerate = fps > 0 ? fps : 30;
    info.video.source    = map_vcodec(vcodec);

    if (sample_rate > 0 && channels > 0) {
        info.audio.type = NDL_DIRECTAUDIO_SRC_PCM;
        info.audio.pcm.samplingFreq = (sample_rate == 44100) ? NDL_DIRECTAUDIO_SAMPLING_FREQ_44KHZ :
                                      (sample_rate == 32000) ? NDL_DIRECTAUDIO_SAMPLING_FREQ_32KHZ :
                                                               NDL_DIRECTAUDIO_SAMPLING_FREQ_48KHZ;
        info.audio.pcm.numberOfChannels = (channels == 1) ? NDL_DIRECTAUDIO_CH_MONO :
                                          (channels == 6) ? NDL_DIRECTAUDIO_CH_6CH :
                                                            NDL_DIRECTAUDIO_CH_STEREO;
        info.audio.pcm.bitPerSample = 16;
    } else {
        info.audio.type = NDL_DIRECTAUDIO_SRC_NONE;
    }

    int rc = g_ndl.load(&info, NULL);
    if (rc != 0) {
        LOG_ERR("NDL_DirectMediaLoad failed: rc=%d (%dx%d codec=%d)",
                rc, width, height, (int)vcodec);
        pthread_mutex_unlock(&g_ndl.lock);
        return false;
    }

    if (g_ndl.set_window) {
        g_ndl.set_window(0, 0, 1920, 1080, 1);
    }

    g_ndl.loaded = true;
    LOG_INFO("NDL pipeline loaded (%dx%d @%dfps codec=%d)", width, height, fps, (int)vcodec);
    pthread_mutex_unlock(&g_ndl.lock);
    return true;
}

void ndl_unload(void) {
    pthread_mutex_lock(&g_ndl.lock);
    if (g_ndl.available && g_ndl.loaded && g_ndl.unload) {
        g_ndl.unload();
    }
    g_ndl.loaded = false;
    pthread_mutex_unlock(&g_ndl.lock);
}

bool ndl_play_video(const void *data, unsigned int size, long long pts_ns) {
    if (!data || size == 0) return true;
    if (!g_ndl.available) return true;
    if (!g_ndl.loaded || !g_ndl.play_video) return false;
    return g_ndl.play_video(data, size, pts_ns) == 0;
}

bool ndl_play_audio(const void *pcm_data, unsigned int size, long long pts_ns) {
    if (!pcm_data || size == 0) return true;
    if (!g_ndl.available) return true;
    if (!g_ndl.loaded || !g_ndl.play_audio) return false;
    return g_ndl.play_audio(pcm_data, size, pts_ns) == 0;
}

bool ndl_pause(bool paused) {
    if (!g_ndl.available || !g_ndl.loaded) return true;
    if (paused && g_ndl.pause) return g_ndl.pause() == 0;
    if (!paused && g_ndl.resume) return g_ndl.resume() == 0;
    return true;
}

bool ndl_flush(void) {
    if (!g_ndl.available || !g_ndl.loaded || !g_ndl.flush) return true;
    return g_ndl.flush() == 0;
}

bool ndl_set_display_window(int x, int y, int w, int h, bool fullscreen) {
    if (!g_ndl.available || !g_ndl.set_window) return true;
    return g_ndl.set_window(x, y, w, h, fullscreen ? 1 : 0) == 0;
}
