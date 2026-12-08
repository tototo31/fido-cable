#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace platform::camera {

struct CameraInfo {
    std::string name{"camera"};
    int width{320};
    int height{150};
    bool mock{false};
};

bool find_mipi_csi_camera(CameraInfo& camera, std::string& error);

class PreviewSession {
public:
    PreviewSession();
    ~PreviewSession();

    PreviewSession(const PreviewSession&) = delete;
    PreviewSession& operator=(const PreviewSession&) = delete;

    bool start(const CameraInfo& camera, std::string& error);
    bool running() const;
    bool copy_frame_rgb565(std::vector<uint16_t>& frame, int& width, int& height) const;
    // Returns true once when a FIDO:/ QR payload is decoded from the stream.
    bool take_decoded_qr(std::string& uri);
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace platform::camera
