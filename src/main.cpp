#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commdlg.h>

#include <string>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <thread>
#include <mutex>
#include <sstream>
#include <locale>
#include <atomic>
#include <array>
#include <optional>
#include "review_media.h"
#include "recycle_file.h"

#include "mpv_client.h"
#include "extension_api.h"
#include "playback_policy.h"
#include "windows_playback.h"
#include "seek_preview.h"
#include "hud_overlay.h"
#include "clip/clip_api.h"
#include "clip/selection.h"
#include "clip/destination.h"
#include <map>
#include "lazy_panels.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

namespace fs = std::filesystem;

static constexpr UINT WM_MPV_WAKEUP             = WM_APP + 1;
static constexpr UINT WM_TRAY_CALLBACK          = WM_APP + 2;
static constexpr UINT WM_PLAYLIST_READY         = WM_APP + 3;

static constexpr UINT_PTR TIMER_HUD_TICK        = 1;
static constexpr UINT_PTR TIMER_REVEAL_FALLBACK = 2;
static constexpr UINT_PTR TIMER_QUIT_FALLBACK   = 3;
static constexpr UINT_PTR TIMER_BG_SCAN         = 4;
static constexpr UINT_PTR TIMER_RIGHT_HOLD      = 5;
static constexpr UINT_PTR TIMER_MOUSE_HOLD      = 6;
static constexpr UINT_PTR TIMER_TRIM            = 7;
static constexpr UINT_PTR TIMER_POST_RESIZE_REVEAL = 8;
static constexpr UINT_PTR TIMER_LEFT_HOLD       = 9;
static constexpr UINT_PTR TIMER_REWIND_TICK     = 10;
static constexpr uint64_t COPY_TAG = uint64_t{1} << 63;
static constexpr uint64_t TRACK_REPLY = uint64_t{1} << 61;
static constexpr uint64_t RESUME_REPLY = uint64_t{1} << 62;
static constexpr UINT TRAY_ICON_ID              = 1001;

static constexpr ULONG_PTR IPC_MAGIC_OPEN = 0x5A504F50; // 'ZPOP'
static constexpr ULONG_PTR IPC_MAGIC_QUIT = 0x5A505154; // 'ZPQT'
static constexpr ULONG_PTR IPC_MAGIC_SHOW = 0x5A505348; // 'ZPSH'

enum class MediaKind {
    None = 0,
    VideoAudio = 1,
    StaticImage = 2,
    AnimatedImage = 3
};

static bool IsImageGroup(MediaKind k) {
    return k == MediaKind::StaticImage || k == MediaKind::AnimatedImage;
}

static MediaKind ClassifyExtension(std::wstring ext) {
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

    static const wchar_t* kAnimImg[] = { L".gif", L".apng" };
    for (auto* e : kAnimImg) {
        if (ext == e) return MediaKind::AnimatedImage;
    }

    static const wchar_t* kStaticImg[] = {
        L".jpg", L".jpeg", L".png", L".webp", L".avif", L".jxl",
        L".heic", L".heif", L".bmp", L".tif", L".tiff", L".ico",
        L".tga", L".exr", L".hdr", L".qoi", L".ppm"
    };
    for (auto* e : kStaticImg) {
        if (ext == e) return MediaKind::StaticImage;
    }

    static const wchar_t* kVidAud[] = {
        // Video & Broadcast / Cinema containers
        L".mp4", L".mkv", L".avi", L".mov", L".wmv", L".flv", L".f4v", L".webm",
        L".m4v", L".ts", L".m2ts", L".mts", L".mxf", L".mpg", L".mpeg",
        L".3gp", L".3g2", L".rm", L".rmvb", L".vob", L".ogv", L".asf",
        L".divx", L".dv", L".y4m", L".h264", L".h265", L".hevc", L".av1",
        // Lossless & Lossy Audio
        L".mp3", L".flac", L".wav", L".ape", L".alac", L".wv", L".dsf", L".dff",
        L".tta", L".m4a", L".aac", L".ogg", L".opus", L".wma", L".ac3", L".eac3",
        L".dts", L".mka", L".aiff"
    };
    for (auto* e : kVidAud) {
        if (ext == e) return MediaKind::VideoAudio;
    }
    return MediaKind::None;
}

static const std::vector<const wchar_t*>& GetAllRegisteredExtensions() {
    static const std::vector<const wchar_t*> kAll = {
        // Video
        L".mp4", L".mkv", L".avi", L".mov", L".wmv", L".flv", L".f4v", L".webm",
        L".m4v", L".ts", L".m2ts", L".mts", L".mxf", L".mpg", L".mpeg",
        L".3gp", L".rmvb", L".vob", L".ogv", L".asf",
        // Audio
        L".mp3", L".flac", L".wav", L".ape", L".wv", L".dsf", L".m4a", L".aac",
        L".ogg", L".opus", L".wma", L".ac3", L".eac3", L".dts",
        // Images & HDR / Next-Gen Images
        L".jpg", L".jpeg", L".png", L".webp", L".avif", L".jxl", L".heic", L".heif",
        L".gif", L".apng", L".bmp", L".tif", L".tiff", L".tga", L".exr", L".hdr"
    };
    return kAll;
}

static constexpr UINT SUB_FIRST=10000, SUB_SECOND=11000, PASS_KEY=0x5A50;
static constexpr UINT WM_CLIP_DONE = WM_APP + 43;
static constexpr UINT WM_SNAP_LEFT=WM_APP+42;
static constexpr uint64_t STOP_TAG=uint64_t{1}<<59;
static constexpr uint64_t VSR_REPLY=uint64_t{1}<<58;
static constexpr uint64_t NIGHT_REPLY=uint64_t{1}<<57;
static constexpr uint64_t REWIND_SEEK_REPLY=uint64_t{1}<<56;
static constexpr uint64_t SCRUB_SEEK_REPLY=uint64_t{1}<<55;

enum MenuCmd : UINT {
    CMD_OPEN_FILE = 2001,
    CMD_TOGGLE_PLAY,
    CMD_TOGGLE_PLAYLIST,
    CMD_PREV_FILE,
    CMD_NEXT_FILE,
    CMD_RESET_ZOOM,
    CMD_FIT_WINDOW_TO_MEDIA,
    CMD_TOGGLE_FULLSCREEN,
    CMD_TOGGLE_TOPMOST,
    CMD_CYCLE_SUB,
    CMD_CYCLE_AUDIO,
    CMD_SPEED_050,
    CMD_SPEED_075,
    CMD_SPEED_100,
    CMD_SPEED_125,
    CMD_SPEED_150,
    CMD_SPEED_200,
    CMD_SPEED_300,
    CMD_SET_DEFAULT_PLAYER,
    CMD_CLOSE_STANDBY,
    CMD_QUIT_COMPLETELY,
    CMD_TOGGLE_EXTENSION_API,
    CMD_ROTATE, CMD_REVEAL_FILE, CMD_LOOP_STOP, CMD_LOOP_ONE, CMD_LOOP_NEXT,
    CMD_NIGHT, CMD_THUMB_PREVIEW, CMD_STARTUP, CMD_VSR, CMD_SYNC, CMD_COMPARE, CMD_PASS, CMD_NEXT_CHAPTER, CMD_BACKDROP, CMD_FRAME_KEYS, CMD_CLIP_EDITOR, CMD_CLIP_SAVE, CMD_CLIP_AS, CMD_CLIP_RESET
};

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), len, nullptr, nullptr);
    return out;
}

static std::wstring Utf8ToWide(const char* s) {
    if (!s || !*s) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), len);
    out.pop_back();
    return out;
}

class ZeroPlayerApp : private extensions::Host {
public:
    HINSTANCE hInst_ = nullptr;
    HWND hwndMain_ = nullptr;
    HWND hwndVideo_ = nullptr;

    extensions::Endpoint* extensionApi_ = nullptr;
    desktop::MediaControls systemMedia_;
    enum class Source { File, Web, Clipboard };
    Source source_=Source::File;
    review::ClipboardStream clip_;
    bool clipAvailable_=false, vsr_=false, smooth_=false;
    std::array<std::string,3> oldSync_;
    int backdrop_=0;
    bool pass_=false, temporaryTray_=false, comparison_=false, snapOnReveal_=false;
    HWND beside_=nullptr;
    std::optional<RECT> referencePlacement_;
    LONG_PTR previousStyle_=0;
    struct PendingDelete {
        std::wstring path;
        review::FileIdentity identity;
        uint64_t request;
        int64_t entry;
        bool ended=false, ack=false;
    };
    std::optional<PendingDelete> deletion_;
    bool recycling_=false, frameKeys_=true;
    std::optional<review::FileIdentity> openedIdentity_;
    uint64_t deleteAfterScan_=0;
    SeekPreview preview_;
    LibMpvApi mpv_;
    bool keepAwake_ = false, movingVideo_ = false, night_ = false, thumbnails_ = false;
    bool resumeEnabled_ = false, autoAdvanced_ = false, clearedTail_ = false;
    UINT loopMode_ = CMD_LOOP_STOP;
    bool defaultAnimationLoop_ = true;
    int rotation_ = 0;
    int pendingStep_ = 0;
    uint64_t resumeHookId_ = 0, copyRequest_ = 0;
    std::vector<std::pair<std::wstring,bool>> queuedTracks_; // path, audio
    std::string currentUtf8_;

    mpv_handle* mpvCtx_ = nullptr;
    BottomAmbientGlowBar ambientGlow_;
    ImageEdgeChevronIndicator edgeNav_;
    FloatingHudOverlay hud_;
    LazySpeedPopup speedPopup_;
    LazyPlaylistDrawer playlistDrawer_;
    PlayerHudState hudState_;

    // Media kind & Image Zoom/Pan state
    MediaKind currentKind_ = MediaKind::VideoAudio;
    double imageZoomLog2_ = 0.0;
    double imagePanX_ = 0.0;
    double imagePanY_ = 0.0;
    bool isPanningImage_ = false;
    POINT lastPanPt_ = {};

    // Async observed media properties
    bool eofReached_ = false;
    int64_t vidW_ = 0;
    int64_t vidH_ = 0;
    // mpv events describe a playlist entry. A command reply identifies the entry
    // created by our newest "loadfile replace", even after rapid Prev/Next input.
    uint64_t loadRequest_ = 0;
    int64_t requestedEntry_ = -1;
    int64_t eventEntry_ = -1;
    int64_t failedEntry_ = -1;
    bool entryLoaded_ = false;
    bool preserveSameAspect_ = false;
    ULONGLONG openTick_ = 0;

    // Window & First-Frame Gate states
    bool windowRevealed_ = false;
    bool inStandby_ = true;
    bool preferMaximized_ = false;
    static constexpr wchar_t windowPrefsKey_[] = L"Software\\ZeroPlayer";
    static constexpr wchar_t maximizedValue_[] = L"WindowMaximized";
    bool awaitingFirstFrame_ = false;
    bool firstFramePresented_ = false;
    bool waitingSwapChainSettle_ = false;
    bool loadFailed_ = false;
    bool resizePendingForFile_ = false;
    bool quitting_ = false;
    bool isFullscreen_ = false;
    bool isTopmost_ = false;
    bool cursorHidden_ = false;
    WINDOWPLACEMENT savedPlacement_ = { sizeof(WINDOWPLACEMENT) };

    // Mouse, anti-jitter, spatial retreat & adaptive top-zone double-tap state
    bool isLeftDown_ = false;
    bool didDragWindow_ = false;
    bool dismissedPopupOnDown_ = false;
    bool mouseDownOnLeftHalf_ = false;
    POINT dragStartPt_ = {};
    POINT lastCursorPt_ = {};
    POINT idleAnchorPt_ = {};
    ULONGLONG lastMouseActiveTick_ = 0;
    ULONGLONG lastTopZoneClickTick_ = 0;
    POINT lastTopZoneClickPt_ = {};

    // Temporary 2.5x forward & rewind boost (Right half / Right arrow = Forward, Left half / Left arrow = Rewind!)
    bool rightKeyPending_ = false;
    bool leftKeyPending_ = false;
    bool rightBoostActive_ = false;
    bool leftRewindKeyActive_ = false;
    bool mouseHoldBoostActive_ = false;
    bool mouseHoldRewindActive_ = false;
    double savedSpeedBeforeBoost_ = 1.0;

    // Adaptive frame-gated smooth rewind state
    bool rewindWasPaused_ = false;
    bool rewindSeekInFlight_ = false;
    ULONGLONG rewindAnchorWallTick_ = 0;
    ULONGLONG rewindLastSeekSendTick_ = 0;
    ULONGLONG lastRewindDecodeMs_ = 30;
    double rewindAnchorMediaSec_ = 0.0;

    // Frame-accurate in-flight gated seekbar scrubbing state
    bool scrubSeekInFlight_ = false;
    bool hasPendingScrubTarget_ = false;
    double pendingScrubTargetSec_ = 0.0;
    ULONGLONG lastScrubSendTick_ = 0;

    // Background async folder playlist scanner (smart-separated by VideoAudio vs Image!)
    std::wstring currentFilePath_;
    std::wstring currentFolder_;
    bool currentFolderIsImageGroup_ = false;
    std::vector<std::wstring> playlist_;
    bool playlistReady_ = false;
    bool playlistScanning_ = false;
    struct FolderScan {
        std::atomic<uint32_t> scanGen_{ 0 };
        std::mutex scanMutex_;
        std::vector<std::wstring> pendingScannedFiles_;
        std::wstring pendingScannedFolder_;
        bool pendingScannedIsImg_ = false;
    };
    std::shared_ptr<FolderScan> scan_=std::make_shared<FolderScan>();

    // High-resolution startup/open timer
    LARGE_INTEGER qpcFreq_ = {};
    LARGE_INTEGER qpcOpenStart_ = {};

    // Optional tray icon
    NOTIFYICONDATAW nid_ = {};
    bool trayAdded_ = false;

    std::string propertyText(const char* key) {
        char* value=mpv_.get_property_string(mpvCtx_,key);
        if (!value) return {};
        std::string copy(value);
        mpv_.free_mem(value);
        return copy;
    }

    void notice(const wchar_t* text) {
        MessageBoxW(hwndMain_,text,L"ZeroPlayer",MB_OK|MB_ICONINFORMATION);
    }

    void pasteMedia() {
        auto input=review::readClipboard(hwndMain_);
        if (!input.image.empty() && clipAvailable_) {
            const auto uri=clip_.publish(std::move(input.image),input.png);
            openMediaFile(Utf8ToWide(uri.c_str()),false,Source::Clipboard);
        } else if (!input.link.empty()) {
            openMediaFile(input.link,false,Source::Web);
        } else notice(L"请复制一张图片或 HTTP(S) 媒体直链。");
    }

    void applyBackdrop(int mode,bool report) {
        const char* color=mode==2?"#ffffff":(mode==0?"#303030":"#000000");
        bool ok=mpv_.set_property_string(mpvCtx_,"background-color",color)>=0 &&
                mpv_.set_property_string(mpvCtx_,"background",mode==1?"tiles":"color")>=0;
        if (ok && mode>=0) backdrop_=mode;
        if (!ok && report) notice(L"当前 libmpv 不支持此透明背景模式。");
    }

    void toggleVsr() {
        if (!vsr_ && (!extensionMediaReady() || !movingVideo_)) return;
        bool target = !vsr_;
        const char* cmd[]={"vf",vsr_?"remove":"add",vsr_?"@zp_vsr":"@zp_vsr:d3d11vpp=scale=2:scaling-mode=nvidia",nullptr};
        if (mpv_.command_async(mpvCtx_,VSR_REPLY,cmd)>=0) vsr_=target;
        else notice(L"此视频或当前 libmpv 无法应用 NVIDIA D3D11 超分滤镜。");
    }

    void toggleSync() {
        static constexpr const char* keys[]={"tscale","video-sync","interpolation"};
        static constexpr const char* wanted[]={"oversample","display-resample","yes"};
        std::array<std::string,3> before;
        for (int i=0;i<3;++i) {
            before[i]=propertyText(keys[i]);
            if (before[i].empty()) { notice(L"当前 libmpv 不支持该帧同步模式。"); return; }
        }
        for (int i=0;i<3;++i) {
            if (mpv_.set_property_string(mpvCtx_,keys[i],smooth_?oldSync_[i].c_str():wanted[i])<0) {
                while (--i>=0) mpv_.set_property_string(mpvCtx_,keys[i],before[i].c_str());
                notice(L"无法应用帧同步设置。");
                return;
            }
        }
        if (!smooth_) oldSync_=std::move(before);
        smooth_=!smooth_;
    }

    void refreshChapters() {
        hudState_.chapters.reset();
        if (!extensionMediaReady()) return;
        review::NodeProperty prop(mpv_,mpvCtx_,"chapter-list");
        auto& n=prop.node;
        if (n.format!=MPV_FORMAT_NODE_ARRAY || !n.u.list || !n.u.list->num) return;
        auto result=std::make_shared<review::Chapters>();
        for (int i=0;i<n.u.list->num;++i) {
            auto& row=n.u.list->values[i];
            auto time=review::field(row,"time",MPV_FORMAT_DOUBLE);
            auto title=review::field(row,"title",MPV_FORMAT_STRING);
            if (!time || !std::isfinite(time->u.double_) || time->u.double_<0) continue;
            auto label=title?Utf8ToWide(title->u.string):std::wstring{};
            result->push_back({time->u.double_,label.empty()?L"章节 "+std::to_wstring(i+1):label});
        }
        std::stable_sort(result->begin(),result->end(),[](const auto& a,const auto& b){return a.seconds<b.seconds;});
        hudState_.chapters=std::move(result);
    }

    void jumpChapter(bool next) {
        auto list=hudState_.chapters;
        if (!extensionMediaReady() || !list || list->empty()) return;
        auto it=review::after(*list,hudState_.positionSec+(next?0.025:-0.25));
        if (next && it==list->end()) return;
        if (!next && it!=list->begin()) --it;
        auto t=std::to_string(it->seconds);
        const char* cmd[]={"seek",t.c_str(),"absolute+exact",nullptr};
        mpv_.command_async(mpvCtx_,0,cmd);
    }

    using SubTracks=std::vector<std::pair<int64_t,std::wstring>>;
    SubTracks subtitleTracks() {
        SubTracks tracks;
        if (!extensionMediaReady()) return tracks;
        review::NodeProperty prop(mpv_,mpvCtx_,"track-list");
        auto& n=prop.node;
        if (n.format!=MPV_FORMAT_NODE_ARRAY || !n.u.list) return tracks;
        for (int i=0;i<n.u.list->num && tracks.size()<999;++i) {
            auto& row=n.u.list->values[i];
            auto type=review::field(row,"type",MPV_FORMAT_STRING);
            auto id=review::field(row,"id",MPV_FORMAT_INT64);
            if (!id || !type || strcmp(type->u.string,"sub")) continue;
            std::wstring label=std::to_wstring(id->u.int64);
            for (auto key:{"lang","title"}) {
                auto val=review::field(row,key,MPV_FORMAT_STRING);
                if (val) label+=L"  "+Utf8ToWide(val->u.string);
            }
            tracks.emplace_back(id->u.int64,std::move(label));
        }
        return tracks;
    }

    void subtitleMenu(HMENU parent,const SubTracks& tracks,bool secondary) {
        auto menu=CreatePopupMenu();
        auto current=propertyText(secondary?"secondary-sid":"sid");
        UINT base=secondary?SUB_SECOND:SUB_FIRST;
        AppendMenuW(menu,MF_STRING | (current=="no"?MF_CHECKED:0),base,L"关闭");
        for (size_t i=0;i<tracks.size();++i) {
            auto& [id,label]=tracks[i];
            AppendMenuW(menu,MF_STRING | (current==std::to_string(id)?MF_CHECKED:0),base+1+i,label.c_str());
        }
        AppendMenuW(parent,MF_POPUP,reinterpret_cast<UINT_PTR>(menu),secondary?L"副字幕（上方）":L"主字幕（下方）");
    }

