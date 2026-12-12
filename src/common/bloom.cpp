// The Bloom setting. The game's glow (its ApplyGlow, 0x159F33) draws the bright things into a 512x256 buffer, blurs
// it between that and a second one, and adds the result to the picture. Off leaves the whole pass out
// (src/game/hooks.cpp); the others choose how many pixels those two buffers get on the PC, through the renderer's
// extension (gpu/ext.h): Original the console's 512x256, High as many as the picture's own scale gives (what the
// port drew before there was a setting), Very High twice that. More pixels: a finer, tighter glow.
#include <algorithm>
#include <atomic>

#include "core/log.h"
#include "gpu/ext.h"
#include "options_row.h"

namespace pon {

std::atomic<uint32_t> g_bloom{kBloomHigh};
std::atomic<uint32_t> g_dof{kDofOriginal};

namespace {
class Bloom : public gpu::Extension {
public:
    bool Settings() override {
        const uint32_t now = g_bloom.load();
        if (now == made_) return false;
        const bool remake = made_ != ~0u && now != kBloomOff && now != shape_;
        made_ = now;
        if (now != kBloomOff) shape_ = now;  // Off draws nothing into them: they stay as they are
        return remake;
    }
    void MakeTarget(const gpu::Surface&, bool depth, uint32_t gw, uint32_t gh, float& scale, DXGI_FORMAT&) override {
        // the glow's two buffers, by their size: the game has no other 256 line colour target
        if (depth || gh != 256 || (gw != 256 && gw != 512)) return;
        const float own = scale;
        if (shape_ == kBloomOriginal) scale = 1.0f;
        else if (shape_ == kBloomVeryHigh) scale = std::min(own * 2.0f, 8192.0f / float(gw));
        LOG_FIRST(8, "bloom: buffer %ux%u drawn at %.0fx%.0f", gw, gh, gw * scale, gh * scale);
    }

private:
    uint32_t made_ = ~0u, shape_ = kBloomHigh;
};
}  // namespace

void InstallBloom() { gpu::SetExtension(std::make_unique<Bloom>()); }

}  // namespace pon
