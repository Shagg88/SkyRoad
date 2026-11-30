// Crimson Skies: the live upscaler built into the game (Shagg 2026-11-06). Real-ESRGAN x4plus-anime (the model Shagg
// picked, job 173), run by ncnn (Tencent, BSD-3) on the graphics card through Vulkan, loaded once on the upscaler's
// thread and kept: each picture then takes a moment instead of a run of the program beside the exe (2-4 s each).
// The model's files are the ones beside the exe (realesrgan\models). Colour by the model; alpha (text strips are mostly
// transparent) by the SDK's sharp cubic 4x. Anything missing: the program beside the exe is used as before.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <vector>

#include <ncnn/gpu.h>
#include <ncnn/net.h>

#include "app/app.h"
#include "core/log.h"
#include "gpu/texture_pack.h"

namespace {
ncnn::Net* g_net = nullptr;
bool g_tried = false;

bool Load() {
    if (g_tried) return g_net != nullptr;
    g_tried = true;
    const std::filesystem::path dir = app::ExeDir() / "realesrgan" / "models";
    const std::filesystem::path param = dir / "realesrgan-x4plus-anime.param", model = dir / "realesrgan-x4plus-anime.bin";
    std::error_code ec;
    if (!std::filesystem::exists(param, ec) || !std::filesystem::exists(model, ec)) {
        LOGW("live upscale: the model is not in %s; the program beside the exe is used", dir.string().c_str());
        return false;
    }
    // job 200: ncnn.dll is delay-loaded (CMakeLists.txt), so the game starts without it; load it here, before the
    // first ncnn call, or a missing DLL would end the game
    if (!LoadLibraryW((app::ExeDir() / "ncnn.dll").wstring().c_str())) {
        LOGR("live upscale: ncnn.dll is not beside the exe; the program beside the exe is used");
        return false;
    }
    if (ncnn::create_gpu_instance() != 0 || ncnn::get_gpu_count() == 0) {
        LOGW("live upscale: ncnn found no Vulkan graphics card; the program beside the exe is used");
        return false;
    }
    auto* net = new ncnn::Net;
    net->opt.use_vulkan_compute = true;
    net->opt.use_fp16_packed = true;
    net->opt.use_fp16_storage = true;
    net->opt.use_fp16_arithmetic = false;
    net->opt.num_threads = 2;
    net->set_vulkan_device(ncnn::get_default_gpu_index());
    if (net->load_param(param.string().c_str()) != 0 || net->load_model(model.string().c_str()) != 0) {
        LOGW("live upscale: the model did not load; the program beside the exe is used");
        delete net;
        return false;
    }
    g_net = net;
    LOGR("live upscale: built-in upscaler ready on %s", ncnn::get_gpu_info(ncnn::get_default_gpu_index()).device_name());
    return true;
}

bool Infer(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, std::vector<uint8_t>& out) {
    if (!Load()) {
        gpu::pack::g_live_infer = nullptr;  // the program beside the exe from now on
        return false;
    }
    ncnn::Mat in = ncnn::Mat::from_pixels(rgba.data(), ncnn::Mat::PIXEL_RGBA2RGB, int(w), int(h));
    const float norm[3] = {1 / 255.0f, 1 / 255.0f, 1 / 255.0f};
    in.substract_mean_normalize(nullptr, norm);
    ncnn::Mat res;
    {
        ncnn::Extractor ex = g_net->create_extractor();
        if (ex.input("data", in) != 0 || ex.extract("output", res) != 0) return false;
    }
    const uint32_t W = w * 4, H = h * 4;
    if (res.w != int(W) || res.h != int(H) || res.c != 3) {
        LOGW("live upscale: the model gave %dx%dx%d for %ux%u", res.w, res.h, res.c, w, h);
        return false;
    }
    // alpha: the SDK's cubic 4x of the whole picture, its alpha kept
    std::vector<uint8_t> cubic;
    gpu::pack::Upscale(rgba, w, h, 4, cubic);
    out.assign(size_t(W) * H * 4, 0);
    for (int c = 0; c < 3; c++) {
        const float* p = res.channel(c);
        for (size_t i = 0; i < size_t(W) * H; i++)
            out[i * 4 + c] = uint8_t(std::clamp(p[i] * 255.0f + 0.5f, 0.0f, 255.0f));
    }
    for (size_t i = 0; i < size_t(W) * H && i * 4 + 3 < cubic.size(); i++) out[i * 4 + 3] = cubic[i * 4 + 3];
    return true;
}

struct Install {
    Install() { gpu::pack::g_live_infer = Infer; }
} g_install;
}  // namespace
