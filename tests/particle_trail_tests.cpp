#include "ui/particle_trail.h"

#include <cassert>
#include <cstdlib>
#include <iostream>

void check(bool condition, int line)
{
    if (!condition)
    {
        std::cerr << "Particle trail test failed on line " << line << ".\n";
        std::abort();
    }
}

#undef assert
#define assert(condition) check((condition), __LINE__)

namespace
{
void test_disabled_trails_ignore_samples()
{
    ui::ParticleTrailSystem trails;
    const float positions[]{0.0F, 0.0F, 0.0F};
    const std::size_t selection[]{0};

    trails.record(10, positions, 1, selection, 1);

    assert(!trails.enabled());
    assert(trails.trail_count() == 0);
}

void test_selection_filters_invalid_and_duplicate_indices()
{
    ui::ParticleTrailSystem trails;
    trails.set_enabled(true);
    const float positions[4 * 3]{};
    const std::size_t selection[]{2, 1, 2, 7};

    trails.record(1, positions, 4, selection, 4);
    assert(trails.trail_count() == 0);

    trails.record(10, positions, 4, selection, 4);

    assert(trails.trail_count() == 2);
    assert(trails.particle_index(0) == 2);
    assert(trails.particle_index(1) == 1);
    assert(trails.particle_index(2) == 0);
}

void test_selection_is_limited_to_maximum_trails()
{
    ui::ParticleTrailSystem trails;
    trails.set_enabled(true);
    const float positions[10 * 3]{};
    const std::size_t selection[]{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};

    trails.record(10, positions, 10, selection, 10);

    assert(trails.trail_count() == ui::ParticleTrailSystem::maximum_trails);
    assert(trails.particle_index(7) == 7);
}

void test_particle_count_and_selection_changes_reset_trails()
{
    ui::ParticleTrailSystem trails;
    trails.set_enabled(true);
    const float positions[3 * 3]{};
    const std::size_t first_selection[]{0, 1};
    const std::size_t reordered_selection[]{1, 0};

    trails.record(10, positions, 3, first_selection, 2);
    trails.record(20, positions, 3, reordered_selection, 2);
    assert(trails.trail_count() == 2);
    assert(trails.particle_index(0) == 1);
    assert(trails.particle_index(1) == 0);

    trails.sync_particle_count(4);
    assert(trails.trail_count() == 0);
}

void test_null_selection_resets_layout_without_dereferencing()
{
    ui::ParticleTrailSystem trails;
    trails.set_enabled(true);
    const float positions[2 * 3]{};
    const std::size_t selection[]{0};
    trails.record(10, positions, 2, selection, 1);

    trails.record(20, positions, 2, nullptr, 1);

    assert(trails.trail_count() == 0);
}

void test_disabling_clears_trail_layout()
{
    ui::ParticleTrailSystem trails;
    trails.set_enabled(true);
    const float positions[2 * 3]{};
    const std::size_t selection[]{1};
    trails.record(10, positions, 2, selection, 1);
    assert(trails.trail_count() == 1);

    trails.set_enabled(false);

    assert(!trails.enabled());
    assert(trails.trail_count() == 0);
}
}

int main()
{
    test_disabled_trails_ignore_samples();
    test_selection_filters_invalid_and_duplicate_indices();
    test_selection_is_limited_to_maximum_trails();
    test_particle_count_and_selection_changes_reset_trails();
    test_null_selection_resets_layout_without_dereferencing();
    test_disabling_clears_trail_layout();
    std::cout << "All particle trail tests passed.\n";
    return 0;
}