    void changeSubtitle(bool scale,double delta) {
        if (!extensionMediaReady() || hudState_.isStaticImage) return;
        if (!scale) {
            int64_t pos=0;
            if (mpv_.get_property(mpvCtx_,"sub-pos",MPV_FORMAT_INT64,&pos)<0) return;
            pos=std::clamp<int64_t>(pos+static_cast<int64_t>(delta),0,150);
            if (mpv_.set_property(mpvCtx_,"sub-pos",MPV_FORMAT_INT64,&pos)<0) MessageBeep(MB_ICONWARNING);
            return;
        }
        auto key="sub-scale";
        double value=0;
        if (mpv_.get_property(mpvCtx_,key,MPV_FORMAT_DOUBLE,&value)<0) return;
        value=std::clamp(value+delta,0.25,5.0);
        if (mpv_.set_property(mpvCtx_,key,MPV_FORMAT_DOUBLE,&value)<0) MessageBeep(MB_ICONWARNING);
    }

    void beginRecycle() {
        if (deletion_ || recycling_ || !extensionMediaReady() || source_!=Source::File) return;
        if (!playlistReady_) { deleteAfterScan_=loadRequest_; startAsyncFolderScan(); return; }
        PendingDelete intent{currentFilePath_,{},loadRequest_,requestedEntry_};
        if (!openedIdentity_ || !review::identify(intent.path.c_str(),intent.identity) || intent.identity!=*openedIdentity_) { notice(L"无法确认文件身份，已取消回收。"); return; }
        preview_.reset();
        const char* stop[]={"stop",nullptr};
        if (mpv_.command_async(mpvCtx_,STOP_TAG|loadRequest_,stop)<0) { notice(L"无法停止当前媒体。"); return; }
        deletion_=std::move(intent);
    }

    void finishRecycle() {
        if (!deletion_ || !deletion_->ack || !deletion_->ended) return;
        auto intent=std::move(*deletion_);
        deletion_.reset();
        if (intent.request!=loadRequest_ || inStandby_ || quitting_) return;
        recycling_=true;
        bool ok=review::recycle(hwndMain_,intent.path,intent.identity);
        recycling_=false;
        if (quitting_ || inStandby_ || loadRequest_!=intent.request) return;
        if (!ok) {
            if (!openMediaFile(intent.path)) revealEmptyWindow();
            notice(L"Windows 未确认文件进入回收站。请检查文件位置，以及其他程序是否仍在占用它。");
            return;
        }
        auto it=std::find_if(playlist_.begin(),playlist_.end(),[&](const auto& p){return !_wcsicmp(p.c_str(),intent.path.c_str());});
        size_t idx=it==playlist_.end()?0:static_cast<size_t>(it-playlist_.begin());
        if (it!=playlist_.end()) playlist_.erase(it);
        hudState_.playlistCount=static_cast<int>(playlist_.size());
        if (!playlist_.empty()) {
            idx=(std::min)(idx,playlist_.size()-1);
            for (size_t n=0;n<playlist_.size();++n) {
                auto path=playlist_[(idx+n)%playlist_.size()];
                if (openMediaFile(path)) return;
            }
        }
        clearIntegration();
        currentFilePath_.clear();
        currentUtf8_.clear();
        currentFolder_.clear(); playlistReady_=false;
        hudState_.chapters.reset();
        revealEmptyWindow();
    }

