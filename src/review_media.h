#pragma once
#include "mpv_client.h"
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <iterator>
#include <string_view>
#include <utility>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace review {
struct Chapter { double seconds; std::wstring title; };
using Chapters = std::vector<Chapter>;
inline auto after(const Chapters& chapters, double seconds) {
    return std::upper_bound(chapters.begin(), chapters.end(), seconds,
        [](double time, const Chapter& chapter) { return time < chapter.seconds; });
}
inline std::wstring chapterTitle(const Chapters* list, double seconds) {
    if (!list) return {};
    auto next = after(*list, seconds);
    return next == list->begin() ? L"" : std::prev(next)->title;
}
inline bool webLink(std::wstring_view text) {
    size_t start = text.find(L"://");
    if (start != 4 && start != 5) return false;
    if (_wcsnicmp(text.data(), start == 4 ? L"http" : L"https", start)) return false;
    size_t host = start + 3;
    if (host >= text.size() || text[host] == L'/' || text[host] == L'?' || text[host] == L'#') return false;
    return std::none_of(text.begin(),text.end(),[](wchar_t c){return c<=32 || c==127 || c==L'\\' || c==L'"';});
}
inline const mpv_node* field(const mpv_node& map, const char* key, mpv_format format) {
    if (map.format != MPV_FORMAT_NODE_MAP || !map.u.list) return nullptr;
    for (int i=0; i<map.u.list->num; ++i) {
        auto& item = map.u.list->values[i];
        if (item.format==format && !std::strcmp(map.u.list->keys[i],key)) return &item;
    }
    return nullptr;
}
class NodeProperty {
    LibMpvApi& api_;
public:
    mpv_node node{};
    NodeProperty(LibMpvApi& api, mpv_handle* ctx, const char* key) : api_(api) {
        api_.get_property(ctx,key,MPV_FORMAT_NODE,&node);
    }
    NodeProperty(const NodeProperty&) = delete;
    ~NodeProperty() { api_.free_node_contents(&node); }
};
using Bytes = std::vector<unsigned char>;
class ClipboardStream {
    struct Cursor { std::shared_ptr<const Bytes> bytes; size_t pos=0; };
    std::mutex lock_;
    std::shared_ptr<const Bytes> bytes_;
    std::string url_;
    uint64_t serial_=0;
public:
    std::string publish(Bytes bytes, bool png) {
        auto image=std::make_shared<const Bytes>(std::move(bytes));
        std::lock_guard guard(lock_);
        bytes_=std::move(image);
        url_="zpclip://"+std::to_string(++serial_)+(png?"/image.png":"/image.bmp");
        return url_;
    }
    void clear() { std::lock_guard guard(lock_); bytes_.reset(); url_.clear(); }
    static int open(void* data, char* url, mpv_stream_cb_info* info) noexcept {
        auto& self=*static_cast<ClipboardStream*>(data);
        std::lock_guard guard(self.lock_);
        if (!self.bytes_ || self.url_!=url) return -1;
        auto* cursor=new(std::nothrow) Cursor{self.bytes_};
        if (!cursor) return -1;
        *info={};
        info->cookie=cursor;
        info->read_fn=[](void* c,char* dest,uint64_t count)->int64_t {
            auto& cur=*static_cast<Cursor*>(c);
            auto n=static_cast<size_t>((std::min<uint64_t>)(count,cur.bytes->size()-cur.pos));
            if (n) std::memcpy(dest,cur.bytes->data()+cur.pos,n);
            cur.pos+=n;
            return static_cast<int64_t>(n);
        };
        info->seek_fn=[](void* c,int64_t pos)->int64_t {
            auto& cur=*static_cast<Cursor*>(c);
            if (pos<0 || uint64_t(pos)>cur.bytes->size()) return -1;
            cur.pos=static_cast<size_t>(pos);
            return pos;
        };
        info->size_fn=[](void* c)->int64_t { return static_cast<Cursor*>(c)->bytes->size(); };
        info->close_fn=[](void* c) { delete static_cast<Cursor*>(c); };
        return 0;
    }
};

struct ClipboardInput { Bytes image; bool png=false; std::wstring link; };
inline ClipboardInput readClipboard(HWND owner) {
    ClipboardInput input;
    if (!OpenClipboard(owner)) return input;
    struct Close { ~Close(){CloseClipboard();} } close;
    constexpr size_t limit=256ULL*1024*1024;
    auto copy=[&](UINT format, size_t max)->Bytes {
        HANDLE handle=GetClipboardData(format);
        size_t n=handle ? GlobalSize(handle) : 0;
        if (!n || n>max) return {};
        auto* ptr=static_cast<const unsigned char*>(GlobalLock(handle));
        if (!ptr) return {};
        struct Unlock { HANDLE h; ~Unlock(){GlobalUnlock(h);} } unlock{handle};
        return Bytes(ptr,ptr+n);
    };
    auto png=copy(RegisterClipboardFormatW(L"PNG"),limit);
    const unsigned char magic[]={137,80,78,71,13,10,26,10};
    if (png.size()>=8 && !std::memcmp(png.data(),magic,8)) {
        input.image=std::move(png); input.png=true; return input;
    }
    auto dib=copy(CF_DIBV5,limit);
    if (dib.empty()) dib=copy(CF_DIB,limit);
    if (dib.size()>=sizeof(BITMAPINFOHEADER)) {
        BITMAPINFOHEADER h{};
        std::memcpy(&h,dib.data(),sizeof(h));
        if (h.biSize>=sizeof(h) && h.biSize<=dib.size() && h.biPlanes==1 && h.biWidth>0 && h.biHeight!=0 &&
            (h.biCompression==BI_RGB || h.biCompression==BI_BITFIELDS) &&
            (h.biBitCount==1 || h.biBitCount==4 || h.biBitCount==8 ||
             h.biBitCount==16 || h.biBitCount==24 || h.biBitCount==32)) {
            uint64_t colors=h.biClrUsed ? h.biClrUsed : (h.biBitCount<=8 ? 1u<<h.biBitCount : 0);
            uint64_t offset=h.biSize+4*colors+(h.biSize==40 && h.biCompression==BI_BITFIELDS?12:0);
            uint64_t row=((uint64_t(h.biWidth)*h.biBitCount+31)/32)*4;
            uint64_t height=uint64_t(std::abs(int64_t(h.biHeight)));
            if (offset<=dib.size() && row && height<=(dib.size()-offset)/row) {
                BITMAPFILEHEADER file{};
                file.bfType=0x4d42;
                file.bfSize=static_cast<DWORD>(sizeof(file)+dib.size());
                file.bfOffBits=static_cast<DWORD>(sizeof(file)+offset);
                input.image.resize(file.bfSize);
                std::memcpy(input.image.data(),&file,sizeof(file));
                std::memcpy(input.image.data()+sizeof(file),dib.data(),dib.size());
                return input;
            }
        }
    }
    auto text=copy(CF_UNICODETEXT,65536*sizeof(wchar_t));
    if (!text.empty() && text.size()%sizeof(wchar_t)==0) {
        std::wstring value(text.size()/sizeof(wchar_t),0);
        std::memcpy(value.data(),text.data(),text.size());
        auto end=value.find(L'\0');
        if (end!=std::wstring::npos) {
            value.resize(end);
            auto first=value.find_first_not_of(L" \r\n\t");
            if (first!=std::wstring::npos)
                value=value.substr(first,value.find_last_not_of(L" \r\n\t")-first+1);
            if (webLink(value)) input.link=std::move(value);
        }
    }
    return input;
}
}
