#pragma once
#include <stdint.h>
#include <type_traits>
#include <windows.h>

// Minimal, zero-dependency dynamic loader for libmpv-2.dll (Client API v2.x)
extern "C" {

typedef struct mpv_handle mpv_handle;

typedef enum mpv_format {
    MPV_FORMAT_NONE       = 0,
    MPV_FORMAT_STRING     = 1,
    MPV_FORMAT_OSD_STRING = 2,
    MPV_FORMAT_FLAG       = 3,
    MPV_FORMAT_INT64      = 4,
    MPV_FORMAT_DOUBLE     = 5,
    MPV_FORMAT_NODE       = 6,
    MPV_FORMAT_NODE_ARRAY = 7,
    MPV_FORMAT_NODE_MAP   = 8,
    MPV_FORMAT_BYTE_ARRAY = 9
} mpv_format;

struct mpv_byte_array { void* data; size_t size; };
struct mpv_node_list;
struct mpv_node {
    union { char* string; int flag; int64_t int64; double double_; mpv_node_list* list; mpv_byte_array* ba; } u;
    mpv_format format;
};
struct mpv_node_list { int num; mpv_node* values; char** keys; };
struct mpv_event_command { mpv_node result; };
struct mpv_event_hook { const char* name; uint64_t id; };

struct mpv_stream_cb_info {
    void* cookie;
    int64_t (*read_fn)(void*, char*, uint64_t);
    int64_t (*seek_fn)(void*, int64_t);
    int64_t (*size_fn)(void*);
    void (*close_fn)(void*);
    void (*cancel_fn)(void*);
};

typedef enum mpv_event_id {
    MPV_EVENT_NONE              = 0,
    MPV_EVENT_SHUTDOWN          = 1,
    MPV_EVENT_LOG_MESSAGE       = 2,
    MPV_EVENT_GET_PROPERTY_REPLY= 3,
    MPV_EVENT_SET_PROPERTY_REPLY= 4,
    MPV_EVENT_COMMAND_REPLY     = 5,
    MPV_EVENT_START_FILE        = 6,
    MPV_EVENT_END_FILE          = 7,
    MPV_EVENT_FILE_LOADED       = 8,
    MPV_EVENT_CLIENT_MESSAGE    = 16,
    MPV_EVENT_VIDEO_RECONFIG    = 17,
    MPV_EVENT_AUDIO_RECONFIG    = 18,
    MPV_EVENT_SEEK              = 20,
    MPV_EVENT_PLAYBACK_RESTART  = 21,
    MPV_EVENT_PROPERTY_CHANGE   = 22,
    MPV_EVENT_QUEUE_OVERFLOW    = 24,
    MPV_EVENT_HOOK              = 25
} mpv_event_id;

typedef struct mpv_event_start_file {
    int64_t playlist_entry_id;
} mpv_event_start_file;

typedef struct mpv_event_end_file {
    int reason;
    int error;
    int64_t playlist_entry_id;
    int64_t playlist_insert_id;
    int playlist_insert_num_entries;
} mpv_event_end_file;

typedef struct mpv_event_property {
    const char *name;
    mpv_format format;
    void *data;
} mpv_event_property;

typedef struct mpv_event {
    mpv_event_id event_id;
    int error;
    uint64_t reply_userdata;
    void *data;
} mpv_event;

typedef void (*mpv_wakeup_cb)(void *d);

} // extern "C"

struct LibMpvApi {
    HMODULE dll = nullptr;

    unsigned long (*client_api_version)(void) = nullptr;
    mpv_handle*   (*create)(void) = nullptr;
    int           (*initialize)(mpv_handle *ctx) = nullptr;
    void          (*destroy)(mpv_handle *ctx) = nullptr;
    void          (*terminate_destroy)(mpv_handle *ctx) = nullptr;
    int           (*command)(mpv_handle *ctx, const char **args) = nullptr;
    int           (*command_async)(mpv_handle *ctx, uint64_t reply_userdata, const char **args) = nullptr;
    int           (*set_option)(mpv_handle *ctx, const char *name, mpv_format format, void *data) = nullptr;
    int           (*set_option_string)(mpv_handle *ctx, const char *name, const char *data) = nullptr;
    int           (*get_property)(mpv_handle *ctx, const char *name, mpv_format format, void *data) = nullptr;
    char*         (*get_property_string)(mpv_handle *ctx, const char *name) = nullptr;
    int           (*set_property)(mpv_handle *ctx, const char *name, mpv_format format, void *data) = nullptr;
    int           (*set_property_async)(mpv_handle *ctx, uint64_t reply_userdata, const char *name, mpv_format format, void *data) = nullptr;
    int           (*set_property_string)(mpv_handle *ctx, const char *name, const char *data) = nullptr;
    int           (*observe_property)(mpv_handle *ctx, uint64_t reply_userdata, const char *name, mpv_format format) = nullptr;
    mpv_event*    (*wait_event)(mpv_handle *ctx, double timeout) = nullptr;
    void          (*set_wakeup_callback)(mpv_handle *ctx, mpv_wakeup_cb cb, void *d) = nullptr;
    void          (*free_mem)(void *data) = nullptr;

    int (*hook_add)(mpv_handle*, uint64_t, const char*, int) = nullptr;
    int (*hook_continue)(mpv_handle*, uint64_t) = nullptr;

    void (*free_node_contents)(mpv_node*) = nullptr;
    int (*stream_cb_add_ro)(mpv_handle*, const char*, void*, int (*)(void*, char*, mpv_stream_cb_info*)) = nullptr;

    bool load(const wchar_t* dllPath) {
        dll = LoadLibraryW(dllPath);
        if (!dll) return false;

        auto sym = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(GetProcAddress(dll, name));
            return fn != nullptr;
        };

        return sym(client_api_version, "mpv_client_api_version")
            && sym(free_node_contents, "mpv_free_node_contents")
            && sym(stream_cb_add_ro, "mpv_stream_cb_add_ro")
            && sym(hook_add, "mpv_hook_add")
            && sym(hook_continue, "mpv_hook_continue")
            && sym(create, "mpv_create")
            && sym(initialize, "mpv_initialize")
            && sym(destroy, "mpv_destroy")
            && sym(terminate_destroy, "mpv_terminate_destroy")
            && sym(command, "mpv_command")
            && sym(command_async, "mpv_command_async")
            && sym(set_option, "mpv_set_option")
            && sym(set_option_string, "mpv_set_option_string")
            && sym(get_property, "mpv_get_property")
            && sym(get_property_string, "mpv_get_property_string")
            && sym(set_property, "mpv_set_property")
            && sym(set_property_async, "mpv_set_property_async")
            && sym(set_property_string, "mpv_set_property_string")
            && sym(observe_property, "mpv_observe_property")
            && sym(wait_event, "mpv_wait_event")
            && sym(set_wakeup_callback, "mpv_set_wakeup_callback")
            && sym(free_mem, "mpv_free");
    }

    void unload() {
        if (dll) {
            FreeLibrary(dll);
            dll = nullptr;
        }
    }
};
