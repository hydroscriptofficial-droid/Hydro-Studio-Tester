#pragma once

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace hydro::terminal {

class CanvasError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Canvas {
public:
    static constexpr int kMaxFps = 120;
    static constexpr int kPaletteSize = 256;
    static constexpr int kMaxColorsPerFrame = 121;
    static constexpr std::size_t kMaxCells = 32768;

    struct Cell {
        char glyph{' '};
        std::uint8_t foreground{7};
        std::uint8_t background{0};
        bool operator==(const Cell&) const = default;
    };

    Canvas() = default;
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    ~Canvas() { shutdown(); }

    void create(int width, int height, int fps = 60) {
        validateFps(fps);
        if (width < 1 || height < 1)
            throw CanvasError("canvas dimensions must be positive");
        const auto cells = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
        if (cells > kMaxCells)
            throw CanvasError("canvas exceeds the 32768-cell safety limit");

        width_ = width;
        height_ = height;
        fps_ = fps;
        front_.assign(static_cast<std::size_t>(cells), Cell{});
        back_ = front_;
        created_ = true;
        first_present_ = true;
        frames_ = 0;
        fps_in_window_ = 0;
        measured_fps_ = 0.0;
        fps_window_ = Clock::time_point{};
        next_frame_ = Clock::now();
    }

    void resize(int width, int height) {
        requireCreated();
        validateDimensions(width, height);
        std::vector<Cell> next(static_cast<std::size_t>(width) * height, Cell{});
        const int copy_w = std::min(width, width_);
        const int copy_h = std::min(height, height_);
        for (int y = 0; y < copy_h; ++y)
            for (int x = 0; x < copy_w; ++x)
                next[static_cast<std::size_t>(y) * width + x] = back_[index(x, y)];
        width_ = width;
        height_ = height;
        back_.swap(next);
        front_.assign(back_.size(), Cell{});
        first_present_ = true;
    }

    void setFps(int fps) {
        validateFps(fps);
        fps_ = fps;
        next_frame_ = Clock::now();
    }

    int fps() const noexcept { return fps_; }
    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    bool created() const noexcept { return created_; }

    void beginFrame(int background = 0, int foreground = 7) {
        requireCreated();
        validateColor(background);
        validateColor(foreground);
        std::fill(back_.begin(), back_.end(), Cell{' ', static_cast<std::uint8_t>(foreground), static_cast<std::uint8_t>(background)});
    }

    void pixel(int x, int y, char glyph, int foreground = 7, int background = 0) {
        requireCreated();
        validateColor(foreground);
        validateColor(background);
        if (!inside(x, y)) return;
        back_[index(x, y)] = Cell{sanitizeGlyph(glyph), static_cast<std::uint8_t>(foreground), static_cast<std::uint8_t>(background)};
    }

    void text(int x, int y, const std::string& value, int foreground = 7, int background = 0) {
        requireCreated();
        validateColor(foreground);
        validateColor(background);
        if (y < 0 || y >= height_) return;
        int cursor = x;
        for (unsigned char ch : value) {
            if (cursor >= width_) break;
            if (cursor >= 0 && ch >= 32 && ch != 127)
                back_[index(cursor, y)] = Cell{static_cast<char>(ch), static_cast<std::uint8_t>(foreground), static_cast<std::uint8_t>(background)};
            ++cursor;
        }
    }

    void rect(int x, int y, int width, int height, char glyph = '#', int foreground = 7, int background = 0, bool filled = true) {
        requireCreated();
        validateColor(foreground);
        validateColor(background);
        if (width <= 0 || height <= 0) return;
        const std::int64_t right = static_cast<std::int64_t>(x) + width;
        const std::int64_t bottom = static_cast<std::int64_t>(y) + height;
        const int x0 = std::max(0, x), y0 = std::max(0, y);
        const int x1 = static_cast<int>(std::min<std::int64_t>(width_, right));
        const int y1 = static_cast<int>(std::min<std::int64_t>(height_, bottom));
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) {
                const bool edge = px == x || px == right - 1 || py == y || py == bottom - 1;
                if (filled || edge)
                    pixel(px, py, glyph, foreground, background);
            }
        }
    }

    void line(int x0, int y0, int x1, int y1, char glyph = '#', int foreground = 7, int background = 0) {
        requireCreated();
        validateColor(foreground);
        validateColor(background);
        // Bound work to a safe multiple of the visible canvas, even for hostile coordinates.
        const std::int64_t dx64 = std::llabs(static_cast<long long>(x1) - x0);
        const std::int64_t dy64 = std::llabs(static_cast<long long>(y1) - y0);
        if (dx64 + dy64 > static_cast<std::int64_t>(kMaxCells) * 4)
            throw CanvasError("line is too long");
        int dx = static_cast<int>(dx64), sx = x0 < x1 ? 1 : -1;
        int dy = -static_cast<int>(dy64), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            pixel(x0, y0, glyph, foreground, background);
            if (x0 == x1 && y0 == y1) break;
            const int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }

    // Draw only changed cells; never clear/repaint the entire terminal on each frame.
    double present(std::ostream& out = std::cout) {
        requireCreated();
        enforceFrameColorLimit();
        waitForFrame();

        if (first_present_) {
            out << "\x1b[?25l\x1b[?7l\x1b[2J";
            cursor_hidden_ = true;
            first_present_ = false;
        }

        int active_fg = -1, active_bg = -1;
        for (int y = 0; y < height_; ++y) {
            int x = 0;
            while (x < width_) {
                while (x < width_ && back_[index(x, y)] == front_[index(x, y)]) ++x;
                if (x >= width_) break;
                out << "\x1b[" << (y + 1) << ';' << (x + 1) << 'H';
                while (x < width_ && !(back_[index(x, y)] == front_[index(x, y)])) {
                    const Cell& c = back_[index(x, y)];
                    if (active_fg != c.foreground || active_bg != c.background) {
                        out << "\x1b[38;5;" << static_cast<int>(c.foreground)
                            << ";48;5;" << static_cast<int>(c.background) << 'm';
                        active_fg = c.foreground;
                        active_bg = c.background;
                    }
                    out.put(c.glyph);
                    front_[index(x, y)] = c;
                    ++x;
                }
            }
        }
        out << "\x1b[0m";
        out.flush();

        ++frames_;
        const auto now = Clock::now();
        if (fps_window_ == Clock::time_point{}) fps_window_ = now;
        const auto elapsed = std::chrono::duration<double>(now - fps_window_).count();
        if (elapsed >= 0.5) {
            measured_fps_ = static_cast<double>(fps_in_window_) / elapsed;
            fps_in_window_ = 0;
            fps_window_ = now;
        }
        ++fps_in_window_;
        return measured_fps_;
    }

    double measuredFps() const noexcept { return measured_fps_; }
    std::uint64_t frameCount() const noexcept { return frames_; }

    void shutdown(std::ostream& out = std::cout) noexcept {
        if (cursor_hidden_) {
            out << "\x1b[0m\x1b[?7h\x1b[?25h";
            out.flush();
            cursor_hidden_ = false;
        }
        if (created_) {
            out << "\x1b[0m";
            out.flush();
        }
        created_ = false;
        width_ = height_ = 0;
        front_.clear();
        back_.clear();
    }

