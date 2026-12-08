#pragma once

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <unistd.h>

namespace hydro::draw {

inline std::string jsonEscape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char c : input) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    const char hex[] = "0123456789abcdef";
                    out += "\\u00";
                    out += hex[(c >> 4) & 0x0f];
                    out += hex[c & 0x0f];
                } else out += static_cast<char>(c);
        }
    }
    return out;
}

inline std::string number(double value) {
    if (!std::isfinite(value)) throw std::runtime_error("Draw coordinates must be finite numbers");
    std::ostringstream out;
    out << std::setprecision(10) << value;
    return out.str();
}

inline std::string normalizeColor(std::string value) {
    static const std::unordered_map<std::string, std::string> named = {
        {"black", "#000000"}, {"white", "#ffffff"}, {"red", "#ff3b30"},
        {"green", "#34c759"}, {"blue", "#007aff"}, {"yellow", "#ffcc00"},
        {"cyan", "#00d9ff"}, {"aqua", "#00ffff"}, {"magenta", "#ff00ff"},
        {"purple", "#af52de"}, {"orange", "#ff9500"}, {"pink", "#ff2d55"},
        {"gray", "#8e8e93"}, {"grey", "#8e8e93"},
        {"ฟ้า", "#00d9ff"}, {"แดง", "#ff3b30"}, {"เขียว", "#34c759"},
        {"เหลือง", "#ffcc00"}, {"ขาว", "#ffffff"}, {"ดำ", "#000000"},
        {"ม่วง", "#af52de"}, {"ส้ม", "#ff9500"}
    };
    auto lower = value;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (auto it = named.find(lower); it != named.end()) return it->second;
    if (lower.size() == 4 && lower[0] == '#') {
        std::string expanded = "#";
        for (size_t i = 1; i < 4; ++i) {
            expanded += lower[i];
            expanded += lower[i];
        }
        return expanded;
    }
    if ((lower.size() == 7 || lower.size() == 9) && lower[0] == '#') {
        for (size_t i = 1; i < lower.size(); ++i) {
            if (!std::isxdigit(static_cast<unsigned char>(lower[i])))
                throw std::runtime_error("Invalid color. Use a color name or #RRGGBB");
        }
        return lower;
    }
    throw std::runtime_error("Invalid color '" + value + "'. Use a color name or #RRGGBB");
}

inline std::string ansi256Color(int index) {
    static const char* base[16] = {
        "#000000", "#800000", "#008000", "#808000", "#000080", "#800080", "#008080", "#c0c0c0",
        "#808080", "#ff0000", "#00ff00", "#ffff00", "#0000ff", "#ff00ff", "#00ffff", "#ffffff"
    };
    if (index < 0 || index > 255) throw std::runtime_error("Terminal color index must be between 0 and 255");
    if (index < 16) return base[index];
    if (index >= 232) {
        const int v = 8 + (index - 232) * 10;
        const char* hex = "0123456789abcdef";
        std::string out = "#";
        for (int shift : {4, 0}) { out += hex[(v >> shift) & 0xf]; }
        out += out.substr(1, 2);
        out += out.substr(1, 2);
        return out;
    }
    const int v = index - 16;
    const int r = v / 36, g = (v / 6) % 6, b = v % 6;
    const int levels[6] = {0, 95, 135, 175, 215, 255};
    const char* hex = "0123456789abcdef";
    std::string out = "#";
    for (int channel : {levels[r], levels[g], levels[b]}) {
        out += hex[(channel >> 4) & 0xf];
        out += hex[channel & 0xf];
    }
    return out;
}

class Surface {
public:
    void configure(int width, int height, int fps) {
        if (width < 1 || width > 8192 || height < 1 || height > 8192 ||
            static_cast<int64_t>(width) * static_cast<int64_t>(height) > 16777216LL)
            throw std::runtime_error("Draw canvas size is outside the supported range (max 16,777,216 pixels)");
        setFps(fps);
        width_ = width;
        height_ = height;
        ready_ = true;
        commands_.clear();
        frame_ = 0;
        totalCommands_ = 0;
    }

    void setTitle(const std::string& title) {
        if (title.size() > 256) throw std::runtime_error("Window title exceeds 256 bytes");
        title_ = title;
    }

    void setFps(int fps) {
        if (fps < 1 || fps > 120) throw std::runtime_error("Draw FPS must be between 1 and 120");
        fps_ = fps;
    }

    int fps() const { return fps_; }
    int width() const { return width_; }
    int height() const { return height_; }
    uint64_t frames() const { return frame_; }
    bool ready() const { return ready_; }

    void setColor(const std::string& color) { currentColor_ = normalizeColor(color); }
    void setBackground(const std::string& color) { background_ = normalizeColor(color); }

