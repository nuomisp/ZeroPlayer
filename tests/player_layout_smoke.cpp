#include "../src/player_layout.h"
#include <array>
#include <cassert>
#include <iostream>

using namespace player_layout;

int main() {
    assert(compactPlayback(false, true, false));
    assert(!compactPlayback(false, false, false));
    assert(!compactPlayback(true, true, false));
    assert(!compactPlayback(false, true, true));

    auto playing = arrangeToolbar(680, false, true, 0, false, true, false, true);
    assert(playing.more.visible() && playing.clip.visible() && playing.volume.visible());
    assert(playing.fullscreen.visible() && playing.prev.visible() && playing.next.visible());
    assert(!playing.pin.visible() && !playing.minimize.visible() && !playing.save.visible());
    assert(!playing.speed.visible());
    auto oneFile = arrangeToolbar(680, false, false, 36, false, false, false, true);
    assert(!oneFile.prev.visible() && !oneFile.next.visible() && !oneFile.playlist.visible());
    assert(!oneFile.clip.visible() && oneFile.speed.visible());

    for (float width : {320.0f, 480.0f, 680.0f, 1080.0f}) {
        auto editing = arrangeToolbar(width, false, true, 36, true, true, true, false);
        assert(editing.clip.visible() && editing.save.visible());
    }
    auto photo = arrangeToolbar(500, true, true, 48, false);
    assert(!photo.play.visible() && !photo.clip.visible() && !photo.more.visible());
    assert(photo.speed.visible() && photo.playlist.visible());

    int count = 0;
    for (int width = 54; width <= 1080; ++width) {
        for (bool image : {false, true}) {
            for (bool hasFile : {false, true}) {
                for (bool siblings : {false, true}) {
                    for (bool editing : {false, true}) {
                        for (bool volPct : {false, true}) {
                            if (editing && (image || !hasFile)) continue;
                            bool compact = compactPlayback(image, hasFile, editing);
                            auto bar = arrangeToolbar(width, image, siblings, image ? 48 : compact ? 0 : 52,
                                volPct, hasFile && !image, editing, compact);
                            std::array slots{bar.prev, bar.play, bar.next, bar.close, bar.fullscreen,
                                bar.minimize, bar.pin, bar.playlist, bar.speed, bar.volume, bar.clip, bar.save, bar.more};
                            for (size_t i = 0; i < slots.size(); ++i) {
                                auto a = slots[i];
                                if (!a.visible()) continue;
                                assert(a.left >= 0 && a.right <= width);
                                for (size_t j = 0; j < i; ++j) {
                                    auto b = slots[j];
                                    assert(!b.visible() || a.right <= b.left || b.right <= a.left);
                                }
                            }
                            if (bar.play.visible()) assert(bar.play.left + bar.play.right == width);
                            assert(editing || !bar.save.visible());
                            assert(!bar.volumeNumber || bar.volume.visible());
                            count++;
                        }
                    }
                }
            }
        }
    }
    std::cout << count << " toolbar layout cases passed\n";
}
