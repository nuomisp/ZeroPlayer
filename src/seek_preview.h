#pragma once
#include "mpv_client.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cstdio>
#include <utility>
#include <string>
#include <vector>

// The popup is created on first hover. Its decoder has a separate mpv core;
// the main player never seeks or pauses in response to a preview request.
class SeekPreview {
    struct Retiring { mpv_handle* ctx; HWND popup; };
    std::vector<Retiring> retiring_;
    HWND popup_ = nullptr, video_ = nullptr;
    mpv_handle* ctx_ = nullptr;
    LibMpvApi* api_ = nullptr;
    std::wstring label_;
    ULONGLONG moved_ = 0, lastHover_ = 0;
    int64_t wantedMs_ = -1, sentMs_ = -1;
    int lastVideoW_ = 0, lastVideoH_ = 0;
    bool attempted_ = false, loaded_ = false, waiting_ = false, picture_ = false;
    int labelHeight_ = 20;

    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
        auto* self = reinterpret_cast<SeekPreview*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (m == WM_NCCREATE) {
            self = static_cast<SeekPreview*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if (m == WM_NCHITTEST) return HTTRANSPARENT;
        if (m == WM_PAINT && self) {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(w,&ps);
            RECT rc{}; GetClientRect(w,&rc);
            FillRect(dc,&rc,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            rc.top = rc.bottom-self->labelHeight_;
            SetBkMode(dc, TRANSPARENT); SetTextColor(dc,RGB(255,255,255));
            auto old = SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
            DrawTextW(dc,self->label_.c_str(),-1,&rc,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            SelectObject(dc,old);
            EndPaint(w,&ps);
            return 0;
        }
        return DefWindowProcW(w,m,a,b);
    }
    void start(const std::string& path) {
        attempted_ = true;
        ctx_ = api_->create();
        if (!ctx_) return;
        int64_t wid = reinterpret_cast<intptr_t>(video_);
        api_->set_option(ctx_, "wid", MPV_FORMAT_INT64, &wid);
        const std::pair<const char*,const char*> opts[] = {
            {"config","no"},{"load-scripts","no"},{"ytdl","no"},{"vo","gpu"},{"gpu-api","d3d11"},
            {"audio","no"},{"sub","no"},{"pause","yes"},{"idle","yes"},{"keep-open","yes"},
            {"stop-screensaver","no"},{"resume-playback","no"},{"save-position-on-quit","no"},
            {"hwdec","no"},{"vd-lavc-skipframe","nonkey"},{"vd-lavc-threads","1"},
            {"hr-seek","no"},{"cache","no"},{"demuxer-max-bytes","2MiB"},
            {"vf","lavfi=[scale=160:160:force_original_aspect_ratio=decrease]"},
            {"osd-level","0"},{"osc","no"},{"input-default-bindings","no"}
        };
        for (auto [k,v] : opts) api_->set_option_string(ctx_,k,v);
        if (api_->initialize(ctx_) < 0) { api_->destroy(ctx_); ctx_=nullptr; return; }
        const char* load[] = {"loadfile",path.c_str(),"replace",nullptr};
        api_->command_async(ctx_,1,load);
    }

    void pumpRetiring() {
        if (!api_ || retiring_.empty()) return;
        for (auto it = retiring_.begin(); it != retiring_.end(); ) {
            bool done = false;
            while (auto* e = api_->wait_event(it->ctx, 0)) {
                if (e->event_id == MPV_EVENT_NONE) break;
                if (e->event_id == MPV_EVENT_SHUTDOWN) { done = true; break; }
            }
            if (done) {
                api_->destroy(it->ctx);
                if (it->popup) DestroyWindow(it->popup);
                it = retiring_.erase(it);
            } else {
                ++it;
            }
        }
    }

public:
    bool reapRetired() {
        pumpRetiring();
        return !retiring_.empty();
    }

    void reset() {
        if (popup_) ShowWindow(popup_,SW_HIDE);
        if (ctx_ && api_) {
            const char* q[] = {"quit", nullptr};
            if (api_->command_async(ctx_, 0, q) >= 0) {
                retiring_.push_back({ctx_, popup_});
                ctx_ = nullptr;
                popup_ = video_ = nullptr;
            } else {
                api_->terminate_destroy(ctx_);
                ctx_ = nullptr;
            }
        }
        if (popup_) DestroyWindow(popup_);
        popup_=video_=nullptr;
        lastVideoW_=lastVideoH_=0;
        attempted_=loaded_=waiting_=picture_=false;
        wantedMs_=sentMs_=-1;
        label_.clear();
        pumpRetiring();
    }
    void shutdown() {
        reset();
        if (api_) {
            for (auto& r : retiring_) {
                if (r.popup) DestroyWindow(r.popup);
                api_->terminate_destroy(r.ctx);
            }
        }
        retiring_.clear();
    }
    void idle() {
        pumpRetiring();
        if (!popup_) return;
        if (IsWindowVisible(popup_)) ShowWindow(popup_,SW_HIDE);
        if (GetTickCount64()-lastHover_ >= 900) reset();
    }
    void update(HWND owner, LibMpvApi& api, const std::string& file, double sec,
                POINT anchor, bool thumbnails,const std::wstring& chapter) {
        api_=&api;
        pumpRetiring();
        lastHover_=GetTickCount64();
        const auto ms=static_cast<int64_t>(std::llround(sec*1000));
        if (wantedMs_ != ms) { wantedMs_=ms; moved_=lastHover_; }
        if (!popup_) {
            WNDCLASSW wc{}; wc.lpfnWndProc=proc; wc.hInstance=GetModuleHandleW(nullptr);
            wc.lpszClassName=L"ZeroPlayerSeekPreview";
            RegisterClassW(&wc);
            popup_=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,
                wc.lpszClassName,L"",WS_POPUP|WS_CLIPCHILDREN,0,0,1,1,owner,nullptr,wc.hInstance,this);
            if (!popup_) return;
        }
        if (thumbnails && !attempted_ && lastHover_-moved_ >= 180) {
            video_=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN,0,0,160,90,popup_,nullptr,GetModuleHandleW(nullptr),nullptr);
            if (video_) start(file); else attempted_=true;
        }
        if (ctx_) {
            while (auto* e=api.wait_event(ctx_,0)) {
                if (e->event_id==MPV_EVENT_NONE) break;
                if (e->event_id==MPV_EVENT_PLAYBACK_RESTART) {
                    if (loaded_ && waiting_) picture_=true;
                    loaded_=true; waiting_=false;
                } else if (e->event_id==MPV_EVENT_END_FILE || e->event_id==MPV_EVENT_SHUTDOWN) {
                    loaded_=picture_=waiting_=false;
                } else if (e->event_id==MPV_EVENT_COMMAND_REPLY && e->error<0) {
                    waiting_=picture_=false;
                }
            }
            if (loaded_ && !waiting_ && wantedMs_!=sentMs_ && lastHover_-moved_>=90) {
                char t[48]; snprintf(t,sizeof(t),"%.3f",ms/1000.0);
                const char* seek[]={"seek",t,"absolute+keyframes",nullptr};
                sentMs_=ms; picture_=false;
                waiting_=api.command_async(ctx_,2,seek)>=0;
            }
        }
        const bool showPicture=picture_ && wantedMs_==sentMs_;
        const float s=GetDpiForWindow(owner)/96.f;
        int w=static_cast<int>((!chapter.empty()?235:showPicture?160:106)*s);
        int h=showPicture?static_cast<int>(90*s):0;
        labelHeight_=static_cast<int>(24*s);
        wchar_t text[64];
        swprintf_s(text,L"%02lld:%02lld:%02lld.%03lld",ms/3600000,ms/60000%60,ms/1000%60,ms%1000);
        RECT client{}; GetWindowRect(owner,&client);
        w=(std::min<int>)(w,(std::max<LONG>)(1,client.right-client.left));
        int x=std::clamp<int>(anchor.x-w/2,client.left,(std::max<LONG>)(client.left,client.right-w));
        int y=(std::max<LONG>)(client.top,anchor.y-h-labelHeight_-5);
        RECT old{}; GetWindowRect(popup_,&old);
        if (!IsWindowVisible(popup_) || old.left!=x || old.top!=y || old.right-old.left!=w || old.bottom-old.top!=h+labelHeight_)
            SetWindowPos(popup_,HWND_TOP,x,y,w,h+labelHeight_,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        if (video_) {
            if (showPicture) {
                if (!IsWindowVisible(video_) || lastVideoW_!=w || lastVideoH_!=h)
                    SetWindowPos(video_,nullptr,0,0,w,h,SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);
                lastVideoW_=w; lastVideoH_=h;
            } else if (IsWindowVisible(video_)) ShowWindow(video_,SW_HIDE);
        }
        std::wstring label=text;
        if (!chapter.empty()) label+=L"  "+chapter;
        if (label_!=label) { label_=std::move(label); InvalidateRect(popup_,nullptr,FALSE); }
    }
};