    void rect(double x, double y, double w, double h, const std::string& color = "") {
        requireReady(); requireSize(w, h);
        add("{\"type\":\"rect\",\"x\":" + number(x) + ",\"y\":" + number(y) +
            ",\"w\":" + number(w) + ",\"h\":" + number(h) + ",\"color\":\"" +
            (color.empty() ? currentColor_ : normalizeColor(color)) + "\"}");
    }

    void circle(double x, double y, double radius, const std::string& color = "") {
        requireReady();
        if (!(radius > 0.0) || radius > 16384.0) throw std::runtime_error("Circle radius must be between 0 and 16384");
        add("{\"type\":\"circle\",\"x\":" + number(x) + ",\"y\":" + number(y) +
            ",\"r\":" + number(radius) + ",\"color\":\"" +
            (color.empty() ? currentColor_ : normalizeColor(color)) + "\"}");
    }

    void line(double x1, double y1, double x2, double y2,
              const std::string& color = "", double thickness = 2.0) {
        requireReady();
        if (!(thickness > 0.0) || thickness > 256.0) throw std::runtime_error("Line thickness must be between 0 and 256");
        add("{\"type\":\"line\",\"x1\":" + number(x1) + ",\"y1\":" + number(y1) +
            ",\"x2\":" + number(x2) + ",\"y2\":" + number(y2) +
            ",\"thickness\":" + number(thickness) + ",\"color\":\"" +
            (color.empty() ? currentColor_ : normalizeColor(color)) + "\"}");
    }

    void pixel(double x, double y, const std::string& color = "") {
        requireReady();
        add("{\"type\":\"pixel\",\"x\":" + number(x) + ",\"y\":" + number(y) +
            ",\"color\":\"" + (color.empty() ? currentColor_ : normalizeColor(color)) + "\"}");
    }

    void text(double x, double y, const std::string& value,
              const std::string& color = "", int size = 24) {
        requireReady();
        if (value.size() > 4096) throw std::runtime_error("Draw text exceeds 4096 bytes");
        if (size < 1 || size > 512) throw std::runtime_error("Text size must be between 1 and 512");
        add("{\"type\":\"text\",\"x\":" + number(x) + ",\"y\":" + number(y) +
            ",\"size\":" + std::to_string(size) + ",\"value\":\"" + jsonEscape(value) +
            "\",\"color\":\"" + (color.empty() ? currentColor_ : normalizeColor(color)) + "\"}");
    }

    uint64_t present() {
        requireReady();
        if (commands_.size() > 50000) throw std::runtime_error("A Draw frame cannot contain more than 50,000 shapes");
        if (frame_ >= 10000) throw std::runtime_error("Draw animation reached the 10,000 frame safety limit");
        ++frame_;
        if (::isatty(STDOUT_FILENO)) {
            std::cout << "[Hydro Draw] Frame " << frame_ << " (" << width_ << "x" << height_
                      << " @ " << fps_ << " FPS)\n" << std::flush;
        } else {
            std::cout << "@@HYDRO_DRAW_FRAME@@{\"width\":" << width_
                      << ",\"height\":" << height_ << ",\"fps\":" << fps_
                      << ",\"index\":" << frame_ << ",\"title\":\"" << jsonEscape(title_)
                      << "\",\"background\":\"" << background_ << "\",\"commands\":[";
            for (size_t i = 0; i < commands_.size(); ++i) {
                if (i) std::cout << ',';
                std::cout << commands_[i];
            }
            std::cout << "]}\n" << std::flush;
        }
        commands_.clear();
        return frame_;
    }

    void stop() { ready_ = false; commands_.clear(); }

private:
    bool ready_ = false;
    int width_ = 800;
    int height_ = 600;
    int fps_ = 60;
    uint64_t frame_ = 0;
    std::string title_ = "Hydro Draw";
    std::string background_ = "#080d1c";
    std::string currentColor_ = "#00d9ff";
    std::vector<std::string> commands_;
    uint64_t totalCommands_ = 0;

    void requireReady() const {
        if (!ready_) throw std::runtime_error("Call canvas(width, height, fps) before drawing");
    }
    void requireSize(double w, double h) const {
        if (!std::isfinite(w) || !std::isfinite(h) || w <= 0.0 || h <= 0.0 || w > 16384.0 || h > 16384.0)
            throw std::runtime_error("Shape width and height must be between 0 and 16384");
    }
    void add(std::string command) {
        if (commands_.size() >= 50000) throw std::runtime_error("A Draw frame cannot contain more than 50,000 shapes");
        if (totalCommands_ >= 100000) throw std::runtime_error("Draw animation reached the 100,000 shape safety limit");
        commands_.push_back(std::move(command));
        ++totalCommands_;
    }
};

} // namespace hydro::draw
