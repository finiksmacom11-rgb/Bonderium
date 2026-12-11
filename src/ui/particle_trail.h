#pragma once

#include <cstddef>
#include <cstdint>

namespace ui
{
struct TrailColor
{
    unsigned char red = 255;
    unsigned char green = 255;
    unsigned char blue = 255;
};

// UI-only storage and rendering for particle trails. It deliberately has no
// dependency on simulation::Engine: the UI layer feeds it particle positions
// once per applied simulation step, so trails are never copied together with
// the engine, undo snapshots, or the background worker state.
class ParticleTrailSystem
{
public:
    static constexpr std::size_t maximum_trails = 8;
    static constexpr std::size_t trail_capacity = 300;
    static constexpr std::uint64_t record_stride = 10;

    ParticleTrailSystem() = default;

    // Drops every recorded trail and the tracked particle count.
    void clear() noexcept;

    bool enabled() const noexcept
    {
        return enabled_;
    }
    void set_enabled(bool value) noexcept;

    // Clears trails when the particle count changes, then remembers the new
    // count. Cheap enough to call every frame.
    void sync_particle_count(std::size_t particle_count) noexcept;

    // Record one sample. positions_xyz may be nullptr to skip appending;
    // selection may be nullptr to clear the active trail layout.
    void record(std::uint64_t step, const float* positions_xyz,
        std::size_t particle_count, const std::size_t* selection,
        std::size_t selection_count) noexcept;

    std::size_t trail_count() const noexcept
    {
        return trail_count_;
    }
    std::size_t particle_index(std::size_t trail) const noexcept;

    // Draws every trail as a fading GL_LINE_STRIP. colors may be nullptr.
    void draw(const TrailColor* colors, std::size_t color_count) const;

private:
    struct Trail
    {
        std::size_t particle_index = 0;
        std::size_t head = 0;
        std::size_t count = 0;
        std::uint64_t last_step = 0;
        bool has_last_step = false;
        float points[trail_capacity * 3]{};
    };

    void clear_trails() noexcept;
    void reset_layout(
        const std::size_t* selection, std::size_t selection_count) noexcept;
    void append(Trail& trail, std::uint64_t step,
        const float* position) noexcept;

    Trail trails_[maximum_trails]{};
    std::size_t trail_count_ = 0;
    bool enabled_ = false;
    bool has_particle_count_ = false;
    std::size_t last_particle_count_ = 0;
};
}
