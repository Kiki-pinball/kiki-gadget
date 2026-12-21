// license:GPLv3+
// Adapted from Kiki-pinball/kiki-vpx-plugin KikiTopperScene (97d07771).
// The artwork remains external. Only the embedded D&D layout is accepted.
#pragma once
#include <array>
#include <filesystem>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <cstdint>
#include <vector>
#include <string>
namespace kiki::native::workspace {
struct TopperPhotoRect {
    float x = 0, y = 0, width = 1, height = 1;
};
struct TopperPhotoState {
    std::string image, switchId;
    TopperPhotoRect source, destination;
};
struct TopperPhotoLetter {
    int lamp = 0;
    TopperPhotoRect rect;
};
struct TopperPhotoLight {
    std::array<int, 3> lamps {-1, -1, -1};
    std::array<float, 3> color {1, 1, 1};
    TopperPhotoRect rect;
    int state = -1;
    bool rgb = false;
    float spread = 1;
};
struct TopperSceneDefinition {
    std::string image, closedSwitch;
    TopperPhotoRect crop;
    int width = 2048;
    float transitionMs = 280;
    float lightDarkening = .78f;
    std::vector<TopperPhotoState> states;
    std::vector<TopperPhotoLetter> letters;
    std::vector<TopperPhotoLight> lights;
};

class DndPhotoScene {
public:
    using Levels = std::array<uint8_t,1024>;
    ~DndPhotoScene();
    bool load(const std::filesystem::path &dir, const std::string &layout);

    // Called on the window thread. Track live inputs even when hidden.
    // Return true only when a new, complete frame is ready for painting.
    bool update(const Levels &levels, int target, double nowMs, bool visible);
    const uint8_t *pixels() const { return front_.empty() ? states_[0].data() : front_.data(); }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    using Pixels = std::vector<uint8_t>;
    struct Region {
        int x = 0, y = 0, width = 0, height = 0;
    };
    struct Light : Region {
        Pixels detail, halo;
        int definition = 0, state = 0;
    };
    struct Letter : Region {
        Pixels mask, halo;
    };
    static constexpr size_t MaxLetters = 64;
    struct Frame {
        Levels levels{};
        std::array<float,3> weights{1,0,0};
        std::array<float,MaxLetters> pulses{};
    };
    bool PrepareLights(int state, Pixels &pixels);
    void compose(const Frame &frame, Pixels &result) const;
    void renderLoop();

    // Immutable after load. Textures are stored in native top-down BGRA.
    TopperSceneDefinition definition_;
    int width_ = 0, height_ = 0;
    std::vector<Pixels> states_;
    std::vector<Letter> letters_;
    std::vector<Light> lights_;
    size_t lightPixels_ = 0;

    // Window thread only. Transitions can reverse between rendered frames.
    int target_ = 0;
    double lastFrameMs_ = -1, transitionStarted_ = -10000;
    std::array<float,3> startWeights_{1,0,0};
    std::array<double,MaxLetters> pulseStarted_{};
    Frame current_;
    bool dirty_ = true;
    Pixels front_;

    // One replaceable request and one completed frame. Neither rendering
    // nor painting holds the exchange lock.
    std::mutex mutex_;
    std::condition_variable wake_;
    Frame request_;
    Pixels completed_, back_;
    bool pending_ = false, ready_ = false, stopping_ = false, discard_ = false;
    std::thread worker_;
};
} // namespace kiki::native::workspace
