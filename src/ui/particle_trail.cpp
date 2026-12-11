#include "particle_trail.h"

#include <windows.h>
#include <GL/gl.h>

#include <algorithm>

namespace ui
{
namespace
{
constexpr unsigned char newest_alpha = 200;
}

void ParticleTrailSystem::clear() noexcept
{
    clear_trails();
    has_particle_count_ = false;
    last_particle_count_ = 0;
}

void ParticleTrailSystem::clear_trails() noexcept
{
    for (Trail& trail : trails_)
    {
        trail = Trail{};
    }
    trail_count_ = 0;
}

void ParticleTrailSystem::set_enabled(bool value) noexcept
{
    if (enabled_ == value)
    {
        return;
    }
    enabled_ = value;
    if (!enabled_)
    {
        clear();
    }
}

void ParticleTrailSystem::sync_particle_count(
    std::size_t particle_count) noexcept
{
    if (has_particle_count_ && particle_count != last_particle_count_)
    {
        clear_trails();
    }
    has_particle_count_ = true;
    last_particle_count_ = particle_count;
}

std::size_t ParticleTrailSystem::particle_index(
    std::size_t trail) const noexcept
{
    return trail < trail_count_ ? trails_[trail].particle_index : 0;
}

void ParticleTrailSystem::reset_layout(
    const std::size_t* selection, std::size_t selection_count) noexcept
{
    clear_trails();
    if (!enabled_ || selection == nullptr)
    {
        return;
    }
    for (std::size_t i = 0;
        i < selection_count && trail_count_ < maximum_trails; ++i)
    {
        const std::size_t index = selection[i];
        bool duplicate = false;
        for (std::size_t j = 0; j < trail_count_; ++j)
        {
            if (trails_[j].particle_index == index)
            {
                duplicate = true;
                break;
            }
        }
        if (duplicate)
        {
            continue;
        }
        Trail& trail = trails_[trail_count_];
        trail = Trail{};
        trail.particle_index = index;
        ++trail_count_;
    }
}

void ParticleTrailSystem::append(Trail& trail, std::uint64_t step,
    const float* position) noexcept
{
    if (position == nullptr)
    {
        return;
    }
    if (trail.has_last_step && trail.last_step == step)
    {
        return;
    }
    const std::size_t slot = trail.head;
    trail.points[slot * 3 + 0] = position[0];
    trail.points[slot * 3 + 1] = position[1];
    trail.points[slot * 3 + 2] = position[2];
    trail.head = (slot + 1) % trail_capacity;
    if (trail.count < trail_capacity)
    {
        ++trail.count;
    }
    trail.last_step = step;
    trail.has_last_step = true;
}

void ParticleTrailSystem::record(std::uint64_t step,
    const float* positions_xyz, std::size_t particle_count,
    const std::size_t* selection, std::size_t selection_count) noexcept
{
    if (!enabled_)
    {
        return;
    }

    sync_particle_count(particle_count);

    if (positions_xyz == nullptr)
    {
        return;
    }
    if (step % record_stride != 0)
    {
        return;
    }

    std::size_t wanted[maximum_trails]{};
    std::size_t wanted_count = 0;
    for (std::size_t i = 0;
        selection != nullptr && i < selection_count &&
            wanted_count < maximum_trails; ++i)
    {
        const std::size_t index = selection[i];
        if (index >= particle_count)
        {
            continue;
        }
        bool duplicate = false;
        for (std::size_t j = 0; j < wanted_count; ++j)
        {
            if (wanted[j] == index)
            {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
        {
            wanted[wanted_count] = index;
            ++wanted_count;
        }
    }

    bool layout_matches = wanted_count == trail_count_;
    if (layout_matches)
    {
        for (std::size_t j = 0; j < trail_count_; ++j)
        {
            if (trails_[j].particle_index != wanted[j])
            {
                layout_matches = false;
                break;
            }
        }
    }
    if (!layout_matches)
    {
        reset_layout(wanted, wanted_count);
    }

    for (std::size_t j = 0; j < trail_count_; ++j)
    {
        const std::size_t index = trails_[j].particle_index;
        if (index >= particle_count)
        {
            continue;
        }
        append(trails_[j], step, positions_xyz + index * 3);
    }
}

void ParticleTrailSystem::draw(
    const TrailColor* colors, std::size_t color_count) const
{
    if (!enabled_ || trail_count_ == 0)
    {
        return;
    }

    const GLboolean lighting_enabled = glIsEnabled(GL_LIGHTING);
    const GLboolean blend_enabled = glIsEnabled(GL_BLEND);
    GLboolean depth_mask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_mask);
    GLfloat line_width = 1.0F;
    glGetFloatv(GL_LINE_WIDTH, &line_width);
    GLint blend_source = GL_ONE;
    GLint blend_destination = GL_ZERO;
    glGetIntegerv(GL_BLEND_SRC, &blend_source);
    glGetIntegerv(GL_BLEND_DST, &blend_destination);
    GLfloat current_color[4]{};
    glGetFloatv(GL_CURRENT_COLOR, current_color);

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glLineWidth(3.5F);

    for (std::size_t t = 0; t < trail_count_; ++t)
    {
        const Trail& trail = trails_[t];
        if (trail.count == 0)
        {
            continue;
        }
        const TrailColor color = colors != nullptr && t < color_count
            ? colors[t] : TrailColor{};

        glBegin(GL_LINE_STRIP);
        for (std::size_t k = 0; k < trail.count; ++k)
        {
            const std::size_t offset =
                (trail.head + trail_capacity - trail.count + k) %
                trail_capacity;
            const unsigned char alpha = trail.count > 1
                ? static_cast<unsigned char>(
                    (k * newest_alpha) / (trail.count - 1))
                : newest_alpha;
            glColor4ub(color.red, color.green, color.blue, alpha);
            const float* point = &trail.points[offset * 3];
            glVertex3f(point[0], point[1], point[2]);
        }
        glEnd();
    }

    glLineWidth(line_width);
    glDepthMask(depth_mask);
    glBlendFunc(
        static_cast<GLenum>(blend_source),
        static_cast<GLenum>(blend_destination));
    if (blend_enabled)
    {
        glEnable(GL_BLEND);
    }
    else
    {
        glDisable(GL_BLEND);
    }
    if (lighting_enabled)
    {
        glEnable(GL_LIGHTING);
    }
    else
    {
        glDisable(GL_LIGHTING);
    }
    glColor4fv(current_color);
}
}
