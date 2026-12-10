 
#include <sdbus-c++/sdbus-c++.h>
#include "PerceptionAdaptor.h"
#include "VideoFileSource.hpp"
#include "LaneTracker.hpp"
#include "ObjectDetector.hpp"
#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <cstdlib>

class PerceptionService : public sdbus::AdaptorInterfaces<org::autonomy::Perception_adaptor> {
public:
    PerceptionService(sdbus::IConnection& connection, sdbus::ObjectPath objectPath)
        : AdaptorInterfaces(connection, std::move(objectPath)) {
        registerAdaptor();
    }
    ~PerceptionService() { unregisterAdaptor(); }

    bool isActive() const { return active_.load(); }

    void publishLane(const LaneResult& lane) {
        emitLaneUpdated(lane.lateralOffset, lane.curvature, lane.confidence);
    }

    void publishObjects(const std::vector<Detection>& dets) {
        std::vector<sdbus::Struct<int32_t, double, double, double, double, double>> payload;
        payload.reserve(dets.size());
        for (const auto& d : dets) {
            payload.emplace_back(d.classId, d.confidence, d.x, d.y, d.w, d.h);
        }
        emitObjectsDetected(payload);
    }

protected:
    bool SetPipelineState(const bool& active) override {
        active_.store(active);
        std::cout << "[Perception] Pipeline state set to: " << (active ? "ACTIVE" : "PAUSED") << "\n";
        return true;
    }

private:
    std::atomic<bool> active_{true};
};

int main(int argc, char** argv) {
    std::string home = std::getenv("HOME");
    std::string videoPath = (argc > 1) ? argv[1] : (home + "/autonomous-pi/videos/road_test.mp4");
    std::string paramPath = home + "/autonomous-pi/models/yolov8n.param";
    std::string binPath   = home + "/autonomous-pi/models/yolov8n.bin";

    auto connection = sdbus::createSessionBusConnection(sdbus::ServiceName{"org.autonomy.Perception"});
    PerceptionService service(*connection, sdbus::ObjectPath{"/org/autonomy/Perception"});
    connection->enterEventLoopAsync();

    VideoFileSource camera(videoPath, true);
    if (!camera.open()) {
        std::cerr << "Failed to open video: " << videoPath << "\n";
        return 1;
    }

    LaneTracker laneTracker;
    ObjectDetector detector;
    if (!detector.load(paramPath, binPath)) {
        std::cerr << "Failed to load ncnn model files.\n";
        return 1;
    }

    // Shared state between fast 30Hz lane loop and async AI inference thread
    std::mutex frameMutex;
    cv::Mat sharedFrame;
    bool hasNewFrame = false;

    std::mutex detMutex;
    std::vector<Detection> latestDetections;
    std::atomic<bool> running{true};

    std::thread aiWorker([&]() {
        cv::Mat localFrame, dummyOverlay;
        while (running.load()) {
            if (!service.isActive()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            {
                std::unique_lock<std::mutex> lock(frameMutex);
                if (!hasNewFrame) {
                    lock.unlock();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    continue;
                }
                sharedFrame.copyTo(localFrame);
                hasNewFrame = false;
            }

            dummyOverlay = localFrame.clone();
            auto objects = detector.detect(localFrame, dummyOverlay, 0.35f);
            service.publishObjects(objects);

            {
                std::lock_guard<std::mutex> lock(detMutex);
                latestDetections = std::move(objects);
            }
        }
    });

    std::cout << "[Perception] Multi-threaded streaming from: " << videoPath << "\n";
    cv::Mat frame;
    while (camera.readFrame(frame)) {
        if (!service.isActive()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }

        // Hand off latest frame to AI thread without blocking
        {
            std::lock_guard<std::mutex> lock(frameMutex);
            frame.copyTo(sharedFrame);
            hasNewFrame = true;
        }

        // Run fast OpenCV lane tracking at 30 Hz
        cv::Mat overlay = frame.clone();
        auto lane = laneTracker.process(frame, overlay);
        service.publishLane(lane);

        // Draw most recent AI boxes on the debug frame
        {
            std::lock_guard<std::mutex> lock(detMutex);
            for (const auto& d : latestDetections) {
                cv::Rect box(
                    static_cast<int>(d.x * overlay.cols),
                    static_cast<int>(d.y * overlay.rows),
                    static_cast<int>(d.w * overlay.cols),
                    static_cast<int>(d.h * overlay.rows)
                );
                cv::rectangle(overlay, box, {0, 255, 0}, 2);
                cv::putText(overlay, "ID:" + std::to_string(d.classId),
                            {box.x, std::max(15, box.y - 5)},
                            cv::FONT_HERSHEY_SIMPLEX, 0.5, {0, 255, 0}, 1);
            }
        }

        cv::imwrite(home + "/autonomous-pi/latest_debug.jpg", overlay);
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }

    running.store(false);
    if (aiWorker.joinable()) aiWorker.join();
    return 0;
}