    void setPassThrough(bool enable) {
        if (pass_==enable) return;
        if (enable && !RegisterHotKey(hwndMain_,PASS_KEY,MOD_ALT|MOD_CONTROL|MOD_NOREPEAT,'P')) {
            notice(L"Ctrl+Alt+P 已被占用，无法启用点击穿透。");
            return;
        }
        if (enable) {
            previousStyle_=GetWindowLongPtrW(hwndMain_,GWL_EXSTYLE);
            SetWindowLongPtrW(hwndMain_,GWL_EXSTYLE,previousStyle_|WS_EX_LAYERED|WS_EX_TRANSPARENT);
            if (!SetLayeredWindowAttributes(hwndMain_,0,179,LWA_ALPHA)) {
                SetWindowLongPtrW(hwndMain_,GWL_EXSTYLE,previousStyle_);
                UnregisterHotKey(hwndMain_,PASS_KEY);
                notice(L"当前窗口无法使用半透明模式。");
                return;
            }
            pass_=true;
            hideAllPopups(true); hud_.hideImmediate(); ambientGlow_.hideImmediate(); edgeNav_.hideImmediate();
            preview_.reset(); showCursorIfNeeded();
            temporaryTray_=!trayAdded_;
            if (temporaryTray_) addTrayIcon();
        } else {
            pass_=false;
            UnregisterHotKey(hwndMain_,PASS_KEY);
            SetWindowLongPtrW(hwndMain_,GWL_EXSTYLE,previousStyle_);
            if (temporaryTray_) removeTrayIcon();
            temporaryTray_=false;
        }
        SetWindowPos(hwndMain_,enable || isTopmost_?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
                     SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        if (!enable) wakeHud();
    }

    void snapHalf(HWND reference,bool right) {
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(MonitorFromWindow(reference,MONITOR_DEFAULTTONEAREST),&mi)) return;
        if (isFullscreen_) toggleFullscreen();
        if (IsZoomed(hwndMain_)) ShowWindow(hwndMain_,SW_RESTORE);
        auto r=mi.rcWork;
        LONG middle=r.left+(r.right-r.left)/2;
        if (right) r.left=middle; else r.right=middle;
        SetWindowPos(hwndMain_,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
    }

    void launchComparison(const wchar_t* path) {
        wchar_t exe[32768]{};
        if (!GetModuleFileNameW(nullptr,exe,32768)) return;
        std::wstring cmd=L"\""+std::wstring(exe)+L"\" --new-window --beside="+
            std::to_wstring(reinterpret_cast<UINT_PTR>(hwndMain_))+L" \""+path+L"\"";
        STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION process{};
        if (!CreateProcessW(exe,cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process)) {
            notice(L"无法启动对比窗口。"); return;
        }
        CloseHandle(process.hThread); CloseHandle(process.hProcess);
    }

    bool init(HINSTANCE hInst, const std::wstring& initialFile, bool daemonOnly, bool showTray) {
        hInst_ = hInst;
        QueryPerformanceFrequency(&qpcFreq_);

        if (!loadLibMpv()) {
            MessageBoxW(nullptr,
                L"未找到 libmpv-2.dll！\n\n"
                L"请任选以下方式完成配置：\n"
                L"1. 运行项目根目录下的 setup.ps1 一键自动配置；\n"
                L"2. 将 x64 版 libmpv-2.dll 放入 ZeroPlayer.exe 同级目录；\n"
                L"3. 设置环境变量 ZEROPLAYER_LIBMPV 指向 libmpv-2.dll。",
                L"ZeroPlayer 初始化失败", MB_ICONERROR);
            return false;
        }

        if (!comparison_) {
            DWORD saved = 0, bytes = sizeof(saved);
            if (RegGetValueW(HKEY_CURRENT_USER, windowPrefsKey_, maximizedValue_,
                             RRF_RT_REG_DWORD, nullptr, &saved, &bytes) == ERROR_SUCCESS) {
                preferMaximized_ = saved == 1;
            }
        }
        if (!createWindows()) return false;
        if (!initMpvEngine()) return false;

        ambientGlow_.init(hInst_, hwndMain_);
        edgeNav_.init(hInst_, hwndMain_);

        hud_.onAction = &ZeroPlayerApp::OnHudActionStatic;
        hud_.userData = this;
        hud_.init(hInst_, hwndMain_);

        speedPopup_.setup(hInst_, hwndMain_, [](double sp, void* u) {
            static_cast<ZeroPlayerApp*>(u)->setSpeed(sp);
        }, this);

        playlistDrawer_.setup(hInst_, hwndMain_, [](int idx, void* u) {
            auto* self = static_cast<ZeroPlayerApp*>(u);
            if (idx >= 0 && idx < static_cast<int>(self->playlist_.size())) {
                self->hudState_.playlistIndex = idx;
                self->openMediaFile(self->playlist_[idx], true);
            }
        }, this);

        if (daemonOnly && initialFile.empty()) SetTimer(hwndMain_, TIMER_TRIM, 30000, nullptr);
        if (showTray) {
            addTrayIcon();
        }

        if (!initialFile.empty()) {
            openMediaFile(initialFile);
        } else if (!daemonOnly) {
            revealEmptyWindow();
        }

        return true;
    }

    int runMessageLoop() {
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        finalCleanup();
        return (int)msg.wParam;
    }

private:
    bool editorOpen_ = false, clipHintShown_ = false;
    HMODULE clipModule_ = nullptr;
    ExportClipFn exportClip_ = nullptr;
    std::map<std::wstring, ClipSelection> selections_;
    std::thread clipWorker_;
    std::wstring clipResult_;

    bool extensionMediaReady() const {
        return mpvCtx_ && !quitting_ && !inStandby_ && hudState_.hasFile &&
               requestedEntry_ >= 0 && requestedEntry_ == eventEntry_ && entryLoaded_;
    }

    std::wstring stateJson() const override {
        const bool hasMedia = !inStandby_ && (hudState_.hasFile || loadFailed_);
        const bool ready = extensionMediaReady();
        const wchar_t* status = loadFailed_ ? L"error" : (ready ? L"ready" : (hasMedia ? L"loading" : L"empty"));
        std::wostringstream json;
        json.imbue(std::locale::classic());
        json.precision(15);
        json << L"{\"api_version\":1,\"status\":\"" << status
             << L"\",\"media_id\":" << extensions::quoteJson(hasMedia ? std::to_wstring(loadRequest_) : L"")
             << L",\"path\":" << extensions::quoteJson(hasMedia ? currentFilePath_ : L"")
             << L",\"is_image\":" << (hasMedia && hudState_.isStaticImage ? L"true" : L"false")
             << L",\"paused\":" << (ready ? (hudState_.paused ? L"true" : L"false") : L"null");
        auto addSeconds = [&](const wchar_t* key, double seconds, bool available) {
            json << L",\"" << key << L"\":";
            if (ready && available && std::isfinite(seconds)) json << seconds;
            else json << L"null";
        };
        addSeconds(L"position_seconds", hudState_.positionSec, hudState_.positionSec >= 0);
        addSeconds(L"duration_seconds", hudState_.durationSec, hudState_.durationSec > 0);
        json << L"}";
        return json.str();
    }

    std::wstring openLocalFile(const std::wstring& path) override {
        if (path.empty() || path.find(L'\0') != std::wstring::npos) return {};
        fs::path file(path);
        std::error_code ec;
        if (!file.is_absolute() || !fs::is_regular_file(file, ec) ||
            ClassifyExtension(file.extension().wstring()) == MediaKind::None) return {};
        return openMediaFile(path) ? std::to_wstring(loadRequest_) : L"";
    }

    bool canControlMedia(std::wstring_view mediaId) const {
        return extensionMediaReady() && !hudState_.isStaticImage &&
               mediaId == std::to_wstring(loadRequest_);
    }

    bool setPaused(std::wstring_view mediaId, bool paused) override {
        if (!canControlMedia(mediaId)) return false;
        int flag = paused ? 1 : 0;
        return mpv_.set_property(mpvCtx_, "pause", MPV_FORMAT_FLAG, &flag) >= 0;
    }

    bool seekSeconds(std::wstring_view mediaId, double seconds) override {
        if (!canControlMedia(mediaId) ||
            (hudState_.durationSec > 0 && seconds > hudState_.durationSec)) return false;
        int seekable = 0;
        if (mpv_.get_property(mpvCtx_, "seekable", MPV_FORMAT_FLAG, &seekable) < 0 || !seekable)
            return false;
        return mpv_.set_property(mpvCtx_, "time-pos", MPV_FORMAT_DOUBLE, &seconds) >= 0;
    }

    bool canClipCurrentFile() const {
        return source_ == Source::File && movingVideo_ && extensionMediaReady() &&
               std::isfinite(hudState_.durationSec) && hudState_.durationSec > 0;
    }

    void clipMessage(const std::wstring& text) {
        if (!mpvCtx_ || inStandby_ || quitting_) return;
        auto utf8 = WideToUtf8(text);
        const char* args[]{"show-text", utf8.c_str(), "3200", nullptr};
        mpv_.command_async(mpvCtx_, 0, args);
    }

    ClipSelection& currentSelection() {
        const auto duration = hudState_.durationSec;
        auto it = selections_.try_emplace(currentFilePath_, ClipSelection{
            std::clamp(hudState_.positionSec, 0.0, duration), duration}).first;
        auto& range = it->second;
        range.end = std::min(range.end, duration);
        range.start = std::min(range.start, range.end);
        return range;
    }

    void syncClipHud() {
        hudState_.clipActive = editorOpen_ && canClipCurrentFile();
        if (!hudState_.clipActive) return;
        auto& selection = currentSelection();
        hudState_.clipStart = selection.start;
        hudState_.clipEnd = selection.end;
        hudState_.clipMark = selection.marker.value_or(-1);
        hudState_.clipMediaId = loadRequest_;
        if (hudState_.paused && !clipHintShown_) {
            clipHintShown_ = true;
            clipMessage(L"Q 剪掉前面  ·  W 剪掉后面  ·  E 标记两端");
        }
    }

    void releaseClipModule() {
        if (clipModule_ && !editorOpen_ && !clipWorker_.joinable()) {
            FreeLibrary(clipModule_);
            clipModule_ = nullptr;
            exportClip_ = nullptr;
        }
    }

    void leaveClipSession() {
        editorOpen_ = clipHintShown_ = hudState_.clipActive = false;
        selections_.clear();
        releaseClipModule();
    }

    void openClipEditor() {
        if (!canClipCurrentFile()) return;
        if (!clipModule_) {
            wchar_t exe[32768];
            auto length = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
            if (!length || length >= std::size(exe)) return;
            auto path = fs::path(exe).parent_path() / L"ZeroClip.dll";
            clipModule_ = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            exportClip_ = clipModule_ ? reinterpret_cast<ExportClipFn>(GetProcAddress(clipModule_, "ExportClipV2")) : nullptr;
            if (!exportClip_) {
                releaseClipModule();
                clipMessage(L"请将同版本的 ZeroClip.dll 放在播放器旁。");
                return;
            }
        }
        editorOpen_ = !editorOpen_;
        releaseClipModule();
        syncClipHud();
        wakeHud();
    }

    bool clipInputEnabled() const {
        return editorOpen_ && canClipCurrentFile() && hudState_.paused;
    }

    void changeClipPoint(int key, double seconds) {
        if (!clipInputEnabled() || !std::isfinite(seconds)) return;
        auto& selection = currentSelection();
        double t = std::clamp(seconds, 0.0, hudState_.durationSec);
        if (key == 'E') selection.mark(t);
        else selection.setEdge(key == 'Q', t);
        syncClipHud();
        wakeHud();
    }

    void exportSelection(bool saveAs) {
        if (!clipInputEnabled() || clipWorker_.joinable()) return;
        auto selection = currentSelection();
        if (selection.marker || selection.end <= selection.start) {
            clipMessage(selection.marker ? L"再按 E 标记另一端" : L"请选择一段有时长的画面");
            return;
        }
        auto input = currentFilePath_;
        auto defaults = clip_output::read();
        auto output = clip_output::target(input, defaults);
        auto request = loadRequest_;
        if (saveAs && !clip_output::choose(hwndMain_, output, defaults)) return;
        if (!clipInputEnabled() || request != loadRequest_ || clipWorker_.joinable()) return;
        if (_wcsicmp(output.extension().c_str(), L".mp4")) {
            clipMessage(L"请选择 MP4 文件名"); return;
        }
        if (saveAs && GetFileAttributesW(output.c_str()) != INVALID_FILE_ATTRIBUTES) {
            clipMessage(L"该文件已存在，请使用新名称"); return;
        }
        try {
            clipWorker_ = std::thread([this, fn = exportClip_, input, output, selection, defaults, saveAs] {
                wchar_t message[2048]{};
                bool ok = fn(input.c_str(),output.c_str(),selection.start,selection.end,!saveAs,message,std::size(message));
                clipResult_ = message;
                if (ok && saveAs && !clip_output::save(defaults)) clipResult_ += L"（默认位置保存失败）";
                PostMessageW(hwndMain_, WM_CLIP_DONE, 0, 0);
            });
            clipMessage(L"正在导出片段…");
        } catch (...) { clipMessage(L"无法启动导出"); }
    }

    void clipOptions() {
        if (!editorOpen_ || !canClipCurrentFile()) return;
        auto request = loadRequest_;
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING | (clipInputEnabled() && !clipWorker_.joinable() ? 0 : MF_GRAYED), CMD_CLIP_AS, L"另存为…");
        AppendMenuW(menu, MF_STRING | (clipWorker_.joinable() ? MF_GRAYED : 0), CMD_CLIP_RESET, L"恢复跟随原片");
        POINT pt{}; GetCursorPos(&pt);
        auto cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwndMain_, nullptr);
        DestroyMenu(menu);
        if (request == loadRequest_ && editorOpen_) execMenuCmd(cmd);
    }

    void toggleExtensionApi() {
        if (extensionApi_) {
            extensions::Endpoint::disable(extensionApi_);
        } else if (!quitting_ && !inStandby_ && FAILED(extensions::Endpoint::enable(*this, extensionApi_))) {
            MessageBoxW(hwndMain_, L"无法开启本机扩展接口。", L"ZeroPlayer", MB_OK | MB_ICONWARNING);
        }
    }

    bool loadLibMpv() {
        auto tryLoadDll = [&](const fs::path& dllPath) -> bool {
            std::error_code ec;
            if (dllPath.empty() || !fs::is_regular_file(dllPath, ec)) return false;
            fs::path dir = dllPath.parent_path();
            if (!dir.empty()) SetDllDirectoryW(dir.c_str());
            return mpv_.load(dllPath.c_str());
        };

        wchar_t exePath[32768]{};
        GetModuleFileNameW(nullptr, exePath, 32768);
        fs::path exeDir = fs::path(exePath).parent_path();

        // 1. Portable side-by-side libmpv-2.dll (highest priority)
        if (tryLoadDll(exeDir / L"libmpv-2.dll")) return true;

        // 2. Explicit ZEROPLAYER_LIBMPV environment variable (file or directory)
        wchar_t envBuf[32768]{};
        DWORD envLen = GetEnvironmentVariableW(L"ZEROPLAYER_LIBMPV", envBuf, 32768);
        if (envLen > 0 && envLen < 32768) {
            fs::path envPath(envBuf);
            std::error_code ec;
            if (fs::is_directory(envPath, ec)) {
                if (tryLoadDll(envPath / L"libmpv-2.dll")) return true;
            } else if (tryLoadDll(envPath)) {
                return true;
            }
        }

        // 3. Common Windows mpv / mpv.net / Scoop / Winget installation directories
        auto getEnvDir = [](const wchar_t* name) -> fs::path {
            wchar_t buf[32768]{};
            DWORD n = GetEnvironmentVariableW(name, buf, 32768);
            return (n > 0 && n < 32768) ? fs::path(buf) : fs::path{};
        };
        const fs::path localAppData = getEnvDir(L"LOCALAPPDATA");
        const fs::path progFiles    = getEnvDir(L"ProgramFiles");
        const fs::path userProfile  = getEnvDir(L"USERPROFILE");

        std::vector<fs::path> candidates;
        if (!localAppData.empty()) {
            candidates.push_back(localAppData / L"Programs" / L"mpv.net" / L"libmpv-2.dll");
            candidates.push_back(localAppData / L"Programs" / L"mpv" / L"libmpv-2.dll");
        }
        if (!progFiles.empty()) {
            candidates.push_back(progFiles / L"mpv.net" / L"libmpv-2.dll");
            candidates.push_back(progFiles / L"mpv" / L"libmpv-2.dll");
        }
        if (!userProfile.empty()) {
            candidates.push_back(userProfile / L"scoop" / L"apps" / L"mpv" / L"current" / L"libmpv-2.dll");
            candidates.push_back(userProfile / L"scoop" / L"apps" / L"mpvnet" / L"current" / L"libmpv-2.dll");
        }
        for (const auto& c : candidates) {
            if (tryLoadDll(c)) return true;
        }

        // 4. System PATH fallback
        wchar_t foundInPath[32768]{};
        if (SearchPathW(nullptr, L"libmpv-2.dll", nullptr, 32768, foundInPath, nullptr) > 0) {
            if (tryLoadDll(foundInPath)) return true;
        }
        return false;
    }

    bool createWindows() {
        HICON appIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(101));
        if (!appIcon) appIcon = LoadIconW(nullptr, IDI_APPLICATION);

        WNDCLASSEXW wcMain = { sizeof(wcMain) };
        wcMain.style = 0; // Disable sluggish 500ms OS CS_DBLCLKS; we run our own 240ms adaptive top-zone detector!
        wcMain.lpfnWndProc = &ZeroPlayerApp::MainWndProc;
        wcMain.hInstance = hInst_;
        wcMain.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wcMain.hIcon = appIcon;
        wcMain.hIconSm = appIcon;
        wcMain.hbrBackground = nullptr;
        wcMain.lpszClassName = comparison_?L"ZeroPlayerCompareWnd":L"ZeroPlayerMainWnd";
        RegisterClassExW(&wcMain);

        WNDCLASSEXW wcVid = { sizeof(wcVid) };
        wcVid.style = 0;
        wcVid.lpfnWndProc = &ZeroPlayerApp::VideoChildWndProc;
        wcVid.hInstance = hInst_;
        wcVid.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wcVid.hbrBackground = nullptr;
        wcVid.lpszClassName = L"ZeroPlayerVideoSurface";
        RegisterClassExW(&wcVid);

        DWORD style = WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;
        hwndMain_ = CreateWindowExW(
            WS_EX_ACCEPTFILES,
            wcMain.lpszClassName,
            L"ZeroPlayer",
            style,
            CW_USEDEFAULT, CW_USEDEFAULT, 960, 540,
            nullptr, nullptr, hInst_, this);

        if (!hwndMain_) return false;

        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwndMain_, 20, &dark, sizeof(dark));
        DWORD corner = 2;
        DwmSetWindowAttribute(hwndMain_, 33, &corner, sizeof(corner));
        MARGINS margins = { 0, 0, 0, 1 };
        DwmExtendFrameIntoClientArea(hwndMain_, &margins);

        setWindowCloak(true);

        hwndVideo_ = CreateWindowExW(
            0, wcVid.lpszClassName, L"",
            WS_CHILD | WS_VISIBLE,
            0, 0, 960, 540,
            hwndMain_, nullptr, hInst_, this);

        return hwndVideo_ != nullptr;
    }

    bool initMpvEngine() {
        mpvCtx_ = mpv_.create();
        if (!mpvCtx_) return false;

        int64_t wid = static_cast<int64_t>(reinterpret_cast<intptr_t>(hwndVideo_));
        mpv_.set_option(mpvCtx_, "wid", MPV_FORMAT_INT64, &wid);

        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        fs::path shaderCacheDir = fs::path(exePath).parent_path() / L"shader_cache";
        std::error_code ec;
        fs::create_directories(shaderCacheDir, ec);
        std::string shaderCacheUtf8 = WideToUtf8(shaderCacheDir.wstring());

        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
            fs::path dir = fs::path(local) / L"ZeroPlayer" / L"watch_later";
            CoTaskMemFree(local);
            fs::create_directories(dir, ec);
            if (!ec) resumeEnabled_ = mpv_.set_option_string(mpvCtx_, "watch-later-directory",
                WideToUtf8(dir.wstring()).c_str()) >= 0;
        }
        mpv_.set_option_string(mpvCtx_, "resume-playback", resumeEnabled_ ? "yes" : "no");
        mpv_.set_option_string(mpvCtx_, "watch-later-options", "start");
        mpv_.set_option_string(mpvCtx_, "save-position-on-quit", "no");
        mpv_.set_option_string(mpvCtx_, "stop-screensaver", "no");
        mpv_.set_option_string(mpvCtx_, "video-recenter", "no");
        // Core Zero-Copy D3D11 Flip Pipeline
        mpv_.set_option_string(mpvCtx_, "vo", "gpu-next");
        mpv_.set_option_string(mpvCtx_, "gpu-api", "d3d11");
        mpv_.set_option_string(mpvCtx_, "d3d11-flip", "yes");
        mpv_.set_option_string(mpvCtx_, "hwdec", "d3d11va");
        mpv_.set_option_string(mpvCtx_, "force-window", "immediate");
        mpv_.set_option_string(mpvCtx_, "gpu-shader-cache-dir", shaderCacheUtf8.c_str());

        // Cinema-Grade Adaptive HDR / Dolby Vision / Wide-Gamut Color Management (libplacebo)
        // - System HDR ON  -> Native 10-bit HDR Passthrough
        // - System HDR OFF -> Zero-latency dynamic spline tone-mapping + perceptual gamut mapping
        mpv_.set_option_string(mpvCtx_, "target-colorspace-hint", "yes");
        mpv_.set_option_string(mpvCtx_, "tone-mapping", "spline");
        mpv_.set_option_string(mpvCtx_, "gamut-mapping-mode", "perceptual");
        mpv_.set_option_string(mpvCtx_, "hdr-compute-peak", "yes");
        mpv_.set_option_string(mpvCtx_, "allow-delayed-peak-detect", "yes");
        mpv_.set_option_string(mpvCtx_, "icc-profile-auto", "yes");

        // High-precision GPU image & video scaling
        mpv_.set_option_string(mpvCtx_, "scale", "spline36");
        mpv_.set_option_string(mpvCtx_, "dscale", "mitchell");
        mpv_.set_option_string(mpvCtx_, "linear-downscaling", "yes");
        mpv_.set_option_string(mpvCtx_, "image-display-duration", "inf");

        // Instant Playback, Audio Keep-Alive & Fast Seek
        mpv_.set_option_string(mpvCtx_, "hr-seek", "no");
        mpv_.set_option_string(mpvCtx_, "audio-stream-silence", "yes");
        mpv_.set_option_string(mpvCtx_, "audio-wait-open", "0");
        mpv_.set_option_string(mpvCtx_, "autosync", "30");
        mpv_.set_option_string(mpvCtx_, "keep-open", "yes");
        mpv_.set_option_string(mpvCtx_, "idle", "yes");
        mpv_.set_option_string(mpvCtx_, "osc", "no");
        mpv_.set_option_string(mpvCtx_, "osd-bar", "no");
        mpv_.set_option_string(mpvCtx_, "input-default-bindings", "no");
        mpv_.set_option_string(mpvCtx_, "input-vo-keyboard", "no");
        mpv_.set_option_string(mpvCtx_, "sub-auto", "fuzzy");
        mpv_.set_option_string(mpvCtx_, "cache", "yes");
        mpv_.set_option_string(mpvCtx_, "demuxer-max-bytes", "150MiB");
        mpv_.set_option_string(mpvCtx_, "demuxer-max-back-bytes", "50MiB");

        mpv_.set_option_string(mpvCtx_,"sub-file-paths",WideToUtf8(L"Subs;字幕").c_str());
        mpv_.set_option_string(mpvCtx_,"secondary-sub-ass-override","strip");
        mpv_.set_option_string(mpvCtx_,"secondary-sub-align-y","top");
        mpv_.set_option_string(mpvCtx_,"ytdl","no");
        if (mpv_.initialize(mpvCtx_) < 0) return false;

        clipAvailable_=mpv_.stream_cb_add_ro(mpvCtx_,"zpclip",&clip_,review::ClipboardStream::open)>=0;
        mpv_.observe_property(mpvCtx_,15,"chapter-list",MPV_FORMAT_NONE);
        if (resumeEnabled_) resumeEnabled_ = mpv_.hook_add(mpvCtx_, 0, "on_unload", 50) >= 0;

        mpv_.observe_property(mpvCtx_, 1,  "pause",                  MPV_FORMAT_FLAG);
        mpv_.observe_property(mpvCtx_, 2,  "time-pos",               MPV_FORMAT_DOUBLE);
        mpv_.observe_property(mpvCtx_, 3,  "duration",               MPV_FORMAT_DOUBLE);
        mpv_.observe_property(mpvCtx_, 4,  "volume",                 MPV_FORMAT_DOUBLE);
        mpv_.observe_property(mpvCtx_, 5,  "mute",                   MPV_FORMAT_FLAG);
        mpv_.observe_property(mpvCtx_, 6,  "speed",                  MPV_FORMAT_DOUBLE);
        mpv_.observe_property(mpvCtx_, 7,  "hwdec-current",          MPV_FORMAT_STRING);
        mpv_.observe_property(mpvCtx_, 8,  "eof-reached",            MPV_FORMAT_FLAG);
        mpv_.observe_property(mpvCtx_, 9,  "dwidth",                 MPV_FORMAT_INT64);
        mpv_.observe_property(mpvCtx_, 10, "dheight",                MPV_FORMAT_INT64);
        mpv_.observe_property(mpvCtx_, 14, "video-out-params/rotate", MPV_FORMAT_INT64);
        mpv_.observe_property(mpvCtx_, 12, "video-params/gamma",     MPV_FORMAT_STRING);
        mpv_.observe_property(mpvCtx_, 13, "video-params/primaries", MPV_FORMAT_STRING);

        mpv_.set_wakeup_callback(mpvCtx_, [](void* d) {
            auto* app = static_cast<ZeroPlayerApp*>(d);
            if (app && app->hwndMain_) {
                PostMessageW(app->hwndMain_, WM_MPV_WAKEUP, 0, 0);
            }
        }, this);

        return true;
    }

    bool hasMovingVideo() const {
        int64_t track = 0;
        int image = 0, cover = 0;
        if (mpv_.get_property(mpvCtx_,"current-tracks/video/id",MPV_FORMAT_INT64,&track)<0 || track<=0)
            return false;
        mpv_.get_property(mpvCtx_,"current-tracks/video/image",MPV_FORMAT_FLAG,&image);
        mpv_.get_property(mpvCtx_,"current-tracks/video/albumart",MPV_FORMAT_FLAG,&cover);
        return !image && !cover;
    }

    void setAwake(bool wanted) {
        if (wanted == keepAwake_) return;
        auto flags = wanted ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS;
        if (SetThreadExecutionState(flags)) keepAwake_=wanted;
    }

    void clearIntegration() {
        setAwake(false);
        movingVideo_=false;
        hudState_.canClip=hudState_.clipActive=false;
        copyRequest_=0;
        systemMedia_.clear();
        preview_.reset();
    }

    void syncPlaybackServices() {
        hudState_.canClip = canClipCurrentFile();
        bool active=extensionMediaReady() && !hudState_.isStaticImage;
        setAwake(active && movingVideo_ && firstFramePresented_ && !hudState_.paused && !eofReached_);
        // Address early cleanup by path so a delayed command cannot erase the next file.
        if (source_==Source::File && active && resumeEnabled_ && movingVideo_ && firstFramePresented_) {
            bool inTail=playback::resumeAction(true,hudState_.durationSec,hudState_.positionSec,eofReached_)
                        == playback::Resume::erase;
            if (inTail && !clearedTail_) {
                const char* remove[]={"delete-watch-later-config",currentUtf8_.c_str(),nullptr};
                clearedTail_=mpv_.command_async(mpvCtx_,0,remove)>=0;
            } else if (!inTail) clearedTail_=false;
        }
        if (active && !comparison_)
            systemMedia_.sync(hwndMain_,hudState_.title,movingVideo_,hudState_.paused || eofReached_,playlist_.size()>1);
        else if (systemMedia_.enabled()) systemMedia_.clear();
        if (!queuedTracks_.empty() && extensionMediaReady()) {
            auto tracks=std::move(queuedTracks_);
            queuedTracks_.clear();
            if (!movingVideo_) { MessageBeep(MB_ICONWARNING); return; }
            for (const auto& [path,audio] : tracks) {
                auto file=WideToUtf8(path);
                const char* cmd[]={audio?"audio-add":"sub-add",file.c_str(),"select",nullptr};
                mpv_.command_async(mpvCtx_,TRACK_REPLY,cmd);
            }
        }
    }

    // Query the outgoing mpv entry inside on_unload. The UI can already have
    // switched to a different path or entered standby. Release the hook only
    // after mpv finishes the write/delete, before it loads the next entry.
    void saveOnUnload(uint64_t hook) {
        auto path=propertyText("path");
        if (path.empty() || path.find("://")!=std::string::npos) { mpv_.hook_continue(mpvCtx_,hook); return; }
        double duration=0, position=-1;
        int ended=0;
        mpv_.get_property(mpvCtx_,"duration",MPV_FORMAT_DOUBLE,&duration);
        mpv_.get_property(mpvCtx_,"time-pos",MPV_FORMAT_DOUBLE,&position);
        mpv_.get_property(mpvCtx_,"eof-reached",MPV_FORMAT_FLAG,&ended);
        auto action=playback::resumeAction(hasMovingVideo(),duration,position,ended!=0);
        if (action != playback::Resume::skip) {
            const char* cmd[]={action==playback::Resume::save?"write-watch-later-config":"delete-watch-later-config",nullptr};
            resumeHookId_=hook;
            if (mpv_.command_async(mpvCtx_,RESUME_REPLY,cmd)>=0) return;
        }
        mpv_.hook_continue(mpvCtx_,hook);
    }

    bool repeatsFile() const {
        return loopMode_ == CMD_LOOP_ONE || (defaultAnimationLoop_ && currentKind_ == MediaKind::AnimatedImage);
    }

    void advanceAtEof() {
        if (deletion_ || deleteAfterScan_ || recycling_) return;
        if (loopMode_!=CMD_LOOP_NEXT || !extensionMediaReady() || !eofReached_ ||
            autoAdvanced_ || hudState_.isStaticImage) return;
        int ended=0;
        if (mpv_.get_property(mpvCtx_,"eof-reached",MPV_FORMAT_FLAG,&ended)<0 || !ended) return;
        if (!playlistReady_) { startAsyncFolderScan(); return; }
        autoAdvanced_=true;
        int next=hudState_.playlistIndex+1;
        if (next<static_cast<int>(playlist_.size())) switchPlaylistOffset(1);
    }

    bool mediaButton(int cmd) {
        if (!extensionMediaReady() || hudState_.isStaticImage) return false;
        switch (cmd) {
        case APPCOMMAND_MEDIA_PLAY_PAUSE: togglePlayPause(); break;
        case APPCOMMAND_MEDIA_PLAY:
            if (eofReached_) togglePlayPause();
            else mpv_.set_property_string(mpvCtx_,"pause","no");
            break;
        case APPCOMMAND_MEDIA_PAUSE: mpv_.set_property_string(mpvCtx_,"pause","yes"); break;
        case APPCOMMAND_MEDIA_NEXTTRACK: switchPlaylistOffset(1); break;
        case APPCOMMAND_MEDIA_PREVIOUSTRACK: switchPlaylistOffset(-1); break;
        default: return false;
        }
        return true;
    }

    void copyImage() {
        if (!extensionMediaReady() || vidW_ <= 0 || copyRequest_) return;
        const char* cmd[]={"screenshot-raw","video",nullptr};
        copyRequest_=COPY_TAG|loadRequest_;
        if (mpv_.command_async(mpvCtx_,copyRequest_,cmd)<0) {
            copyRequest_=0;
            MessageBeep(MB_ICONWARNING);
        }
    }

    bool stepFrame(std::wstring_view id,bool back) override {
        return canControlMedia(id) && frameStep(back);
    }

    bool frameStep(bool back) {
        if (!extensionMediaReady() || !movingVideo_) return false;
        const char* cmd[]={back?"frame-back-step":"frame-step",nullptr};
        bool accepted=mpv_.command_async(mpvCtx_,0,cmd)>=0;
        if (accepted) wakeHud();
        return accepted;
    }

    void rotateMedia() {
        if (!extensionMediaReady() || vidW_ <= 0) return;
        int next=(rotation_+90)%360;
        auto value=std::to_string(next);
        if (mpv_.set_property_string(mpvCtx_,"video-rotate",value.c_str())>=0) {
            rotation_=next;
            resizePendingForFile_=true;
            preserveSameAspect_=false;
            resetImageZoom(true);
        }
    }

    void toggleNight() {
        bool target = !night_;
        const char* cmd[]={"af",night_?"remove":"add",night_?"@zp_night":"@zp_night:lavfi=[dynaudnorm=f=150:g=9:m=4:p=0.90]",nullptr};
        if (mpv_.command_async(mpvCtx_,NIGHT_REPLY,cmd)>=0) night_=target;
        else MessageBoxW(hwndMain_,L"当前 libmpv 无法切换夜间音量均衡。",L"ZeroPlayer",MB_ICONWARNING);
    }

    void handleDrop(HDROP drop, bool attachAudio) {
        std::wstring media;
        std::vector<std::pair<std::wstring,bool>> tracks;
        UINT count=DragQueryFileW(drop,0xffffffff,nullptr,0);
        for (UINT i=0;i<count;++i) {
            UINT len=DragQueryFileW(drop,i,nullptr,0);
            std::wstring path(len+1,L'\0');
            if (!DragQueryFileW(drop,i,path.data(),len+1)) continue;
            path.resize(len);
            auto ext=fs::path(path).extension().wstring();
            std::transform(ext.begin(),ext.end(),ext.begin(),::towlower);
            bool sub=ext==L".srt" || ext==L".ass" || ext==L".ssa" || ext==L".vtt" || ext==L".sup";
            bool audio=attachAudio && (ext==L".mka" || ext==L".mp3" || ext==L".flac");
            if (sub || audio) tracks.emplace_back(std::move(path),audio);
            else if (media.empty()) media=std::move(path);
        }
        if (!media.empty() && !openMediaFile(media)) return;
        if (tracks.empty()) return;
        if (!hudState_.hasFile || inStandby_) { MessageBeep(MB_ICONWARNING); return; }
        queuedTracks_.insert(queuedTracks_.end(),tracks.begin(),tracks.end());
        syncPlaybackServices();
    }

    void setWindowCloak(bool cloak) {
        if (!hwndMain_) return;
        BOOL val = cloak ? TRUE : FALSE;
        DwmSetWindowAttribute(hwndMain_, 13 /*DWMWA_CLOAK*/, &val, sizeof(val));
    }

    bool centerAndFitWindow(int vidW, int vidH, bool keepCenterIfVisible) {
        if (isFullscreen_ || IsZoomed(hwndMain_)) return false;
        if (vidW <= 0 || vidH <= 0) { vidW = 960; vidH = 540; }

        POINT refPt = {};
        RECT curRc = {};
        GetWindowRect(hwndMain_, &curRc);
        int oldW = curRc.right - curRc.left;
        int oldH = curRc.bottom - curRc.top;

        if (keepCenterIfVisible && windowRevealed_) {
            refPt.x = (curRc.left + curRc.right) / 2;
            refPt.y = (curRc.top + curRc.bottom) / 2;
        } else {
            GetCursorPos(&refPt);
        }

        HMONITOR hMon = MonitorFromPoint(refPt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfoW(hMon, &mi);

        int workW = mi.rcWork.right - mi.rcWork.left;
        int workH = mi.rcWork.bottom - mi.rcWork.top;
        auto [targetW, targetH] = player_layout::fitMedia(vidW, vidH, workW, workH,
                                                         GetDpiForWindow(hwndMain_) / 96.0f);

        int x, y;
        if (keepCenterIfVisible && windowRevealed_) {
            x = refPt.x - targetW / 2;
            y = refPt.y - targetH / 2;
        } else {
            x = mi.rcWork.left + (workW - targetW) / 2;
            y = mi.rcWork.top + (workH - targetH) / 2;
        }

        x = std::clamp(x, (int)mi.rcWork.left, (std::max)((int)mi.rcWork.left, (int)mi.rcWork.right - targetW));
        y = std::clamp(y, (int)mi.rcWork.top, (std::max)((int)mi.rcWork.top, (int)mi.rcWork.bottom - targetH));

        if (curRc.left == x && curRc.top == y && oldW == targetW && oldH == targetH) return false;
        SetWindowPos(hwndMain_, nullptr, x, y, targetW, targetH, SWP_NOZORDER | SWP_NOACTIVATE);
        return (oldW != targetW || oldH != targetH);
    }

    // Set size while still cloaked so the first revealed frame has the final geometry.
    void showWindowForOpen() {
        if (!comparison_ && preferMaximized_) {
            if (!IsWindowVisible(hwndMain_) || !IsZoomed(hwndMain_)) {
                ShowWindow(hwndMain_, SW_SHOWMAXIMIZED);
            }
        } else if (!IsWindowVisible(hwndMain_)) {
            ShowWindow(hwndMain_, SW_SHOWNOACTIVATE);
        }
    }

    void rememberWindowMode(bool maximized) {
        if (comparison_ || !windowRevealed_ || quitting_ || preferMaximized_ == maximized) return;
        preferMaximized_ = maximized;
        const DWORD value = maximized ? 1 : 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, windowPrefsKey_, maximizedValue_,
                        REG_DWORD, &value, sizeof(value));
    }

    void forceBringToFront() {
        if (!hwndMain_) return;
        if (IsIconic(hwndMain_)) ShowWindow(hwndMain_, SW_RESTORE);

        if (!isTopmost_) {
            SetWindowPos(hwndMain_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            SetWindowPos(hwndMain_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        } else {
            SetWindowPos(hwndMain_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        }
        SetForegroundWindow(hwndMain_);
        SetFocus(hwndMain_);
    }

    void revealEmptyWindow() {
        if (quitting_ || awaitingFirstFrame_) return;
        KillTimer(hwndMain_, TIMER_TRIM);
        inStandby_ = false;
        hudState_.hasFile = false;
        hudState_.isStaticImage = false;
        loadFailed_ = false;
        hudState_.title.clear();
        centerAndFitWindow(960, 540, false);
        showWindowForOpen();
        forceBringToFront();
        setWindowCloak(false);
        windowRevealed_ = true;
        wakeHud();
        SetTimer(hwndMain_, TIMER_HUD_TICK, 16, nullptr);
    }

    void revealAfterFirstFrame(bool timedOut = false) {
        if (quitting_ || inStandby_ || !awaitingFirstFrame_) return;
        if (snapOnReveal_) {
            snapOnReveal_=false;
            resizePendingForFile_=false;
            snapHalf(IsWindow(beside_)?beside_:hwndMain_,true);
            if (IsWindow(beside_)) PostMessageW(beside_,WM_SNAP_LEFT,0,0);
        }
        KillTimer(hwndMain_, TIMER_REVEAL_FALLBACK);
        KillTimer(hwndMain_, TIMER_POST_RESIZE_REVEAL);
        waitingSwapChainSettle_ = false;
        awaitingFirstFrame_ = false;
        if (!timedOut) {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            hudState_.lastOpenMs = static_cast<double>(now.QuadPart - qpcOpenStart_.QuadPart) * 1000.0 /
                                   static_cast<double>(qpcFreq_.QuadPart);
        }

        if (!windowRevealed_) {
            forceBringToFront();
            hud_.currentAlpha = 0.0f;
            hud_.targetAlpha = 0.0f;
            hud_.syncPositionAndRender(hudState_);
            ambientGlow_.syncAndRender(hudState_, 0.0f);

            setWindowCloak(false);
            windowRevealed_ = true;
            SetForegroundWindow(hwndMain_);
            GetCursorPos(&lastCursorPt_);
            idleAnchorPt_ = lastCursorPt_;
            SetTimer(hwndMain_, TIMER_HUD_TICK, 16, nullptr);
        }

        if (!playlistReady_ && !playlistScanning_ && !currentFolder_.empty()) {
            SetTimer(hwndMain_, TIMER_BG_SCAN, 160, nullptr);
        }
    }

    void resetImageZoom(bool wake = false) {
        imageZoomLog2_ = 0.0;
        imagePanX_ = 0.0;
        imagePanY_ = 0.0;
        hudState_.imageZoomPct = 100.0;
        if (mpvCtx_) {
            double zero = 0.0;
            mpv_.set_property_async(mpvCtx_, 0, "video-zoom", MPV_FORMAT_DOUBLE, &zero);
            mpv_.set_property_async(mpvCtx_, 0, "video-pan-x", MPV_FORMAT_DOUBLE, &zero);
            mpv_.set_property_async(mpvCtx_, 0, "video-pan-y", MPV_FORMAT_DOUBLE, &zero);
        }
        if (wake) wakeHud();
    }

    std::pair<double,double> fittedImageSize(RECT rc) const {
        if (vidW_ <= 0 || vidH_ <= 0 || rc.right <= 0 || rc.bottom <= 0) return {};
        double fit = (std::min)(rc.right / double(vidW_), rc.bottom / double(vidH_));
        return {fit * vidW_, fit * vidH_};
    }

    void stepImageZoom(double deltaLog2, const POINT* screen = nullptr) {
        if (!mpvCtx_ || (!hudState_.isStaticImage && !movingVideo_)) return;
        const double next = std::clamp(imageZoomLog2_ + deltaLog2, -2.0, 4.0);
        RECT rc{}; GetClientRect(hwndVideo_, &rc);
        auto [w,h] = fittedImageSize(rc);
        if (screen && w > 0 && h > 0) {
            POINT pt=*screen; ScreenToClient(hwndVideo_, &pt);
            imagePanX_ = playback::anchoredPan(imagePanX_, pt.x-rc.right*0.5, w, imageZoomLog2_, next);
            imagePanY_ = playback::anchoredPan(imagePanY_, pt.y-rc.bottom*0.5, h, imageZoomLog2_, next);
            mpv_.set_property_async(mpvCtx_, 0, "video-pan-x", MPV_FORMAT_DOUBLE, &imagePanX_);
            mpv_.set_property_async(mpvCtx_, 0, "video-pan-y", MPV_FORMAT_DOUBLE, &imagePanY_);
        }
        imageZoomLog2_ = next;
        hudState_.imageZoomPct = std::exp2(next)*100.0;
        mpv_.set_property_async(mpvCtx_, 0, "video-zoom", MPV_FORMAT_DOUBLE, &imageZoomLog2_);
        wakeHud();
    }

    void panZoomedImageByPixels(int dx, int dy) {
        if (!mpvCtx_ || (!hudState_.isStaticImage && !movingVideo_)) return;
        RECT rc{}; GetClientRect(hwndVideo_, &rc);
        auto [w,h] = fittedImageSize(rc);
        if (w<=0 || h<=0) return;
        imagePanX_ += dx/(w*std::exp2(imageZoomLog2_));
        imagePanY_ += dy/(h*std::exp2(imageZoomLog2_));
        mpv_.set_property_async(mpvCtx_, 0, "video-pan-x", MPV_FORMAT_DOUBLE, &imagePanX_);
        mpv_.set_property_async(mpvCtx_, 0, "video-pan-y", MPV_FORMAT_DOUBLE, &imagePanY_);
    }

    bool openMediaFile(const std::wstring& rawPath, bool fromPlaylistSwitch = false, Source source=Source::File) {
        if (recycling_ || quitting_ || !mpvCtx_ || rawPath.empty()) return false;

        std::wstring cleanPath = rawPath;
        if (cleanPath.size() >= 2 && cleanPath.front() == L'"' && cleanPath.back() == L'"') {
            cleanPath = cleanPath.substr(1, cleanPath.size() - 2);
        }
        std::error_code ec;
        if (source==Source::File && !fs::is_regular_file(cleanPath, ec)) return false;
        deletion_.reset();
        deleteAfterScan_=0;
        setPassThrough(false);
        if (source!=Source::Clipboard) clip_.clear();
        if (vsr_) {
            const char* remove[]={"vf","remove","@zp_vsr",nullptr};
            mpv_.command_async(mpvCtx_,0,remove);
            vsr_=false;
        }
        if (source!=Source::Clipboard) referencePlacement_.reset();
        source_=source;
        hudState_.chapters.reset();

        KillTimer(hwndMain_, TIMER_TRIM);
        clearIntegration();
        queuedTracks_.clear();
        pendingStep_=0;
        autoAdvanced_=false;
        clearedTail_=false;
        rotation_=0;
        mpv_.set_property_string(mpvCtx_,"video-rotate","0");
        loadFailed_ = false;
        QueryPerformanceCounter(&qpcOpenStart_);
        KillTimer(hwndMain_, TIMER_POST_RESIZE_REVEAL);
        waitingSwapChainSettle_ = false;
        awaitingFirstFrame_ = true;
        firstFramePresented_ = false;
        // Browsing Prev/Next inside an open window keeps the outer window frame locked (0 resize jump!).
        // Opening a brand-new external file cloaks cleanly so D3D11 SwapChain resizes invisibly before reveal!
        if (windowRevealed_ && !fromPlaylistSwitch && !isFullscreen_ && !IsZoomed(hwndMain_)) {
            hideAllPopups(true);
            hud_.hideImmediate();
            ambientGlow_.hideImmediate();
            edgeNav_.hideImmediate();
            setWindowCloak(true);
            windowRevealed_ = false;
        }
        resizePendingForFile_ = !(fromPlaylistSwitch && windowRevealed_);
        preserveSameAspect_ = false;
        requestedEntry_ = -1;
        openTick_ = GetTickCount64();
        vidW_ = vidH_ = 0;
        hudState_.imageW = hudState_.imageH = 0;
        hudState_.lastOpenMs = 0;
        eofReached_ = false;
        inStandby_ = false;
        isPanningImage_ = false;
        scrubSeekInFlight_ = false;
        hasPendingScrubTarget_ = false;
        cancelAllTempSpeedBoosts();
        resetImageZoom(false);

        currentFilePath_ = source==Source::File?fs::absolute(cleanPath, ec).wstring():cleanPath;
        openedIdentity_.reset();
        review::FileIdentity identity;
        if (source==Source::File && review::identify(currentFilePath_.c_str(),identity)) openedIdentity_=identity;
        fs::path p(source==Source::File?currentFilePath_:L"");

        MediaKind detected = source==Source::Clipboard?MediaKind::StaticImage:ClassifyExtension(p.extension().wstring());
        currentKind_ = (detected == MediaKind::None) ? MediaKind::VideoAudio : detected;
        bool wantImgGroup = IsImageGroup(currentKind_);

        hudState_.title = source==Source::Clipboard?L"剪贴板图片":source==Source::Web?L"网络媒体":p.filename().wstring();
        applyBackdrop(wantImgGroup?backdrop_:-1,false);
        hudState_.hasFile = true;
        hudState_.isStaticImage = (currentKind_ == MediaKind::StaticImage);
        hudState_.isHdr = false;
        hudState_.paused = false;
        hudState_.positionSec = 0.0;
        hudState_.durationSec = 0.0;

        // Animated GIFs / APNGs loop seamlessly like on a phone; normal videos play once & keep-open
        mpv_.set_property_string(mpvCtx_, "loop-file",
                                 repeatsFile() ? "inf" : "no");

        std::wstring newFolder = p.parent_path().wstring();
        if (source!=Source::File) {
            ++scan_->scanGen_;
            KillTimer(hwndMain_,TIMER_BG_SCAN);
            currentFolder_.clear(); playlist_.clear(); playlistScanning_=false; playlistReady_=true;
            hudState_.playlistCount=hudState_.playlistIndex=0;
        } else if (!fromPlaylistSwitch) {
            if (_wcsicmp(newFolder.c_str(), currentFolder_.c_str()) != 0 ||
                wantImgGroup != currentFolderIsImageGroup_) {
                ++scan_->scanGen_;
                currentFolder_ = newFolder;
                currentFolderIsImageGroup_ = wantImgGroup;
                playlist_.clear();
                playlistReady_ = false;
                playlistScanning_ = false;
                hudState_.playlistCount = 0;
                hudState_.playlistIndex = 0;
                KillTimer(hwndMain_, TIMER_BG_SCAN);
            } else if (playlistReady_) {
                updateActiveIndexInExistingPlaylist();
            }
        }

        if (!windowRevealed_) {
            setWindowCloak(true);
            showWindowForOpen();
            GetCursorPos(&lastCursorPt_);
            idleAnchorPt_ = lastCursorPt_;
            hud_.hideImmediate();
            ambientGlow_.hideImmediate();
            edgeNav_.hideImmediate();
        } else if (!fromPlaylistSwitch) {
            forceBringToFront();
        }

        currentUtf8_ = WideToUtf8(currentFilePath_);
        const char* cmd[] = { "loadfile", currentUtf8_.c_str(), "replace", nullptr };
        SetTimer(hwndMain_, TIMER_REVEAL_FALLBACK, 380, nullptr);
        if (mpv_.command_async(mpvCtx_, ++loadRequest_, cmd) < 0) {
            mediaOpenFailed();
            return false;
        }

        int pauseFlag = 0;
        mpv_.set_property_async(mpvCtx_, 0, "pause", MPV_FORMAT_FLAG, &pauseFlag);

        playlistDrawer_.updateDataIfOpen(playlist_, hudState_.playlistIndex, !playlistReady_);
        return true;
    }

    void updateActiveIndexInExistingPlaylist() {
        hudState_.playlistCount = static_cast<int>(playlist_.size());
        for (size_t i = 0; i < playlist_.size(); ++i) {
            if (_wcsicmp(playlist_[i].c_str(), currentFilePath_.c_str()) == 0) {
                hudState_.playlistIndex = static_cast<int>(i);
                return;
            }
        }
    }

    void startAsyncFolderScan() {
        KillTimer(hwndMain_, TIMER_BG_SCAN);
        if (playlistReady_ || playlistScanning_ || currentFolder_.empty()) return;

        playlistScanning_ = true;
        uint32_t gen = ++scan_->scanGen_;
        std::wstring folderToScan = currentFolder_;
        bool scanImagesOnly = currentFolderIsImageGroup_;
        HWND targetHwnd = hwndMain_;

        std::thread([scan=scan_, gen, folderToScan, scanImagesOnly, targetHwnd]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

            std::vector<std::wstring> found;
            std::error_code ec;
            for (fs::directory_iterator it(folderToScan,ec), end; !ec && it!=end; it.increment(ec)) {
                const auto& entry=*it;
                if (scan->scanGen_.load() != gen) return;
                if (entry.is_regular_file(ec)) {
                    MediaKind k = ClassifyExtension(entry.path().extension().wstring());
                    if (k != MediaKind::None && IsImageGroup(k) == scanImagesOnly) {
                        found.push_back(entry.path().wstring());
                    }
                }
            }
            if (scan->scanGen_.load() != gen) return;

            std::sort(found.begin(), found.end(), [](const std::wstring& a, const std::wstring& b) {
                return StrCmpLogicalW(a.c_str(), b.c_str()) < 0;
            });

            {
                std::lock_guard<std::mutex> lk(scan->scanMutex_);
                if (scan->scanGen_.load() != gen) return;
                scan->pendingScannedFolder_ = folderToScan;
                scan->pendingScannedIsImg_ = scanImagesOnly;
                scan->pendingScannedFiles_ = std::move(found);
            }
            if (IsWindow(targetHwnd)) {
                PostMessageW(targetHwnd, WM_PLAYLIST_READY, static_cast<WPARAM>(gen), 0);
            }
        }).detach();
    }

    void onAsyncPlaylistReady(uint32_t gen) {
        if (gen != scan_->scanGen_.load()) return;
        {
            std::lock_guard<std::mutex> lk(scan_->scanMutex_);
            if (_wcsicmp(scan_->pendingScannedFolder_.c_str(), currentFolder_.c_str()) != 0 ||
                scan_->pendingScannedIsImg_ != currentFolderIsImageGroup_) return;
            playlist_ = std::move(scan_->pendingScannedFiles_);
        }
        playlistScanning_ = false;
        playlistReady_ = true;
        updateActiveIndexInExistingPlaylist();
        if (deleteAfterScan_ && std::exchange(deleteAfterScan_,0)==loadRequest_) { beginRecycle(); return; }
        if (pendingStep_ && !inStandby_ && !quitting_) {
            switchPlaylistOffset(std::exchange(pendingStep_,0));
        }
        syncPlaybackServices();
        advanceAtEof();
        playlistDrawer_.updateDataIfOpen(playlist_, hudState_.playlistIndex, false);
    }

    void switchPlaylistOffset(int delta) {
        if (!hudState_.hasFile || inStandby_) return;
        if (!playlistReady_) {
            pendingStep_=std::clamp(pendingStep_+delta,-1000000,1000000);
            startAsyncFolderScan();
            return;
        }
        if (playlist_.size() <= 1) return;
        int n = static_cast<int>(playlist_.size());
        int nextIdx = (hudState_.playlistIndex + delta % n + n) % n;
        hudState_.playlistIndex = nextIdx;
        openMediaFile(playlist_[nextIdx], true);
        wakeHud();
    }

    bool isTempBoostActive() const {
        return rightBoostActive_ || mouseHoldBoostActive_ || leftRewindKeyActive_ || mouseHoldRewindActive_;
    }

    bool isTempRewindActive() const {
        return leftRewindKeyActive_ || mouseHoldRewindActive_;
    }

    // DPI- & Aspect-Adaptive Top Fullscreen Double-Tap Zone:
    // - Video Mode: Top 22% of window height, clamped to [46 DIP .. 132 DIP] and <= 45% of usable height above HUD.
    //   The main ~80% body of the video NEVER triggers accidental fullscreen no matter how fast you pause/resume!
    // - Photo Mode: Any area outside the Left/Right 14% page-flip strips.
    bool isInFullscreenDoubleTapZone(POINT screenPt) const {
        if (hudState_.isStaticImage) {
            return getImageEdgeNavZone(screenPt) == 0;
        }
        RECT rc{};
        if (!GetClientRect(hwndMain_, &rc)) return false;
        POINT clientPt = screenPt;
        ScreenToClient(hwndMain_, &clientPt);
        int clientW = rc.right - rc.left;
        int clientH = rc.bottom - rc.top;
        if (clientW <= 0 || clientH <= 0) return false;
        if (clientPt.x < 0 || clientPt.x >= clientW || clientPt.y < 0) return false;

        float dpiScale = GetDpiForWindow(hwndMain_) / 96.0f;
        int bottomReserve = static_cast<int>(82 * dpiScale);
        int usableH = (std::max)(static_cast<int>(40 * dpiScale), clientH - bottomReserve);

        int zoneH = static_cast<int>(clientH * 0.22f);
        zoneH = std::clamp(zoneH, static_cast<int>(46 * dpiScale), static_cast<int>(132 * dpiScale));
        zoneH = (std::min)(zoneH, static_cast<int>(usableH * 0.45f));
        return clientPt.y < zoneH;
    }

    bool isPointOnLeftHalf(POINT screenPt) const {
        RECT rc{};
        if (!GetClientRect(hwndMain_, &rc)) return false;
        POINT clientPt = screenPt;
        ScreenToClient(hwndMain_, &clientPt);
        int w = rc.right - rc.left;
        return w > 0 && clientPt.x < (w / 2);
    }

    void toggleSpeedPopup() {
        if (hudState_.isStaticImage) {
            resetImageZoom(true);
            return;
        }
        playlistDrawer_.hide(false);
        speedPopup_.toggle(hud_.getSpeedButtonScreenRect(),
                           isTempBoostActive() ? savedSpeedBeforeBoost_ : hudState_.speed);
        syncPopupFlags();
        wakeHud();
    }

    void togglePlaylistDrawer() {
        if (!hudState_.hasFile) return;
        speedPopup_.hide(false);
        if (!playlistReady_ && !playlistScanning_) {
            startAsyncFolderScan();
        }
        playlistDrawer_.toggle(hud_.getHudScreenRect(), playlist_, hudState_.playlistIndex, !playlistReady_);
        syncPopupFlags();
        wakeHud();
    }

    void hideAllPopups(bool immediate = false) {
        speedPopup_.hide(immediate);
        playlistDrawer_.hide(immediate);
        syncPopupFlags();
    }

    void syncPopupFlags() {
        hudState_.speedPopupOpen = speedPopup_.isOpen();
        hudState_.playlistOpen = playlistDrawer_.isOpen();
    }

    void enterWarmStandby() {
        leaveClipSession();
        if (comparison_) { requestFullQuit(); return; }
        setPassThrough(false);
        deletion_.reset(); deleteAfterScan_=0; clip_.clear(); hudState_.chapters.reset();
        if (quitting_) return;
        clearIntegration();
        queuedTracks_.clear();
        pendingStep_=0;
        SetTimer(hwndMain_, TIMER_TRIM, 30000, nullptr);
        extensions::Endpoint::disable(extensionApi_);
        if (isFullscreen_) toggleFullscreen();

        cancelAllTempSpeedBoosts();
        resetImageZoom(false);
        hideAllPopups(true);
        hud_.hideImmediate();
        ambientGlow_.hideImmediate();
        edgeNav_.hideImmediate();
        KillTimer(hwndMain_, TIMER_HUD_TICK);
        KillTimer(hwndMain_, TIMER_REVEAL_FALLBACK);
        KillTimer(hwndMain_, TIMER_POST_RESIZE_REVEAL);
        KillTimer(hwndMain_, TIMER_BG_SCAN);
        waitingSwapChainSettle_ = false;
        showCursorIfNeeded();

        setWindowCloak(true);
        ShowWindow(hwndMain_, SW_HIDE);

        windowRevealed_ = false;
        inStandby_ = true;
        loadFailed_ = false;
        awaitingFirstFrame_ = false;
        resizePendingForFile_ = false;
        eofReached_ = false;
        vidW_ = 0;
        vidH_ = 0;
        hudState_.hasFile = false;
        hudState_.isStaticImage = false;
        hudState_.isHdr = false;

        if (mpvCtx_) {
            const char* cmd[] = { "stop", nullptr };
            mpv_.command_async(mpvCtx_, 0, cmd);
        }
    }

    void requestFullQuit() {
        if (quitting_) return;
        setPassThrough(false); deletion_.reset(); deleteAfterScan_=0;
        quitting_ = true;
        clearIntegration();
        extensions::Endpoint::disable(extensionApi_);
        ++scan_->scanGen_;

        cancelAllTempSpeedBoosts();
        hideAllPopups(true);
        hud_.hideImmediate();
        ambientGlow_.hideImmediate();
        edgeNav_.hideImmediate();
        KillTimer(hwndMain_, TIMER_HUD_TICK);
        KillTimer(hwndMain_, TIMER_REVEAL_FALLBACK);
        KillTimer(hwndMain_, TIMER_POST_RESIZE_REVEAL);
        KillTimer(hwndMain_, TIMER_BG_SCAN);
        waitingSwapChainSettle_ = false;
        showCursorIfNeeded();
        removeTrayIcon();

        setWindowCloak(true);
        ShowWindow(hwndMain_, SW_HIDE);

        if (mpvCtx_) {
            const char* cmd[] = { "quit", nullptr };
            mpv_.command_async(mpvCtx_, 0, cmd);
            SetTimer(hwndMain_, TIMER_QUIT_FALLBACK, 5000, nullptr);
        } else {
            DestroyWindow(hwndMain_);
        }
    }

    void mediaOpenFailed() {
        if (quitting_ || inStandby_) return;
        clearIntegration();
        queuedTracks_.clear();
        loadFailed_ = true;
        requestedEntry_ = -1;
        resizePendingForFile_ = false;
        hudState_.hasFile = false;
        hudState_.isStaticImage = false;
        hudState_.title = source_==Source::File?L"无法打开 "+fs::path(currentFilePath_).filename().wstring():L"无法打开"+hudState_.title;
        revealAfterFirstFrame(true);
        wakeHud();
    }

    void refreshMediaGeometry() {
        if (inStandby_ || quitting_ || !mpvCtx_ || !entryLoaded_ ||
            requestedEntry_ < 0 || eventEntry_ != requestedEntry_) return;

        // Both values are read for this entry. Notifications for just one axis
        // (or unchanged dimensions between files) cannot reuse an old height.
        int64_t w = 0, h = 0;
        if (mpv_.get_property(mpvCtx_, "dwidth", MPV_FORMAT_INT64, &w) >= 0 &&
            mpv_.get_property(mpvCtx_, "dheight", MPV_FORMAT_INT64, &h) >= 0 &&
            w > 0 && h > 0 && w <= INT32_MAX && h <= INT32_MAX) {
            int64_t rotate=0;
            mpv_.get_property(mpvCtx_, "video-out-params/rotate", MPV_FORMAT_INT64, &rotate);
            if (rotate % 180 == 90) std::swap(w,h);
            vidW_ = hudState_.imageW = w;
            vidH_ = hudState_.imageH = h;
            if (resizePendingForFile_) {
                resizePendingForFile_ = false;
                bool sizeChanged = centerAndFitWindow(static_cast<int>(w), static_cast<int>(h), windowRevealed_);
                fitPinnedReference();
                if (sizeChanged && !windowRevealed_) {
                    // Give vo_gpu_next's VO thread 1 VSync (~24ms) to finish IDXGISwapChain::ResizeBuffers
                    // and present at the new dimensions BEFORE uncloaking!
                    waitingSwapChainSettle_ = true;
                    SetTimer(hwndMain_, TIMER_POST_RESIZE_REVEAL, 24, nullptr);
                }
            }
        } else if (firstFramePresented_ && resizePendingForFile_) {
            int64_t audio = 0, video = 0;
            if (mpv_.get_property(mpvCtx_, "current-tracks/audio/id", MPV_FORMAT_INT64, &audio) >= 0 &&
                mpv_.get_property(mpvCtx_, "current-tracks/video/id", MPV_FORMAT_INT64, &video) < 0) {
                // Keep the size request alive for a video track that appears later.
                revealAfterFirstFrame();
                return;
            }
        }
        if (firstFramePresented_ && !resizePendingForFile_ && !waitingSwapChainSettle_) {
            revealAfterFirstFrame();
        }
    }

    void onRevealTimeout() {
        if (!awaitingFirstFrame_ || inStandby_ || quitting_) return;
        refreshMediaGeometry();
        if (!awaitingFirstFrame_) return;
        // A WM_TIMER posted for an earlier open may still be in the queue.
        const auto elapsed = GetTickCount64() - openTick_;
        bool restarted = entryLoaded_ && requestedEntry_ >= 0 &&
                         eventEntry_ == requestedEntry_ && firstFramePresented_;
        if ((restarted && elapsed >= 380) || elapsed >= 2000)
            revealAfterFirstFrame(true);
    }

    void fitWindowToCurrentMedia() {
        if (vidW_ > 0 && vidH_ > 0) {
            if (isFullscreen_) toggleFullscreen();
            centerAndFitWindow(static_cast<int>(vidW_), static_cast<int>(vidH_), true);
            syncOverlaysPosition();
        }
    }

    // Returns -1 for Left 14% Prev-Photo zone, +1 for Right 14% Next-Photo zone, 0 otherwise
    int getImageEdgeNavZone(POINT screenPt) const {
        if (!windowRevealed_ || inStandby_ || !hudState_.hasFile || !hudState_.isStaticImage) return 0;
        if (hudState_.playlistCount <= 1) return 0;
        if (speedPopup_.isOpen() || playlistDrawer_.isOpen()) return 0;

        RECT rc{};
        GetWindowRect(hwndMain_, &rc);
        if (!PtInRect(&rc, screenPt)) return 0;

        // Exclude outer 8px resize border and bottom HUD toolbar zone
        float s = GetDpiForWindow(hwndMain_) / 96.0f;
        int resizeBorder = isFullscreen_ ? 0 : static_cast<int>(8 * s);
        int bottomHudGuard = static_cast<int>(72 * s);
        if (screenPt.y >= rc.bottom - bottomHudGuard || screenPt.y < rc.top + resizeBorder) return 0;
        if (screenPt.x < rc.left + resizeBorder || screenPt.x >= rc.right - resizeBorder) return 0;

        if (hud_.hwnd && IsWindowVisible(hud_.hwnd) && hud_.currentAlpha > 0.1f) {
            RECT rcHud{};
            GetWindowRect(hud_.hwnd, &rcHud);
            if (PtInRect(&rcHud, screenPt)) return 0;
        }

        int w = rc.right - rc.left;
        int zoneW = std::clamp(static_cast<int>(w * 0.14f), static_cast<int>(44 * s), static_cast<int>(115 * s));
        if (screenPt.x < rc.left + resizeBorder + zoneW) return -1;
        if (screenPt.x >= rc.right - resizeBorder - zoneW) return +1;
        return 0;
    }

    void handleMpvEvents() {
        if (!mpvCtx_) return;
        bool geometryChanged = false, chaptersChanged=false;
        while (true) {
            mpv_event* ev = mpv_.wait_event(mpvCtx_, 0.0);
            if (!ev || ev->event_id == MPV_EVENT_NONE) break;

            switch (ev->event_id) {
            case MPV_EVENT_SHUTDOWN: {
                clearIntegration();
                KillTimer(hwndMain_, TIMER_QUIT_FALLBACK);
                mpv_.destroy(mpvCtx_);
                mpvCtx_ = nullptr;
                DestroyWindow(hwndMain_);
                return;
            }
            case MPV_EVENT_HOOK:
                if (auto* hook=static_cast<mpv_event_hook*>(ev->data)) saveOnUnload(hook->id);
                break;
            case MPV_EVENT_COMMAND_REPLY:
                if (ev->reply_userdata & STOP_TAG && !(ev->reply_userdata & COPY_TAG)) {
                    if (deletion_ && ev->reply_userdata==(STOP_TAG|deletion_->request)) {
                        if (ev->error<0) { deletion_.reset(); MessageBeep(MB_ICONWARNING); }
                        else deletion_->ack=true;
                    }
                    break;
                }
                if (ev->reply_userdata == SCRUB_SEEK_REPLY) {
                    scrubSeekInFlight_ = false;
                    flushPendingScrubSeek();
                    break;
                }
                if (ev->reply_userdata == REWIND_SEEK_REPLY) {
                    lastRewindDecodeMs_ = GetTickCount64() - rewindLastSeekSendTick_;
                    rewindSeekInFlight_ = false;
                    break;
                }
                if (ev->reply_userdata == VSR_REPLY) {
                    if (ev->error<0) { vsr_=false; notice(L"此视频或当前显卡环境暂无法启用 NVIDIA D3D11 超分滤镜。"); }
                    break;
                }
                if (ev->reply_userdata == NIGHT_REPLY) {
                    if (ev->error<0) { night_=false; MessageBoxW(hwndMain_,L"当前 libmpv 无法切换夜间音量均衡。",L"ZeroPlayer",MB_ICONWARNING); }
                    break;
                }
                if (ev->reply_userdata == TRACK_REPLY) {
                    if (ev->error<0) MessageBeep(MB_ICONWARNING);
                    break;
                }
                if (ev->reply_userdata == RESUME_REPLY) {
                    mpv_.hook_continue(mpvCtx_,resumeHookId_);
                    break;
                }
                if (ev->reply_userdata & COPY_TAG) {
                    if (ev->reply_userdata == copyRequest_) {
                        copyRequest_ = 0;
                        auto* cmd = static_cast<mpv_event_command*>(ev->data);
                        if (ev->error < 0 || !cmd || !desktop::copyFrame(hwndMain_,cmd->result))
                            MessageBeep(MB_ICONWARNING);
                    }
                    break;
                }
                if (!inStandby_ && ev->reply_userdata != 0 && ev->reply_userdata == loadRequest_) {
                    if (ev->error < 0) {
                        mediaOpenFailed();
                    } else {
                        // The app issues replace-only loads. Entry 0 is the new request.
                        mpv_.get_property(mpvCtx_, "playlist/0/id", MPV_FORMAT_INT64, &requestedEntry_);
                        if (requestedEntry_ >= 0 && requestedEntry_ == failedEntry_) mediaOpenFailed();
                        geometryChanged = chaptersChanged = true;
                    }
                }
                break;
            case MPV_EVENT_START_FILE:
                eventEntry_ = ev->data ? static_cast<mpv_event_start_file*>(ev->data)->playlist_entry_id : -1;
                entryLoaded_ = false;
                firstFramePresented_ = false;
                break;
            case MPV_EVENT_END_FILE: {
                auto* end = static_cast<mpv_event_end_file*>(ev->data);
                if (deletion_ && end && end->playlist_entry_id==deletion_->entry) deletion_->ended=true;
                if (end && end->error < 0) {
                    failedEntry_ = end->playlist_entry_id;
                    if (failedEntry_ == requestedEntry_) mediaOpenFailed();
                }
                entryLoaded_ = false;
                firstFramePresented_ = false;
                break;
            }
            case MPV_EVENT_FILE_LOADED:
                chaptersChanged=true;
                entryLoaded_ = true;
                geometryChanged = true;
                break;
            case MPV_EVENT_VIDEO_RECONFIG:
                geometryChanged = true;
                break;
            case MPV_EVENT_PLAYBACK_RESTART:
                firstFramePresented_ = true;
                if (rewindSeekInFlight_) {
                    lastRewindDecodeMs_ = GetTickCount64() - rewindLastSeekSendTick_;
                    rewindSeekInFlight_ = false;
                }
                if (scrubSeekInFlight_) {
                    scrubSeekInFlight_ = false;
                    flushPendingScrubSeek();
                }
                geometryChanged = true;
                break;
            case MPV_EVENT_PROPERTY_CHANGE: {
                auto* prop = static_cast<mpv_event_property*>(ev->data);
                if (!prop || !prop->name) break;
                std::string name = prop->name;

                if (name=="chapter-list") chaptersChanged=true;
                if (name == "pause" && prop->format == MPV_FORMAT_FLAG && prop->data) {
                    hudState_.paused = (*static_cast<int*>(prop->data) != 0);
                } else if (name == "eof-reached" && prop->format == MPV_FORMAT_FLAG && prop->data) {
                    eofReached_ = (*static_cast<int*>(prop->data) != 0);
                    if (!eofReached_) autoAdvanced_ = false;
                    if (eofReached_ && !hudState_.isStaticImage) {
                        cancelAllTempSpeedBoosts();
                        hudState_.paused = true;
                        wakeHud();
                    }
                } else if (name == "time-pos" && prop->format == MPV_FORMAT_DOUBLE && prop->data) {
                    if (!isTempRewindActive() && !hud_.draggingSeek) {
                        hudState_.positionSec = *static_cast<double*>(prop->data);
                    }
                } else if (name == "duration" && prop->format == MPV_FORMAT_DOUBLE && prop->data) {
                    hudState_.durationSec = *static_cast<double*>(prop->data);
                    // Auto-promote animated WebP / AVIF (>0.25s multi-frame) from StaticImage to AnimatedImage!
                    if (currentKind_ == MediaKind::StaticImage && hudState_.durationSec > 0.25 &&
                        extensionMediaReady() && hasMovingVideo()) {
                        currentKind_ = MediaKind::AnimatedImage;
                        hudState_.isStaticImage = false;
                        mpv_.set_property_string(mpvCtx_, "loop-file", repeatsFile() ? "inf" : "no");
                    }
                } else if (name == "volume" && prop->format == MPV_FORMAT_DOUBLE && prop->data) {
                    hudState_.volume = *static_cast<double*>(prop->data);
                } else if (name == "mute" && prop->format == MPV_FORMAT_FLAG && prop->data) {
                    hudState_.muted = (*static_cast<int*>(prop->data) != 0);
                } else if (name == "speed" && prop->format == MPV_FORMAT_DOUBLE && prop->data) {
                    hudState_.speed = *static_cast<double*>(prop->data);
                    speedPopup_.updateIfOpen(hud_.getSpeedButtonScreenRect(),
                                             isTempBoostActive() ? savedSpeedBeforeBoost_ : hudState_.speed);
                } else if (name == "dwidth" || name == "dheight" || name == "video-out-params/rotate") {
                    geometryChanged = true;
                } else if (name == "video-params/gamma") {
                    if (prop->format == MPV_FORMAT_STRING && prop->data) {
                        const char* g = *static_cast<const char**>(prop->data);
                        std::string gs = g ? g : "";
                        // Detect PQ (HDR10 / Dolby Vision), HLG, or Linear HDR (EXR/HDR)
                        hudState_.isHdr = (gs == "pq" || gs == "hlg" || gs == "dolbyvision" || gs == "linear");
                    }
                } else if (name == "hwdec-current") {
                    if (prop->format == MPV_FORMAT_STRING && prop->data) {
                        const char* cstr = *static_cast<const char**>(prop->data);
                        std::wstring w = Utf8ToWide(cstr);
                        if (w.empty() || w == L"no") {
                            hudState_.hwdecBadge = L"SW";
                        } else {
                            std::transform(w.begin(), w.end(), w.begin(), ::towupper);
                            hudState_.hwdecBadge = w;
                        }
                    } else {
                        hudState_.hwdecBadge = L"SW";
                    }
                }
                break;
            }
            default:
                break;
            }
        }
        finishRecycle();
        if (chaptersChanged) refreshChapters();
        if (geometryChanged) {
            refreshMediaGeometry();
            movingVideo_ = extensionMediaReady() && hasMovingVideo();
        }
        syncPlaybackServices();
        advanceAtEof();
    }

    void togglePlayPause() {
        if (!mpvCtx_ || !hudState_.hasFile || hudState_.isStaticImage) return;

        bool atEnd = eofReached_ ||
                     (hudState_.paused && hudState_.durationSec > 0.25 &&
                      hudState_.positionSec >= hudState_.durationSec - 0.15);
        if (atEnd) {
            eofReached_ = false;
            const char* seekCmd[] = { "seek", "0", "absolute", nullptr };
            mpv_.command_async(mpvCtx_, 0, seekCmd);
            int pauseFlag = 0;
            mpv_.set_property_async(mpvCtx_, 0, "pause", MPV_FORMAT_FLAG, &pauseFlag);
            hudState_.paused = false;
            return;
        }

        const char* cmd[] = { "cycle", "pause", nullptr };
        mpv_.command_async(mpvCtx_, 0, cmd);
    }

    // Adaptive seek step:
    // - Short clips (< 50s): steps by 10% of total duration (floor 0.35s, e.g. 5s->0.5s, 15s->1.5s, 30s->3.0s)
    // - Long videos (>= 50s): smoothly caps at 5.0s!
    double computeSmartSeekStepSec() const {
        if (hudState_.durationSec > 0.1 && std::isfinite(hudState_.durationSec) && hudState_.durationSec < 50.0) {
            return std::clamp(hudState_.durationSec * 0.10, 0.35, 5.0);
        }
        return 5.0;
    }

    void seekRelative(double seconds, bool exact = false) {
        if (!mpvCtx_ || !hudState_.hasFile || hudState_.isStaticImage) return;
        eofReached_ = false;
        // Force frame-exact seek on short videos (<90s) or fine steps (<4.5s) so sparse GOP keyframes never swallow the step!
        bool useExact = exact || (std::fabs(seconds) < 4.5) ||
                        (hudState_.durationSec > 0.1 && hudState_.durationSec < 90.0);
        char buf[32];
        snprintf(buf, sizeof(buf), "%.3f", seconds);
        const char* cmd[] = { "seek", buf, useExact ? "relative+exact" : "relative+keyframes", nullptr };
        mpv_.command_async(mpvCtx_, 0, cmd);
        wakeHud();
    }

    void seekSmartStep(double directionSign) {
        double step = computeSmartSeekStepSec() * (directionSign >= 0.0 ? 1.0 : -1.0);
        seekRelative(step, false);
    }

    void dispatchExactScrubSeek(double targetSec) {
        scrubSeekInFlight_ = true;
        lastScrubSendTick_ = GetTickCount64();
        char buf[48];
        snprintf(buf, sizeof(buf), "%.3f", targetSec);
        const char* cmd[] = { "seek", buf, "absolute+exact", nullptr };
        if (mpv_.command_async(mpvCtx_, SCRUB_SEEK_REPLY, cmd) < 0) {
            scrubSeekInFlight_ = false;
        }
    }

    void flushPendingScrubSeek() {
        if (!hasPendingScrubTarget_ || !mpvCtx_ || !hudState_.hasFile || hudState_.isStaticImage) return;
        double target = pendingScrubTargetSec_;
        hasPendingScrubTarget_ = false;
        dispatchExactScrubSeek(target);
    }

    void seekRatio(double ratio, bool finalCommit = false) {
        if (!mpvCtx_ || !hudState_.hasFile || hudState_.isStaticImage || hudState_.durationSec <= 0.01) return;

        // STRICT PAUSE PRESERVATION:
        // Only auto-resume if playback had naturally stopped at EOF (wasAtEof == true).
        bool wasAtEof = eofReached_;
        eofReached_ = false;

        double target = std::clamp(ratio, 0.0, 1.0) * hudState_.durationSec;
        hudState_.positionSec = target;

        ULONGLONG now = GetTickCount64();
        if (finalCommit || !scrubSeekInFlight_ || (now - lastScrubSendTick_ > 220)) {
            hasPendingScrubTarget_ = false;
            dispatchExactScrubSeek(target);
        } else {
            // Queue latest cursor target without flooding decoder queue; fires immediately when current frame finishes!
            pendingScrubTargetSec_ = target;
            hasPendingScrubTarget_ = true;
        }

        if (wasAtEof && ratio < 0.995) {
            int pauseFlag = 0;
            mpv_.set_property_async(mpvCtx_, 0, "pause", MPV_FORMAT_FLAG, &pauseFlag);
        }
        wakeHud();
    }

    void adjustVolume(double delta) {
        if (!mpvCtx_) return;
        double newVol = std::clamp(hudState_.volume + delta, 0.0, 150.0);
        hudState_.volume = newVol;
        mpv_.set_property_async(mpvCtx_, 0, "volume", MPV_FORMAT_DOUBLE, &newVol);
        wakeHud();
    }

    void toggleMute() {
        if (!mpvCtx_) return;
        const char* cmd[] = { "cycle", "mute", nullptr };
        mpv_.command_async(mpvCtx_, 0, cmd);
        wakeHud();
    }

    void setSpeed(double sp) {
        if (!mpvCtx_ || hudState_.isStaticImage) return;
        sp = std::clamp(std::round(sp * 100.0) / 100.0, 0.25, 4.0);
        if (isTempBoostActive()) {
            savedSpeedBeforeBoost_ = sp;
        } else {
            hudState_.speed = sp;
            mpv_.set_property_async(mpvCtx_, 0, "speed", MPV_FORMAT_DOUBLE, &sp);
        }
        speedPopup_.updateIfOpen(hud_.getSpeedButtonScreenRect(), sp);
        wakeHud();
    }

    void stepSpeed(double delta) {
        if (hudState_.isStaticImage) {
            stepImageZoom(delta > 0 ? 0.25 : -0.25);
            return;
        }
        double base = isTempBoostActive() ? savedSpeedBeforeBoost_ : hudState_.speed;
        setSpeed(base + delta);
    }

    void engageTempSpeedBoost(bool fromMouse) {
        if (!hudState_.hasFile || hudState_.isStaticImage || isTempBoostActive()) return;
        // Never unexpectedly unpause a paused video on mouse hold!
        if (fromMouse && hudState_.paused) return;

        if (fromMouse) mouseHoldBoostActive_ = true;
        else rightBoostActive_ = true;

        savedSpeedBeforeBoost_ = hudState_.speed;
        hudState_.tempSpeedBoost = true;

        double boostSp = (savedSpeedBeforeBoost_ >= 2.5) ? (savedSpeedBeforeBoost_ + 1.0) : 2.5;
        hudState_.speed = boostSp;
        mpv_.set_property_async(mpvCtx_, 0, "speed", MPV_FORMAT_DOUBLE, &boostSp);
        wakeHud();
    }

    void engageTempRewindBoost(bool fromMouse) {
        if (!hudState_.hasFile || hudState_.isStaticImage || isTempBoostActive()) return;
        if (fromMouse && hudState_.paused) return;

        if (fromMouse) mouseHoldRewindActive_ = true;
        else leftRewindKeyActive_ = true;

        savedSpeedBeforeBoost_ = hudState_.speed;
        rewindWasPaused_ = hudState_.paused;
        rewindAnchorWallTick_ = GetTickCount64();
        rewindAnchorMediaSec_ = (std::max)(0.0, hudState_.positionSec);
        rewindSeekInFlight_ = false;
        lastRewindDecodeMs_ = 30;

        hudState_.rewindSpeed = (savedSpeedBeforeBoost_ >= 2.5) ? (savedSpeedBeforeBoost_ + 1.0) : 2.5;
        hudState_.tempRewindBoost = true;
        eofReached_ = false;

        // Silence forward audio bursts while scrubbing backward smoothly
        int pauseFlag = 1;
        mpv_.set_property_async(mpvCtx_, 0, "pause", MPV_FORMAT_FLAG, &pauseFlag);

        SetTimer(hwndMain_, TIMER_REWIND_TICK, 45, nullptr);
        onRewindTick();
        wakeHud();
    }

    void onRewindTick() {
        if (!isTempRewindActive() || !mpvCtx_ || !hudState_.hasFile) {
            KillTimer(hwndMain_, TIMER_REWIND_TICK);
            return;
        }
        ULONGLONG now = GetTickCount64();
        double elapsedSec = (now - rewindAnchorWallTick_) / 1000.0;
        double targetSec = (std::max)(0.0, rewindAnchorMediaSec_ - elapsedSec * hudState_.rewindSpeed);
        hudState_.positionSec = targetSec;

        if (!rewindSeekInFlight_ || (now - rewindLastSeekSendTick_ > 240)) {
            rewindSeekInFlight_ = true;
            rewindLastSeekSendTick_ = now;
            // Adaptive exact-vs-keyframe step: frame-accurate on fast streams, keyframe-fast on heavy long-GOP 4K/8K!
            bool heavyStream = (lastRewindDecodeMs_ > 125);
            char buf[48];
            snprintf(buf, sizeof(buf), "%.3f", targetSec);
            const char* cmd[] = { "seek", buf, heavyStream ? "absolute+keyframes" : "absolute+exact", nullptr };
            mpv_.command_async(mpvCtx_, REWIND_SEEK_REPLY, cmd);
        }
    }

    void cancelAllTempSpeedBoosts() {
        KillTimer(hwndMain_, TIMER_RIGHT_HOLD);
        KillTimer(hwndMain_, TIMER_LEFT_HOLD);
        KillTimer(hwndMain_, TIMER_MOUSE_HOLD);
        KillTimer(hwndMain_, TIMER_REWIND_TICK);
        rightKeyPending_ = false;
        leftKeyPending_ = false;
        rewindSeekInFlight_ = false;

        if (leftRewindKeyActive_ || mouseHoldRewindActive_) {
            leftRewindKeyActive_ = false;
            mouseHoldRewindActive_ = false;
            hudState_.tempRewindBoost = false;
            if (mpvCtx_ && hudState_.hasFile && !rewindWasPaused_) {
                int pauseFlag = 0;
                mpv_.set_property_async(mpvCtx_, 0, "pause", MPV_FORMAT_FLAG, &pauseFlag);
            }
        }
        if (rightBoostActive_ || mouseHoldBoostActive_) {
            rightBoostActive_ = false;
            mouseHoldBoostActive_ = false;
            hudState_.tempSpeedBoost = false;
            hudState_.speed = savedSpeedBeforeBoost_;
            if (mpvCtx_) {
                mpv_.set_property_async(mpvCtx_, 0, "speed", MPV_FORMAT_DOUBLE, &savedSpeedBeforeBoost_);
            }
        }
    }

    void startLeftArrowHoldCheck() {
        if (!hudState_.hasFile || hudState_.isStaticImage || leftKeyPending_ || isTempBoostActive()) return;
        leftKeyPending_ = true;
        SetTimer(hwndMain_, TIMER_LEFT_HOLD, 210, nullptr);
    }

    void activateLeftArrowRewind() {
        KillTimer(hwndMain_, TIMER_LEFT_HOLD);
        if (!leftKeyPending_ || !hudState_.hasFile || hudState_.isStaticImage) return;
        if ((GetAsyncKeyState(VK_LEFT) & 0x8000) == 0) {
            leftKeyPending_ = false;
            return;
        }
        leftKeyPending_ = false;
        engageTempRewindBoost(false);
    }

    void releaseLeftArrow() {
        KillTimer(hwndMain_, TIMER_LEFT_HOLD);
        if (leftKeyPending_) {
            leftKeyPending_ = false;
            seekSmartStep(-1.0);
        } else if (leftRewindKeyActive_) {
            cancelAllTempSpeedBoosts();
        }
    }

    void startRightArrowHoldCheck() {
        if (!hudState_.hasFile || hudState_.isStaticImage || rightKeyPending_ || isTempBoostActive()) return;
        rightKeyPending_ = true;
        SetTimer(hwndMain_, TIMER_RIGHT_HOLD, 210, nullptr);
    }

    void activateRightArrowBoost() {
        KillTimer(hwndMain_, TIMER_RIGHT_HOLD);
        if (!rightKeyPending_ || !hudState_.hasFile || hudState_.isStaticImage) return;
        if ((GetAsyncKeyState(VK_RIGHT) & 0x8000) == 0) {
            rightKeyPending_ = false;
            return;
        }
        rightKeyPending_ = false;
        engageTempSpeedBoost(false);
    }

    void releaseRightArrow() {
        KillTimer(hwndMain_, TIMER_RIGHT_HOLD);
        if (rightKeyPending_) {
            rightKeyPending_ = false;
            seekSmartStep(1.0);
        } else if (rightBoostActive_) {
            cancelAllTempSpeedBoosts();
        }
    }

    void fitPinnedReference() {
        if (source_!=Source::Clipboard || !isTopmost_ || isFullscreen_ || vidW_<=0 || vidH_<=0) return;
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(MonitorFromWindow(hwndMain_,MONITOR_DEFAULTTONEAREST),&mi)) return;
        RECT old{};
        if (!GetWindowRect(hwndMain_,&old)) return;
        if (!referencePlacement_) referencePlacement_=old;
        auto r=mi.rcWork;
        double scale=(std::min)({1.0,(r.right-r.left)*0.32/vidW_,(r.bottom-r.top)*0.42/vidH_});
        int w=(std::max)(1,static_cast<int>(vidW_*scale));
        int h=(std::max)(1,static_cast<int>(vidH_*scale));
        int gap=MulDiv(12,GetDpiForWindow(hwndMain_),96);
        SetWindowPos(hwndMain_,nullptr,r.right-w-gap,r.top+gap,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    }

    void toggleTopmost() {
        isTopmost_ = !isTopmost_;
        hudState_.topmost = isTopmost_;
        if (isTopmost_) fitPinnedReference();
        else if (referencePlacement_) {
            RECT r=*referencePlacement_;
            referencePlacement_.reset();
            SetWindowPos(hwndMain_,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        }
        SetWindowPos(hwndMain_, isTopmost_ ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        wakeHud();
    }

    void restoreFromMaximizedInstant() {
        BOOL disableAnim = TRUE;
        DwmSetWindowAttribute(hwndMain_, 3 /*DWMWA_TRANSITIONS_FORCEDISABLED*/, &disableAnim, sizeof(disableAnim));
        ShowWindow(hwndMain_, SW_RESTORE);
        DWORD corner = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwndMain_, 33, &corner, sizeof(corner));
        hudState_.fullscreen = false;
        disableAnim = FALSE;
        DwmSetWindowAttribute(hwndMain_, 3 /*DWMWA_TRANSITIONS_FORCEDISABLED*/, &disableAnim, sizeof(disableAnim));
        syncOverlaysPosition();
    }

    void toggleFullscreen() {
        // If window was dragged to top edge (Windows Aero-Snap Maximized), toggling exits cleanly back to normal floating window!
        if (!isFullscreen_ && IsZoomed(hwndMain_)) {
            restoreFromMaximizedInstant();
            return;
        }

        BOOL disableAnim = TRUE;
        DwmSetWindowAttribute(hwndMain_, 3 /*DWMWA_TRANSITIONS_FORCEDISABLED*/, &disableAnim, sizeof(disableAnim));

        isFullscreen_ = !isFullscreen_;
        hudState_.fullscreen = isFullscreen_;

        if (isFullscreen_) {
            GetWindowPlacement(hwndMain_, &savedPlacement_);
            savedPlacement_.showCmd = SW_SHOWNORMAL; // Never trap restore state in SW_SHOWMAXIMIZED!
            HMONITOR hMon = MonitorFromWindow(hwndMain_, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi = { sizeof(mi) };
            GetMonitorInfoW(hMon, &mi);

            DWORD corner = 1;
            DwmSetWindowAttribute(hwndMain_, 33, &corner, sizeof(corner));

            SetWindowLongPtrW(hwndMain_, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN);
            SetWindowPos(hwndMain_, isTopmost_ ? HWND_TOPMOST : HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        } else {
            DWORD corner = 2;
            DwmSetWindowAttribute(hwndMain_, 33, &corner, sizeof(corner));

            DWORD style = WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN;
            SetWindowLongPtrW(hwndMain_, GWL_STYLE, style);
            SetWindowPlacement(hwndMain_, &savedPlacement_);
            SetWindowPos(hwndMain_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        }

        disableAnim = FALSE;
        DwmSetWindowAttribute(hwndMain_, 3 /*DWMWA_TRANSITIONS_FORCEDISABLED*/, &disableAnim, sizeof(disableAnim));
        syncOverlaysPosition();
    }

    void syncOverlaysPosition() {
        if (pass_) return;
        syncPopupFlags();
        hud_.syncPositionAndRender(hudState_);
        ambientGlow_.syncAndRender(hudState_, hud_.currentAlpha);
        speedPopup_.updateIfOpen(hud_.getSpeedButtonScreenRect(),
                                 isTempBoostActive() ? savedSpeedBeforeBoost_ : hudState_.speed);
        playlistDrawer_.syncPositionIfOpen(hud_.getHudScreenRect());
    }

    void openFilePicker(bool comparison=false) {
        wchar_t fileBuf[MAX_PATH] = {};
        OPENFILENAMEW ofn = { sizeof(ofn) };
        ofn.hwndOwner = hwndMain_;
        ofn.lpstrFilter =
            L"所有支持媒体与图片\0"
            L"*.mp4;*.mkv;*.mov;*.avi;*.webm;*.ts;*.m2ts;*.mxf;*.flv;*.wmv;*.m4v;*.mp3;*.flac;*.wav;*.ape;"
            L"*.jpg;*.jpeg;*.png;*.webp;*.avif;*.jxl;*.heic;*.gif;*.apng;*.bmp;*.tif;*.tiff;*.exr;*.hdr\0"
            L"图片文件 (*.jpg;*.png;*.webp;*.avif;*.jxl;*.heic;*.gif;*.bmp;*.exr)\0"
            L"*.jpg;*.jpeg;*.png;*.webp;*.avif;*.jxl;*.heic;*.heif;*.gif;*.apng;*.bmp;*.tif;*.tiff;*.tga;*.exr;*.hdr\0"
            L"所有文件 (*.*)\0*.*\0";
        ofn.lpstrFile = fileBuf;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&ofn)) {
            if (comparison) launchComparison(fileBuf); else openMediaFile(fileBuf);
        }
    }

    void registerAsDefaultPlayer() {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring exe = exePath;
        std::wstring cmdVal = L"\"" + exe + L"\" \"%1\"";
        std::wstring iconVal = L"\"" + exe + L"\",0";

        auto setRegStr = [](HKEY root, const wchar_t* subkey, const wchar_t* name, const std::wstring& val) {
            HKEY hk = nullptr;
            if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
                RegSetValueExW(hk, name, 0, REG_SZ,
                               reinterpret_cast<const BYTE*>(val.c_str()),
                               static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
                RegCloseKey(hk);
            }
        };

        setRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\ZeroPlayer.Media", nullptr, L"ZeroPlayer Media & Image");
        setRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\ZeroPlayer.Media\\DefaultIcon", nullptr, iconVal);
        setRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\ZeroPlayer.Media\\shell\\open\\command", nullptr, cmdVal);
        setRegStr(HKEY_CURRENT_USER, L"Software\\ZeroPlayer\\Capabilities", L"ApplicationName", L"ZeroPlayer");
        setRegStr(HKEY_CURRENT_USER, L"Software\\ZeroPlayer\\Capabilities", L"ApplicationDescription",
                  L"Zero-Flash Warm-Resident Native HDR Media & Image Viewer");

        for (auto* ext : GetAllRegisteredExtensions()) {
            setRegStr(HKEY_CURRENT_USER, L"Software\\ZeroPlayer\\Capabilities\\FileAssociations", ext, L"ZeroPlayer.Media");
            std::wstring owKey = std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids";
            setRegStr(HKEY_CURRENT_USER, owKey.c_str(), L"ZeroPlayer.Media", L"");
        }
        setRegStr(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"ZeroPlayer", L"Software\\ZeroPlayer\\Capabilities");
        SHChangeNotify(0x08000000, 0, nullptr, nullptr);
        ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=ZeroPlayer", nullptr, nullptr, SW_SHOWNORMAL);
    }

    void wakeHud() {
        lastMouseActiveTick_ = GetTickCount64();
        hud_.targetAlpha = 1.0f;
        showCursorIfNeeded();
    }

    void showCursorIfNeeded() {
        if (cursorHidden_) {
            ShowCursor(TRUE);
            cursorHidden_ = false;
        }
    }

    void hideCursorIfNeeded() {
        if (!cursorHidden_) {
            ShowCursor(FALSE);
            cursorHidden_ = true;
        }
    }

    void onHudTick() {
        if (pass_) return;
        if (!windowRevealed_ || inStandby_ || quitting_) return;

        syncPopupFlags();
        if (editorOpen_ || hudState_.clipActive) syncClipHud();

        POINT pt{};
        GetCursorPos(&pt);
        RECT rcMain{};
        GetWindowRect(hwndMain_, &rcMain);
        int mainH = (std::max)(1L, rcMain.bottom - rcMain.top);
        bool insideWindow = PtInRect(&rcMain, pt) != FALSE;

        float dpiScale = GetDpiForWindow(hwndMain_) / 96.0f;
        bool inBottomZone = insideWindow && (pt.y >= rcMain.bottom - static_cast<int>(135 * dpiScale));

        if (pt.x != lastCursorPt_.x || pt.y != lastCursorPt_.y) {
            lastCursorPt_ = pt;
            if (insideWindow) {
                if (hud_.targetAlpha > 0.5f || inBottomZone) {
                    wakeHud();
                    idleAnchorPt_ = pt;
                } else {
                    int dx = pt.x - idleAnchorPt_.x;
                    int dy = pt.y - idleAnchorPt_.y;
                    int thresh = static_cast<int>(18 * dpiScale);
                    if (dx * dx + dy * dy >= thresh * thresh) {
                        wakeHud();
                        idleAnchorPt_ = pt;
                    }
                }
            }
        }

        bool overHud = false;
        if (hud_.hwnd && IsWindowVisible(hud_.hwnd) && hud_.currentAlpha > 0.06f) {
            RECT rcHud{};
            GetWindowRect(hud_.hwnd, &rcHud);
            overHud = PtInRect(&rcHud, pt) != FALSE;
        }

        bool anyPopupOpen = hudState_.speedPopupOpen || hudState_.playlistOpen;
        ULONGLONG elapsed = GetTickCount64() - lastMouseActiveTick_;

        ULONGLONG hideThresholdMs = 1250;
        if (!insideWindow) {
            hideThresholdMs = 160;
        } else if (pt.y < rcMain.top + static_cast<int>(mainH * 0.62f)) {
            hideThresholdMs = 520;
        }

        if ((hudState_.clipActive && hudState_.paused) || !hudState_.hasFile || eofReached_ || isTempBoostActive() || anyPopupOpen || hud_.draggingSeek || overHud) {
            hud_.targetAlpha = 1.0f;
            showCursorIfNeeded();
        } else if (elapsed > hideThresholdMs) {
            if (hud_.targetAlpha > 0.0f) {
                hud_.targetAlpha = 0.0f;
                idleAnchorPt_ = pt;
            }
            if (insideWindow && GetForegroundWindow() == hwndMain_ && !hudState_.paused && !hudState_.isStaticImage) {
                hideCursorIfNeeded();
            } else {
                showCursorIfNeeded();
            }
        }

        hud_.syncPositionAndRender(hudState_, true);
        ambientGlow_.syncAndRender(hudState_, hud_.currentAlpha);
        edgeNav_.syncAndRender(getImageEdgeNavZone(pt));
        if (extensionMediaReady() && !hudState_.isStaticImage && hudState_.durationSec > 0 &&
            std::isfinite(hudState_.durationSec) && overHud && hud_.hoverButton==6 && !hud_.draggingSeek) {
            RECT bar=hud_.getHudScreenRect();
            preview_.update(hwndMain_,mpv_,currentUtf8_,hudState_.durationSec*hud_.hoverSeekRatio,
                            {pt.x,bar.top},thumbnails_ && movingVideo_ && source_==Source::File,
                            review::chapterTitle(hudState_.chapters.get(),hudState_.durationSec*hud_.hoverSeekRatio));
        } else preview_.idle();
        speedPopup_.updateIfOpen(hud_.getSpeedButtonScreenRect(),
                                 isTempBoostActive() ? savedSpeedBeforeBoost_ : hudState_.speed);
        playlistDrawer_.syncPositionIfOpen(hud_.getHudScreenRect());
    }

    void showContextMenu(POINT screenPt) {
        showCursorIfNeeded();
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, CMD_OPEN_FILE, L"打开媒体或图片...\tCtrl+O");
        AppendMenuW(menu,MF_STRING,CMD_COMPARE,L"在新窗口打开…\tCtrl+Shift+O");
        AppendMenuW(menu,MF_STRING,CMD_PASS,L"70% 置顶并穿透鼠标（同键恢复）\tCtrl+Alt+P");
        const auto menuRequest=loadRequest_;
        const auto tracks=subtitleTracks();
        if (hudState_.hasFile) {
            if (hudState_.isStaticImage) {
                AppendMenuW(menu,MF_STRING,CMD_BACKDROP,L"切换透明贴图底色\tB");
                AppendMenuW(menu, MF_STRING, CMD_RESET_ZOOM, L"重置图片缩放 (100%)\tZ / 中键");
                AppendMenuW(menu, MF_STRING | (playlistDrawer_.isOpen() ? MF_CHECKED : 0), CMD_TOGGLE_PLAYLIST, L"缩略图图集\tP");
                if (playlist_.size() > 1) {
                    AppendMenuW(menu, MF_STRING, CMD_PREV_FILE, L"上一张图片\t← / 侧键后退");
                    AppendMenuW(menu, MF_STRING, CMD_NEXT_FILE, L"下一张图片\t→ / 侧键前进");
                }
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, CMD_FIT_WINDOW_TO_MEDIA, L"窗口贴合当前图片比例\tR");
                AppendMenuW(menu, MF_STRING | (isFullscreen_ ? MF_CHECKED : 0), CMD_TOGGLE_FULLSCREEN, L"全屏看图\tF / 双击");
                AppendMenuW(menu, MF_STRING | (isTopmost_ ? MF_CHECKED : 0), CMD_TOGGLE_TOPMOST, L"窗口置顶\tT");
            } else {
                const wchar_t* playLabel = eofReached_ ? L"重新播放\tSpace" : (hudState_.paused ? L"继续播放\tSpace" : L"暂停\tSpace");
                AppendMenuW(menu, MF_STRING, CMD_TOGGLE_PLAY, playLabel);
                if (canClipCurrentFile()) {
                    AppendMenuW(menu, MF_STRING | (editorOpen_ ? MF_CHECKED : 0), CMD_CLIP_EDITOR, L"裁剪模式");
                    if (editorOpen_) {
                        UINT flags = MF_STRING | (clipInputEnabled() && !clipWorker_.joinable() ? 0 : MF_GRAYED);
                        AppendMenuW(menu, flags, CMD_CLIP_SAVE, L"导出片段");
                        AppendMenuW(menu, flags, CMD_CLIP_AS, L"另存为…");
                        AppendMenuW(menu, MF_STRING | (clipWorker_.joinable() ? MF_GRAYED : 0), CMD_CLIP_RESET, L"恢复跟随原片");
                    }
                }
                AppendMenuW(menu, MF_STRING | (playlistDrawer_.isOpen() ? MF_CHECKED : 0), CMD_TOGGLE_PLAYLIST, L"缩略图选集\tP");
                if (playlist_.size() > 1) {
                    AppendMenuW(menu, MF_STRING, CMD_PREV_FILE, L"上一集\tPageUp / 侧键后退");
                    AppendMenuW(menu, MF_STRING, CMD_NEXT_FILE, L"下一集\tPageDown / 侧键前进");
                }
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, CMD_FIT_WINDOW_TO_MEDIA, L"窗口贴合当前画面比例\tR");
                AppendMenuW(menu, MF_STRING | (isFullscreen_ ? MF_CHECKED : 0), CMD_TOGGLE_FULLSCREEN, L"全屏沉浸\tF / 双击");
                AppendMenuW(menu, MF_STRING | (isTopmost_ ? MF_CHECKED : 0), CMD_TOGGLE_TOPMOST, L"窗口置顶\tT");

                HMENU speedMenu = CreatePopupMenu();
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_050, L"0.5x");
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_075, L"0.75x");
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_100, L"1.0x (正常)");
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_125, L"1.25x");
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_150, L"1.5x");
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_200, L"2.0x");
                AppendMenuW(speedMenu, MF_STRING, CMD_SPEED_300, L"3.0x");
                AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(speedMenu), L"倍速播放 (播放中长按画面=临时2.5x)");

                if (!tracks.empty()) { subtitleMenu(menu,tracks,false); subtitleMenu(menu,tracks,true); }
                if (hudState_.chapters && !hudState_.chapters->empty())
                    AppendMenuW(menu,MF_STRING,CMD_NEXT_CHAPTER,L"下一章\tCtrl+→");
                if (movingVideo_) {
                    AppendMenuW(menu,MF_STRING|(vsr_?MF_CHECKED:0),CMD_VSR,L"请求 NVIDIA RTX 视频超分（2×）");
                    AppendMenuW(menu,MF_STRING|(smooth_?MF_CHECKED:0),CMD_SYNC,L"匹配屏幕刷新率");
                }
                AppendMenuW(menu, MF_STRING, CMD_CYCLE_SUB, L"切换字幕轨道\tS");
                AppendMenuW(menu, MF_STRING, CMD_CYCLE_AUDIO, L"切换音轨\tA");
            }
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        if (hudState_.hasFile && hudState_.lastOpenMs > 0.05) {
            wchar_t statBuf[96];
            swprintf_s(statBuf, L"引擎状态: %s%s · 首帧 %.0fms",
                       hudState_.isStaticImage ? L"GPU 纹理直出" : hudState_.hwdecBadge.c_str(),
                       hudState_.isHdr ? L" · HDR" : L"",
                       hudState_.lastOpenMs);
            AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, statBuf);
        }
        if (hudState_.hasFile) {
            if (source_==Source::File) AppendMenuW(menu, MF_STRING, CMD_REVEAL_FILE, L"在资源管理器中定位");
            if (vidW_ > 0) AppendMenuW(menu, MF_STRING, CMD_ROTATE, L"顺时针旋转 90°\tCtrl+R");
            if (!hudState_.isStaticImage) {
                HMENU modes = CreatePopupMenu();
                AppendMenuW(modes, MF_STRING, CMD_LOOP_STOP, L"播完停住");
                AppendMenuW(modes, MF_STRING, CMD_LOOP_ONE, L"单片循环");
                AppendMenuW(modes, MF_STRING, CMD_LOOP_NEXT, L"播完进入下一集");
                CheckMenuRadioItem(modes, CMD_LOOP_STOP, CMD_LOOP_NEXT, repeatsFile() ? CMD_LOOP_ONE : loopMode_, MF_BYCOMMAND);
                AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(modes), L"播放顺序");
                AppendMenuW(menu, MF_STRING | (night_ ? MF_CHECKED : 0), CMD_NIGHT, L"夜间音量均衡");
                AppendMenuW(menu, MF_STRING | (thumbnails_ ? MF_CHECKED : 0), CMD_THUMB_PREVIEW, L"悬停显示关键帧缩略图");
            }
        }
        AppendMenuW(menu, MF_STRING | (desktop::startsAtLogin()?MF_CHECKED:0), CMD_STARTUP, L"登录 Windows 时静默预热");
        AppendMenuW(menu,MF_STRING|(frameKeys_?MF_CHECKED:0),CMD_FRAME_KEYS,L"启用逐帧和复制画面快捷键");
        if (!comparison_) AppendMenuW(menu, MF_STRING | (extensionApi_ ? MF_CHECKED : 0), CMD_TOGGLE_EXTENSION_API, L"启用本机扩展接口");
        AppendMenuW(menu, MF_STRING, CMD_SET_DEFAULT_PLAYER, L"设为默认视频/看图软件...");
        AppendMenuW(menu, MF_STRING, CMD_CLOSE_STANDBY, comparison_?L"关闭对比窗口":L"关闭窗口（后台热驻留）\tEsc");
        AppendMenuW(menu, MF_STRING, CMD_QUIT_COMPLETELY, L"彻底退出 ZeroPlayer\tShift+Esc");

        SetForegroundWindow(hwndMain_);
        UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwndMain_, nullptr);
        DestroyMenu(menu);
        if (menuRequest!=loadRequest_) return;
        if (cmd>=SUB_FIRST && cmd<SUB_SECOND+1000 && extensionMediaReady()) {
            bool secondary=cmd>=SUB_SECOND;
            UINT index=cmd-(secondary?SUB_SECOND:SUB_FIRST);
            if (index>tracks.size()) return;
            auto value=index?std::to_string(tracks[index-1].first):"no";
            if (index && value==propertyText(secondary?"sid":"secondary-sid")) {
                notice(L"该字幕已在另一行显示，请先切换另一行的轨道。"); return;
            }
            if (mpv_.set_property_string(mpvCtx_,secondary?"secondary-sid":"sid",value.c_str())<0)
                notice(L"该字幕轨暂不可用。");
            return;
        }
        execMenuCmd(cmd);
    }

    void execMenuCmd(UINT cmd) {
        switch (cmd) {
        case CMD_CLIP_SAVE: exportSelection(false); break;
        case CMD_CLIP_AS: exportSelection(true); break;
        case CMD_CLIP_RESET:
            if (editorOpen_ && !clipWorker_.joinable()) clipMessage(clip_output::save({}) ? L"导出位置和名称已恢复跟随原片" : L"保存设置失败");
            break;
        case CMD_CLIP_EDITOR: openClipEditor(); break;
        case CMD_FRAME_KEYS: frameKeys_=!frameKeys_; break;
        case CMD_VSR: toggleVsr(); break;
        case CMD_SYNC: toggleSync(); break;
        case CMD_COMPARE: openFilePicker(true); break;
        case CMD_PASS: setPassThrough(!pass_); break;
        case CMD_NEXT_CHAPTER: jumpChapter(true); break;
        case CMD_BACKDROP: applyBackdrop((backdrop_+1)%3,true); break;
        case CMD_OPEN_FILE: openFilePicker(); break;
        case CMD_TOGGLE_PLAY: togglePlayPause(); break;
        case CMD_TOGGLE_PLAYLIST: togglePlaylistDrawer(); break;
        case CMD_PREV_FILE: switchPlaylistOffset(-1); break;
        case CMD_NEXT_FILE: switchPlaylistOffset(1); break;
        case CMD_RESET_ZOOM: resetImageZoom(true); break;
        case CMD_FIT_WINDOW_TO_MEDIA: fitWindowToCurrentMedia(); break;
        case CMD_TOGGLE_FULLSCREEN: toggleFullscreen(); break;
        case CMD_TOGGLE_TOPMOST: toggleTopmost(); break;
        case CMD_SPEED_050: setSpeed(0.5); break;
        case CMD_SPEED_075: setSpeed(0.75); break;
        case CMD_SPEED_100: setSpeed(1.0); break;
        case CMD_SPEED_125: setSpeed(1.25); break;
        case CMD_SPEED_150: setSpeed(1.5); break;
        case CMD_SPEED_200: setSpeed(2.0); break;
        case CMD_SPEED_300: setSpeed(3.0); break;
        case CMD_CYCLE_SUB:
            if (mpvCtx_) { const char* c[] = {"cycle", "sub", nullptr}; mpv_.command_async(mpvCtx_, 0, c); }
            break;
        case CMD_CYCLE_AUDIO:
            if (mpvCtx_) { const char* c[] = {"cycle", "audio", nullptr}; mpv_.command_async(mpvCtx_, 0, c); }
            break;
        case CMD_TOGGLE_EXTENSION_API: toggleExtensionApi(); break;
        case CMD_ROTATE: rotateMedia(); break;
        case CMD_REVEAL_FILE:
            if (FAILED(desktop::selectInExplorer(currentFilePath_))) MessageBeep(MB_ICONWARNING);
            break;
        case CMD_STARTUP:
            if (!desktop::toggleStartup()) MessageBoxW(hwndMain_,L"更改当前用户启动项失败。",L"ZeroPlayer",MB_ICONWARNING);
            break;
        case CMD_NIGHT: toggleNight(); break;
        case CMD_THUMB_PREVIEW: thumbnails_=!thumbnails_; preview_.reset(); break;
        case CMD_LOOP_STOP: case CMD_LOOP_ONE: case CMD_LOOP_NEXT:
            defaultAnimationLoop_ = false;
            loopMode_ = cmd;
            mpv_.set_property_string(mpvCtx_, "loop-file", repeatsFile() ? "inf" : "no");
            if (cmd == CMD_LOOP_ONE && eofReached_) togglePlayPause();
            if (cmd == CMD_LOOP_NEXT) { autoAdvanced_ = false; advanceAtEof(); }
            break;
        case CMD_SET_DEFAULT_PLAYER: registerAsDefaultPlayer(); break;
        case CMD_CLOSE_STANDBY: enterWarmStandby(); break;
        case CMD_QUIT_COMPLETELY: requestFullQuit(); break;
        }
    }

    void addTrayIcon() {
        nid_.cbSize = sizeof(nid_);
        nid_.hWnd = hwndMain_;
        nid_.uID = TRAY_ICON_ID;
        nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid_.uCallbackMessage = WM_TRAY_CALLBACK;
        nid_.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(101));
        if (!nid_.hIcon) nid_.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcscpy_s(nid_.szTip, L"ZeroPlayer · 热驻留引擎就绪");
        trayAdded_ = (Shell_NotifyIconW(NIM_ADD, &nid_) == TRUE);
    }

    void removeTrayIcon() {
        if (trayAdded_) {
            Shell_NotifyIconW(NIM_DELETE, &nid_);
            trayAdded_ = false;
        }
    }

    void finalCleanup() {
        if (clipWorker_.joinable()) clipWorker_.join();
        leaveClipSession();
        clearIntegration();
        preview_.shutdown();
        extensions::Endpoint::disable(extensionApi_);
        ++scan_->scanGen_;
        showCursorIfNeeded();
        removeTrayIcon();
        speedPopup_.shutdown();
        playlistDrawer_.shutdown();
        hud_.shutdown();
        ambientGlow_.shutdown();
        edgeNav_.shutdown();
        if (mpvCtx_) {
            mpv_.set_wakeup_callback(mpvCtx_,nullptr,nullptr);
            mpv_.terminate_destroy(mpvCtx_);
            mpvCtx_ = nullptr;
        }
        mpv_.unload();
    }

    static void OnHudActionStatic(HudAction act, double val, void* user) {
        auto* self = static_cast<ZeroPlayerApp*>(user);
        if (!self) return;
        switch (act) {
        case HudAction::SaveClip: self->exportSelection(false); break;
        case HudAction::ClipOptions: self->clipOptions(); break;
        case HudAction::ClipLeft: case HudAction::ClipRight:
            if (!self->clipInputEnabled() || self->hudState_.clipMediaId != self->loadRequest_) break;
            self->seekSeconds(std::to_wstring(self->loadRequest_), val * self->hudState_.durationSec);
            self->changeClipPoint(act == HudAction::ClipLeft ? 'Q' : 'W', val * self->hudState_.durationSec);
            break;
        case HudAction::OpenClipEditor: self->openClipEditor(); break;
        case HudAction::TogglePlay: self->togglePlayPause(); break;
        case HudAction::PrevFile: self->switchPlaylistOffset(-1); break;
        case HudAction::NextFile: self->switchPlaylistOffset(1); break;
        case HudAction::SeekRatio: self->seekRatio(val, false); break;
        case HudAction::CommitSeekRatio: self->seekRatio(val, true); break;
        case HudAction::StepSeek: self->seekSmartStep(val); break;
        case HudAction::ToggleMute: self->toggleMute(); break;
        case HudAction::StepVolume: self->adjustVolume(val); break;
        case HudAction::ToggleTopmost: self->toggleTopmost(); break;
        case HudAction::MinimizeWindow:
            self->hideAllPopups(true);
            ShowWindow(self->hwndMain_, SW_MINIMIZE);
            break;
        case HudAction::ToggleFullscreen: self->toggleFullscreen(); break;
        case HudAction::OpenFileDialog: self->openFilePicker(); break;
        case HudAction::CloseToStandby: self->enterWarmStandby(); break;
        case HudAction::ToggleSpeedPopup: self->toggleSpeedPopup(); break;
        case HudAction::StepSpeed: self->stepSpeed(val); break;
        case HudAction::ResetSpeed: self->setSpeed(1.0); break;
        case HudAction::ResetImageZoom: self->resetImageZoom(true); break;
        case HudAction::TogglePlaylistDrawer: self->togglePlaylistDrawer(); break;
        default: break;
        }
    }

    static LRESULT CALLBACK VideoChildWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_ERASEBKGND) return 1;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<ZeroPlayerApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<ZeroPlayerApp*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return TRUE;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_NCCALCSIZE: {
            if (wParam == TRUE) {
                if (IsZoomed(hwnd) && !self->isFullscreen_) {
                    auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi = { sizeof(mi) };
                    GetMonitorInfoW(hMon, &mi);
                    p->rgrc[0] = mi.rcWork;
                }
                return 0;
            }
            break;
        }

        case WM_NCHITTEST: {
            if (self->isFullscreen_ || IsZoomed(hwnd)) return HTCLIENT;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT rc{};
            GetWindowRect(hwnd, &rc);
            int border = static_cast<int>(8 * (GetDpiForWindow(hwnd) / 96.0f));

            bool left   = pt.x < rc.left + border;
            bool right  = pt.x >= rc.right - border;
            bool top    = pt.y < rc.top + border;
            bool bottom = pt.y >= rc.bottom - border;

            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            return HTCLIENT;
        }

        case WM_SIZE: {
            int w = LOWORD(lParam);
            int h = HIWORD(lParam);
            if (!self->isFullscreen_) {
                bool zoomed = (wParam == SIZE_MAXIMIZED) || IsZoomed(hwnd);
                self->hudState_.fullscreen = zoomed;
                if (wParam == SIZE_MAXIMIZED || wParam == SIZE_RESTORED) {
                    self->rememberWindowMode(zoomed);
                }
                DWORD corner = zoomed ? 1 : 2;
                DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
            }
            if (self->hwndVideo_ && w > 0 && h > 0) {
                SetWindowPos(self->hwndVideo_, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            if (self->windowRevealed_) {
                self->syncOverlaysPosition();
            }
            return 0;
        }

        case WM_MOVE:
            if (self->windowRevealed_) {
                self->syncOverlaysPosition();
            }
            return 0;

        case WM_KILLFOCUS:
            self->cancelAllTempSpeedBoosts();
            return 0;

        case WM_MBUTTONDOWN:
            if (self->clipInputEnabled()) { self->changeClipPoint('E',self->hudState_.positionSec); return 0; }
            if (self->hudState_.isStaticImage || self->imageZoomLog2_!=0) {
                self->resetImageZoom(true);
                return 0;
            }
            break;

        case WM_LBUTTONDOWN: {
            if (self->speedPopup_.isOpen() || self->playlistDrawer_.isOpen()) {
                self->hideAllPopups(false);
                self->dismissedPopupOnDown_ = true;
            } else {
                self->dismissedPopupOnDown_ = false;
            }
            GetCursorPos(&self->dragStartPt_);
            self->lastPanPt_ = self->dragStartPt_;
            self->mouseDownOnLeftHalf_ = self->isPointOnLeftHalf(self->dragStartPt_);
            self->isLeftDown_ = true;
            self->didDragWindow_ = false;
            self->isPanningImage_ = false;
            SetCapture(hwnd);

            // Start 220ms mouse-hold check ONLY when actively playing a video:
            // Left 50% -> smooth «2.5x Rewind; Right 50% -> smooth »2.5x Fast-Forward!
            if (self->hudState_.hasFile && !self->hudState_.isStaticImage &&
                !self->hudState_.paused && !(wParam & MK_CONTROL) && !self->dismissedPopupOnDown_) {
                SetTimer(hwnd, TIMER_MOUSE_HOLD, 220, nullptr);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (self->isLeftDown_ && !self->mouseHoldBoostActive_ && !self->mouseHoldRewindActive_) {
                POINT cur{};
                GetCursorPos(&cur);

                // In Static Image Mode while zoomed in (>100%), dragging pans the high-res image smoothly!
                if ((self->hudState_.isStaticImage || (self->movingVideo_ && (wParam & MK_CONTROL))) && self->imageZoomLog2_ > 0.02) {
                    int dx = cur.x - self->lastPanPt_.x;
                    int dy = cur.y - self->lastPanPt_.y;
                    if (self->isPanningImage_ || std::abs(cur.x - self->dragStartPt_.x) > 4 ||
                        std::abs(cur.y - self->dragStartPt_.y) > 4) {
                        self->isPanningImage_ = true;
                        self->didDragWindow_ = true;
                        self->panZoomedImageByPixels(dx, dy);
                        self->lastPanPt_ = cur;
                    }
                    return 0;
                }

                if (!self->isFullscreen_) {
                    if (std::abs(cur.x - self->dragStartPt_.x) > 6 ||
                        std::abs(cur.y - self->dragStartPt_.y) > 6) {
                        KillTimer(hwnd, TIMER_MOUSE_HOLD);
                        self->isLeftDown_ = false;
                        self->didDragWindow_ = true;
                        ReleaseCapture();
                        SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    }
                }
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            KillTimer(hwnd, TIMER_MOUSE_HOLD);
            self->isPanningImage_ = false;
            if (self->mouseHoldBoostActive_ || self->mouseHoldRewindActive_) {
                self->isLeftDown_ = false;
                ReleaseCapture();
                self->cancelAllTempSpeedBoosts();
                self->dismissedPopupOnDown_ = false;
                return 0;
            }
            if (self->isLeftDown_) {
                self->isLeftDown_ = false;
                ReleaseCapture();
                if (!self->didDragWindow_ && !self->dismissedPopupOnDown_) {
                    if (!self->hudState_.hasFile) {
                        self->openFilePicker();
                    } else {
                        POINT cur{};
                        GetCursorPos(&cur);

                        // Adaptive Top-Zone 240ms Double-Tap Fullscreen check
                        bool inTopFsZone = self->isInFullscreenDoubleTapZone(cur);
                        ULONGLONG now = GetTickCount64();
                        int maxJitter = static_cast<int>(8 * (GetDpiForWindow(hwnd) / 96.0f));
                        if (inTopFsZone && self->lastTopZoneClickTick_ > 0 &&
                            (now - self->lastTopZoneClickTick_ <= 240) &&
                            std::abs(cur.x - self->lastTopZoneClickPt_.x) <= maxJitter &&
                            std::abs(cur.y - self->lastTopZoneClickPt_.y) <= maxJitter) {
                            self->lastTopZoneClickTick_ = 0;
                            if (!self->hudState_.isStaticImage && !self->eofReached_) {
                                self->togglePlayPause(); // Undo Click #1's pause so playback stays uninterrupted!
                            }
                            self->toggleFullscreen();
                        } else {
                            if (inTopFsZone) {
                                self->lastTopZoneClickTick_ = now;
                                self->lastTopZoneClickPt_ = cur;
                            } else {
                                self->lastTopZoneClickTick_ = 0;
                            }

                            if (self->hudState_.isStaticImage) {
                                int edgeSide = self->getImageEdgeNavZone(cur);
                                if (edgeSide != 0) {
                                    self->switchPlaylistOffset(edgeSide);
                                }
                            } else {
                                self->togglePlayPause();
                            }
                        }
                    }
                }
                self->dismissedPopupOnDown_ = false;
            }
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            KillTimer(hwnd, TIMER_MOUSE_HOLD);
            self->isLeftDown_ = false;
            self->isPanningImage_ = false;
            ReleaseCapture();
            if (self->hudState_.hasFile) {
                // Rapidly clicking Left/Right 14% edge in Photo Mode flips multiple photos smoothly without accidental fullscreen!
                if (self->hudState_.isStaticImage) {
                    POINT cur{};
                    GetCursorPos(&cur);
                    int edgeSide = self->getImageEdgeNavZone(cur);
                    if (edgeSide != 0) {
                        self->switchPlaylistOffset(edgeSide);
                        return 0;
                    }
                }
                if (!self->hudState_.isStaticImage && !self->eofReached_ && !self->dismissedPopupOnDown_) {
                    self->togglePlayPause();
                }
                self->dismissedPopupOnDown_ = false;
                self->toggleFullscreen();
            } else {
                self->openFilePicker();
            }
            return 0;
        }

        case WM_XBUTTONDOWN: {
            WORD btn = GET_XBUTTON_WPARAM(wParam);
            if (self->clipInputEnabled() && (btn == XBUTTON1 || btn == XBUTTON2)) {
                self->changeClipPoint(btn == XBUTTON1 ? 'Q' : 'W', self->hudState_.positionSec);
                return TRUE;
            }
            if (btn == XBUTTON1) self->switchPlaylistOffset(-1);
            else if (btn == XBUTTON2) self->switchPlaylistOffset(1);
            return TRUE;
        }

        case WM_RBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ClientToScreen(hwnd, &pt);
            self->showContextMenu(pt);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (GetKeyState(VK_MENU)<0) {
                self->changeSubtitle(true,0.1*delta/WHEEL_DELTA);
            } else if (self->hudState_.isStaticImage || ((GET_KEYSTATE_WPARAM(wParam)&MK_CONTROL) && self->movingVideo_)) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                self->stepImageZoom(0.25*delta/WHEEL_DELTA, &pt);
            } else {
                self->adjustVolume(delta > 0 ? 5.0 : -5.0);
            }
            return 0;
        }

        case WM_APPCOMMAND:
            if (self->mediaButton(GET_APPCOMMAND_LPARAM(lParam))) return TRUE;
            break;
        case desktop::mediaButtonMessage:
            if (self->systemMedia_.current(static_cast<uint64_t>(lParam))) {
                using Button = desktop::media::SystemMediaTransportControlsButton;
                switch (static_cast<Button>(wParam)) {
                case Button::Play: self->mediaButton(APPCOMMAND_MEDIA_PLAY); break;
                case Button::Pause: self->mediaButton(APPCOMMAND_MEDIA_PAUSE); break;
                case Button::Next: self->mediaButton(APPCOMMAND_MEDIA_NEXTTRACK); break;
                case Button::Previous: self->mediaButton(APPCOMMAND_MEDIA_PREVIOUSTRACK); break;
                default: break;
                }
            }
            return 0;
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wParam);
            self->handleDrop(drop, GetKeyState(VK_SHIFT)<0);
            DragFinish(drop);
            return 0;
        }

        case WM_HOTKEY:
            if (wParam==PASS_KEY) { self->setPassThrough(false); return 0; }
            break;
        case WM_SNAP_LEFT: self->snapHalf(hwnd,false); return 0;
        case WM_SYSKEYDOWN:
            if (GetKeyState(VK_MENU)<0) {
                if (wParam==VK_UP || wParam==VK_DOWN) { self->changeSubtitle(false,wParam==VK_UP?-2:2); return 0; }
                if (wParam=='P' && GetKeyState(VK_CONTROL)<0) {
                    if (!(lParam&(1L<<30))) self->setPassThrough(true);
                    return 0;
                }
            }
            break;
        case WM_KEYDOWN: {
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool isRepeat = (lParam & (1 << 30)) != 0;

            if (!ctrl && !shift && self->editorOpen_ && self->canClipCurrentFile() &&
                (wParam == 'Q' || wParam == 'W' || wParam == 'E')) {
                if (!isRepeat) self->changeClipPoint(static_cast<int>(wParam), self->hudState_.positionSec);
                return 0;
            }
            if (ctrl && wParam=='P' && GetKeyState(VK_MENU)<0) {
                if (!isRepeat) self->setPassThrough(true);
                return 0;
            }
            if (ctrl && (wParam==VK_LEFT || wParam==VK_RIGHT)) {
                if (!isRepeat) self->jumpChapter(wParam==VK_RIGHT);
                return 0;
            }
            switch (wParam) {
            case VK_DELETE: if (!isRepeat && !shift && !ctrl) self->beginRecycle(); break;
            case 'V': if (ctrl && !isRepeat) self->pasteMedia(); break;
            case 'B': if (IsImageGroup(self->currentKind_) && self->hudState_.hasFile && !isRepeat) self->execMenuCmd(CMD_BACKDROP); break;
            case VK_SPACE:
                if (self->hudState_.isStaticImage) self->switchPlaylistOffset(1);
                else { self->togglePlayPause(); self->wakeHud(); }
                break;
            case VK_LEFT:
                if (self->hudState_.isStaticImage) {
                    self->switchPlaylistOffset(-1);
                } else if (shift) {
                    self->seekRelative(-1.0, true);
                } else if (!isRepeat) {
                    self->startLeftArrowHoldCheck();
                }
                break;
            case VK_RIGHT:
                if (self->hudState_.isStaticImage) {
                    self->switchPlaylistOffset(1);
                } else if (shift) {
                    self->seekRelative(1.0, true);
                } else if (!isRepeat) {
                    self->startRightArrowHoldCheck();
                }
                break;
            case VK_UP:
                if (self->hudState_.isStaticImage) self->stepImageZoom(0.25);
                else self->adjustVolume(5.0);
                break;
            case VK_DOWN:
                if (self->hudState_.isStaticImage) self->stepImageZoom(-0.25);
                else self->adjustVolume(-5.0);
                break;
            case '0':
                if (self->hudState_.isStaticImage || self->movingVideo_) self->resetImageZoom(true);
                break;
            case 'R':
                if (ctrl) { if (!isRepeat) self->rotateMedia(); }
                else self->fitWindowToCurrentMedia();
                break;
            case VK_OEM_PERIOD: if (self->frameKeys_) self->frameStep(false); break;
            case VK_OEM_COMMA: if (self->frameKeys_) self->frameStep(true); break;
            case 'P':      self->togglePlaylistDrawer(); break;
            case 'C':
                if (ctrl) { if (!isRepeat && self->frameKeys_) self->copyImage(); }
                else self->stepSpeed(0.25);
                break;
            case 'X':      self->stepSpeed(-0.25); break;
            case 'Z':
                if (self->hudState_.isStaticImage) self->resetImageZoom(true);
                else self->setSpeed(1.0);
                break;
            case VK_PRIOR:
            case VK_OEM_4:
                self->switchPlaylistOffset(-1); break;
            case VK_NEXT:
            case VK_OEM_6:
                self->switchPlaylistOffset(1); break;
            case 'F':
            case VK_F11:
            case VK_RETURN:
                self->toggleFullscreen(); break;
            case 'M': self->toggleMute(); break;
            case 'T': self->toggleTopmost(); break;
            case 'S': self->execMenuCmd(CMD_CYCLE_SUB); break;
            case 'A': self->execMenuCmd(CMD_CYCLE_AUDIO); break;
            case 'O': if (ctrl && !isRepeat) self->openFilePicker(shift); break;
            case 'Q':
                if (ctrl) self->requestFullQuit();
                else self->enterWarmStandby();
                break;
            case VK_ESCAPE:
                if (shift) self->requestFullQuit();
                else if (self->speedPopup_.isOpen() || self->playlistDrawer_.isOpen()) self->hideAllPopups(false);
                else if (self->hudState_.isStaticImage && self->imageZoomLog2_ > 0.02) self->resetImageZoom(true);
                else if (self->isFullscreen_) self->toggleFullscreen();
                else if (IsZoomed(hwnd)) self->restoreFromMaximizedInstant();
                else self->enterWarmStandby();
                break;
            }
            return 0;
        }

        case WM_KEYUP: {
            if (!self->hudState_.isStaticImage) {
                if (wParam == VK_RIGHT) self->releaseRightArrow();
                else if (wParam == VK_LEFT) self->releaseLeftArrow();
            }
            return 0;
        }

        case WM_CLIP_DONE:
            if (self->clipWorker_.joinable()) self->clipWorker_.join();
            self->clipMessage(self->clipResult_);
            self->releaseClipModule();
            return 0;
        case WM_MPV_WAKEUP:
            self->handleMpvEvents();
            return 0;

        case WM_PLAYLIST_READY:
            self->onAsyncPlaylistReady(static_cast<uint32_t>(wParam));
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_TRIM) {
                KillTimer(hwnd,TIMER_TRIM);
                if (self->inStandby_ && !self->quitting_) {
                    self->playlistDrawer_.releaseIdleSurfaces();
                    SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
                }
            } else if (wParam == TIMER_HUD_TICK) {
                self->onHudTick();
            } else if (wParam == TIMER_POST_RESIZE_REVEAL) {
                KillTimer(hwnd, TIMER_POST_RESIZE_REVEAL);
                self->waitingSwapChainSettle_ = false;
                if (self->firstFramePresented_ && !self->resizePendingForFile_ && self->awaitingFirstFrame_) {
                    self->revealAfterFirstFrame();
                }
            } else if (wParam == TIMER_REVEAL_FALLBACK) {
                self->onRevealTimeout();
            } else if (wParam == TIMER_QUIT_FALLBACK) {
                KillTimer(hwnd, TIMER_QUIT_FALLBACK);
                DestroyWindow(hwnd);
            } else if (wParam == TIMER_BG_SCAN) {
                self->startAsyncFolderScan();
            } else if (wParam == TIMER_RIGHT_HOLD) {
                self->activateRightArrowBoost();
            } else if (wParam == TIMER_LEFT_HOLD) {
                self->activateLeftArrowRewind();
            } else if (wParam == TIMER_REWIND_TICK) {
                self->onRewindTick();
            } else if (wParam == TIMER_MOUSE_HOLD) {
                KillTimer(hwnd, TIMER_MOUSE_HOLD);
                if (self->isLeftDown_ && !self->didDragWindow_ &&
                    !self->hudState_.paused && !self->hudState_.isStaticImage &&
                    (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                    if (self->mouseDownOnLeftHalf_) self->engageTempRewindBoost(true);
                    else self->engageTempSpeedBoost(true);
                }
            }
            return 0;

        case WM_COPYDATA: {
            auto* cds = reinterpret_cast<COPYDATASTRUCT*>(lParam);
            if (!cds) return FALSE;
            if (cds->dwData == IPC_MAGIC_QUIT) {
                self->requestFullQuit();
                return TRUE;
            }
            if (cds->dwData == IPC_MAGIC_SHOW) {
                if (self->hudState_.hasFile && self->windowRevealed_) {
                    self->forceBringToFront();
                } else {
                    self->revealEmptyWindow();
                }
                return TRUE;
            }
            if (cds->dwData == IPC_MAGIC_OPEN && cds->lpData && cds->cbData >= sizeof(wchar_t)) {
                std::wstring filePath(static_cast<const wchar_t*>(cds->lpData));
                self->openMediaFile(filePath);
                return TRUE;
            }
            return FALSE;
        }

        case WM_TRAY_CALLBACK: {
            if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
                if (self->pass_) self->setPassThrough(false);
                if (self->windowRevealed_) self->forceBringToFront();
                else self->revealEmptyWindow();
            } else if (lParam == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                HMENU trayMenu = CreatePopupMenu();
                if (self->pass_) AppendMenuW(trayMenu,MF_STRING,CMD_PASS,L"恢复鼠标操作");
                AppendMenuW(trayMenu, MF_STRING, CMD_OPEN_FILE, L"打开媒体或图片...");
                AppendMenuW(trayMenu, MF_STRING, CMD_SET_DEFAULT_PLAYER, L"设为默认软件...");
                AppendMenuW(trayMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(trayMenu, MF_STRING, CMD_QUIT_COMPLETELY, L"彻底退出 ZeroPlayer (关闭热驻留)");
                SetForegroundWindow(hwnd);
                UINT cmd = TrackPopupMenu(trayMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(trayMenu);
                self->execMenuCmd(cmd);
            }
            return 0;
        }

        case WM_CLOSE:
            self->enterWarmStandby();
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    std::wstring targetFile;
    bool daemonMode = false;
    bool quitDaemon = false, newWindow=false;
    HWND beside=nullptr;
    bool showTray = false;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg==L"--new-window") newWindow=true;
        else if (arg.starts_with(L"--beside=")) beside=reinterpret_cast<HWND>(wcstoull(arg.c_str()+9,nullptr,10));
        else if (arg == L"--daemon") {
            daemonMode = true;
        } else if (arg == L"--quit") {
            quitDaemon = true;
        } else if (arg == L"--tray") {
            showTray = true;
        } else if (!arg.empty() && arg[0] != L'-') {
            targetFile = arg;
        }
    }
    if (argv) LocalFree(argv);

    HWND existing = FindWindowW(L"ZeroPlayerMainWnd", nullptr);
    if (!quitDaemon && !targetFile.empty() && existing && GetAsyncKeyState(VK_SHIFT)<0) newWindow=true;
    if (beside) {
        wchar_t cls[64]{};
        GetClassNameW(beside,cls,64);
        if (wcscmp(cls,L"ZeroPlayerMainWnd") && wcscmp(cls,L"ZeroPlayerCompareWnd")) beside=nullptr;
    }
    if (newWindow && !beside) beside=existing;
    if (existing && (!newWindow || quitDaemon)) {
        DWORD existingPid = 0;
        GetWindowThreadProcessId(existing, &existingPid);
        AllowSetForegroundWindow(existingPid);

        COPYDATASTRUCT cds{};
        ULONG_PTR result = 0;
        if (quitDaemon) {
            cds.dwData = IPC_MAGIC_QUIT;
            SendMessageTimeoutW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                                SMTO_ABORTIFHUNG | SMTO_NORMAL, 1500, &result);
        } else if (!targetFile.empty()) {
            std::error_code ec;
            std::wstring absPath = fs::absolute(targetFile, ec).wstring();
            if (absPath.empty()) absPath = targetFile;
            cds.dwData = IPC_MAGIC_OPEN;
            cds.cbData = static_cast<DWORD>((absPath.size() + 1) * sizeof(wchar_t));
            cds.lpData = const_cast<wchar_t*>(absPath.c_str());
            if (!SendMessageTimeoutW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                                     SMTO_ABORTIFHUNG | SMTO_NORMAL, 1500, &result)) {
                MessageBoxW(nullptr,L"播放器暂未响应打开请求。请稍后重试。",L"ZeroPlayer",MB_ICONINFORMATION);
                return 1;
            }
        } else if (!daemonMode) {
            cds.dwData = IPC_MAGIC_SHOW;
            SendMessageTimeoutW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                                SMTO_ABORTIFHUNG | SMTO_NORMAL, 1500, &result);
        }
        return 0;
    }

    if (quitDaemon) return 0;

    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
    ZeroPlayerApp app;
    app.comparison_=newWindow; app.beside_=beside; app.snapOnReveal_=newWindow;
    if (!app.init(hInstance, targetFile, daemonMode, showTray)) {
        RoUninitialize();
        return 1;
    }
    int code = app.runMessageLoop();
    RoUninitialize();
    return code;
}
