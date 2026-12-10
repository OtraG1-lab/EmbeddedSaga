#pragma once
#include "IFrameSource.hpp"
#include <string>

class VideoFileSource : public IFrameSource {
public:
    explicit VideoFileSource(std::string path, bool loop = true)
        : path_(std::move(path)), loop_(loop) {}

    bool open() override {
        return cap_.open(path_);
    }

    bool readFrame(cv::Mat& outBgrFrame) override {
        if (!cap_.read(outBgrFrame)) {
            if (loop_) {
                cap_.set(cv::CAP_PROP_POS_FRAMES, 0);
                if (!cap_.read(outBgrFrame)) return false;
            } else {
                return false;
            }
        }
        if (outBgrFrame.empty()) return false;
        cv::resize(outBgrFrame, outBgrFrame, cv::Size(640, 480));
        return true;
    }

private:
    std::string path_;
    bool loop_;
    cv::VideoCapture cap_;
};