private:
    using Clock = std::chrono::steady_clock;
    int width_{0}, height_{0}, fps_{60};
    bool created_{false}, first_present_{true}, cursor_hidden_{false};
    std::vector<Cell> front_, back_;
    std::uint64_t frames_{0};
    std::uint64_t fps_in_window_{0};
    double measured_fps_{0.0};
    Clock::time_point next_frame_{};
    Clock::time_point fps_window_{};

    static void validateFps(int fps) {
        if (fps < 1 || fps > kMaxFps)
            throw CanvasError("FPS must be between 1 and 120");
    }
    static void validateColor(int color) {
        if (color < 0 || color >= kPaletteSize)
            throw CanvasError("color index must be between 0 and 255");
    }
    void validateDimensions(int width, int height) const {
        if (width < 1 || height < 1 || static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) > kMaxCells)
            throw CanvasError("invalid canvas dimensions or cell limit exceeded");
    }
    void requireCreated() const {
        if (!created_) throw CanvasError("canvas is not initialized; call canvas(width, height, fps) first");
    }
    bool inside(int x, int y) const noexcept { return x >= 0 && y >= 0 && x < width_ && y < height_; }
    std::size_t index(int x, int y) const noexcept { return static_cast<std::size_t>(y) * width_ + x; }
    static char sanitizeGlyph(char c) noexcept {
        const unsigned char u = static_cast<unsigned char>(c);
        return (u >= 32 && u != 127) ? c : ' ';
    }
    void enforceFrameColorLimit() const {
        bool used[kPaletteSize]{};
        int count = 0;
        for (const Cell& c : back_) {
            const int colors[2] = {c.foreground, c.background};
            for (int color : colors) {
                if (!used[color]) {
                    used[color] = true;
                    if (++count > kMaxColorsPerFrame)
                        throw CanvasError("frame uses more than 121 distinct colors");
                }
            }
        }
    }
    void waitForFrame() {
        const auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps_));
        const auto now = Clock::now();
        if (next_frame_ == Clock::time_point{}) next_frame_ = now;
        if (now < next_frame_) std::this_thread::sleep_until(next_frame_);
        const auto after = Clock::now();
        next_frame_ += period;
        if (next_frame_ < after) next_frame_ = after;
    }
};

} // namespace hydro::terminal
