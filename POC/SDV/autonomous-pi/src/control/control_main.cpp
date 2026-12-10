 
#include <sdbus-c++/sdbus-c++.h>
#include "PerceptionProxy.h"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <atomic>
#include <mutex>
#include <string>
#include <algorithm>

class MotionController : public sdbus::ProxyInterfaces<org::autonomy::Perception_proxy> {
public:
    MotionController(sdbus::IConnection& connection, sdbus::ServiceName dest, sdbus::ObjectPath path)
        : ProxyInterfaces(connection, std::move(dest), std::move(path)),
          lastMsgTime_(std::chrono::steady_clock::now()),
          lastLaneTime_(std::chrono::steady_clock::now()) {
        registerProxy();
    }
    ~MotionController() { unregisterProxy(); }

    void runControlLoop() {
        std::cout << std::fixed << std::setprecision(3);
        while (true) {
            auto now = std::chrono::steady_clock::now();
            auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastMsgTime_.load()).count();

            if (elapsedMs > 150) {
                integralError_ = 0.0;
                prevError_ = 0.0;
                std::cout << "\r[FAILSAFE] No perception signal for " << elapsedMs
                          << " ms | Steer: 0.000 | Throttle: 0.0%          " << std::flush;
            } else if (obstacleClose_.load()) {
                std::string label;
                {
                    std::lock_guard<std::mutex> lock(labelMutex_);
                    label = obstacleLabel_;
                }
                std::cout << "\r[OBSTACLE_STOP] (" << label << ") | Steer: " << steerCmd_.load()
                          << " | Throttle: 0.0%          " << std::flush;
            } else {
                std::cout << "\r[LANE_FOLLOW] Steer: " << steerCmd_.load()
                          << " | Throttle: 45.0%                         " << std::flush;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20)); // 50 Hz loop
        }
    }

protected:
    void onLaneUpdated(const double& lateral_offset, const double& /*curvature*/, const double& confidence) override {
        auto now = std::chrono::steady_clock::now();
        lastMsgTime_.store(now);

        double dt = std::chrono::duration<double>(now - lastLaneTime_).count();
        lastLaneTime_ = now;
        if (dt <= 0.0 || dt > 0.5) dt = 0.033;

        if (confidence > 0.5) {
            constexpr double kp = 0.85;
            constexpr double ki = 0.02;
            constexpr double kd = 0.12;

            integralError_ = std::clamp(integralError_ + lateral_offset * dt, -0.5, 0.5);
            double derivative = (lateral_offset - prevError_) / dt;
            prevError_ = lateral_offset;

            double pidOut = kp * lateral_offset + ki * integralError_ + kd * derivative;
            steerCmd_.store(std::clamp(pidOut, -1.0, 1.0));
        }
    }

    void onObjectsDetected(const std::vector<sdbus::Struct<int32_t, double, double, double, double, double>>& detections) override {
        lastMsgTime_.store(std::chrono::steady_clock::now());
        bool danger = false;
        std::string detectedName;

        for (const auto& d : detections) {
            int classId = std::get<0>(d);
            double height = std::get<5>(d);
            // Trigger stop if key road object occupies > 22% of vertical frame height
            if ((classId == 0 || classId == 2 || classId == 7 || classId == 11) && height > 0.22) {
                danger = true;
                detectedName = cocoClassName(classId);
                break;
            }
        }

        if (danger) {
            std::lock_guard<std::mutex> lock(labelMutex_);
            obstacleLabel_ = detectedName;
        }
        obstacleClose_.store(danger);
    }

private:
    static std::string cocoClassName(int id) {
        switch (id) {
            case 0:  return "Person";
            case 2:  return "Car";
            case 7:  return "Truck";
            case 11: return "Stop Sign";
            default: return "Object_" + std::to_string(id);
        }
    }

    std::atomic<std::chrono::steady_clock::time_point> lastMsgTime_;
    std::chrono::steady_clock::time_point lastLaneTime_;
    double integralError_{0.0};
    double prevError_{0.0};

    std::atomic<double> steerCmd_{0.0};
    std::atomic<bool> obstacleClose_{false};
    std::mutex labelMutex_;
    std::string obstacleLabel_{"None"};
};

int main() {
    auto connection = sdbus::createSessionBusConnection();
    MotionController controller(
        *connection,
        sdbus::ServiceName{"org.autonomy.Perception"},
        sdbus::ObjectPath{"/org/autonomy/Perception"}
    );
    connection->enterEventLoopAsync();

    std::cout << "[MotionControl] Listening on D-Bus...\n";
    controller.runControlLoop();
    return 0;
}
