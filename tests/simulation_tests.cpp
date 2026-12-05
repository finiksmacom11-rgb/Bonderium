#include "simulation.h"

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <condition_variable>

void check(bool condition, int line)
{
    if (!condition)
    {
        std::cerr << "Simulation test failed on line " << line << ".\n";
        std::abort();
    }
}

#undef assert
#define assert(condition) check((condition), __LINE__)

namespace
{
constexpr double tolerance = 1e-5;

bool near(double left, double right, double epsilon = tolerance)
{
    return std::abs(left - right) <= epsilon;
}

void set_neutral_lj(simulation::Engine& engine, std::size_t index)
{
    assert(engine.set_particle_properties(index, 1.0, 0.0, 1.0, 0.0, false));
}

void test_lennard_jones_equilibrium()
{
    simulation::Engine engine;
    engine.config().cutoff = 2.0;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle(
        {std::pow(2.0, 1.0 / 6.0), 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 1.0, false));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 1.0, false));

    std::string error;
    assert(engine.step(error));
    assert(near(engine.particles()[first].force.x, 0.0));
    assert(near(engine.metrics().potential_energy, -961.0 / 1024.0));
}

void test_lennard_jones_cutoff_is_energy_shifted()
{
    simulation::Engine engine;
    engine.config().cutoff = 2.5;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({1.5, 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 1.0, true));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 1.0, true));

    std::string error;
    assert(engine.refresh_state(error));
    const double force = engine.particles()[first].force.x;
    constexpr double difference_step = 1e-5;
    assert(engine.set_position(second, {1.5 + difference_step, 0.0, 0.0}));
    assert(engine.refresh_state(error));
    const double positive_energy = engine.metrics().potential_energy;
    assert(engine.set_position(second, {1.5 - difference_step, 0.0, 0.0}));
    assert(engine.refresh_state(error));
    const double negative_energy = engine.metrics().potential_energy;
    const double energy_gradient =
        (positive_energy - negative_energy) / (2.0 * difference_step);
    assert(near(force, energy_gradient, 1e-4));

    assert(engine.set_position(second, {2.5 - 1e-6, 0.0, 0.0}));
    assert(engine.refresh_state(error));
    assert(std::abs(engine.metrics().potential_energy) < 1e-5);
    assert(engine.set_position(second, {2.5, 0.0, 0.0}));
    assert(engine.refresh_state(error));
    assert(near(engine.metrics().potential_energy, 0.0, 1e-12));
    assert(engine.set_position(second, {2.5 + 1e-6, 0.0, 0.0}));
    assert(engine.refresh_state(error));
    assert(near(engine.metrics().potential_energy, 0.0, 1e-12));
}

void configure_periodic_box(simulation::Engine& engine, double cutoff = 2.5)
{
    engine.config().boundary_mode = simulation::BoundaryMode::periodic;
    engine.config().boundary_min = 0.0;
    engine.config().boundary_max = 10.0;
    engine.config().cutoff = cutoff;
}

void test_periodic_pair_interaction_uses_minimum_image()
{
    simulation::Engine engine;
    configure_periodic_box(engine);
    const std::size_t first = engine.add_particle({0.5, 5.0, 5.0});
    const std::size_t second = engine.add_particle({9.5, 5.0, 5.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 1.0, true));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 1.0, true));

    std::string error;
    assert(engine.refresh_state(error));
    const double ratio = 1.0 / 2.5;
    const double cutoff_energy =
        4.0 * (std::pow(ratio, 12.0) - std::pow(ratio, 6.0));
    assert(engine.metrics().neighbor_pairs == 1);
    assert(near(engine.metrics().potential_energy, -cutoff_energy, 1e-12));
    assert(near(engine.particles()[first].force.x, 24.0));
    assert(near(engine.metrics().configurational_virial, 24.0));
    assert(engine.metrics().pressure_available);
    assert(near(engine.metrics().pressure, 0.008));
}

void test_periodic_positions_wrap_and_neighbor_cache_uses_short_path()
{
    simulation::Engine engine;
    configure_periodic_box(engine, 1.0);
    engine.config().neighbor_skin = 1.0;
    engine.config().time_step = 0.01;
    const std::size_t moving = engine.add_particle({9.9, 5.0, 5.0});
    const std::size_t distant = engine.add_particle({5.0, 5.0, 5.0});
    assert(engine.set_particle_properties(moving, 1.0, 0.0, 0.1, 0.0, false));
    assert(engine.set_particle_properties(distant, 1.0, 0.0, 0.1, 0.0, true));
    assert(engine.set_velocity(moving, {20.0, 0.0, 0.0}));

    std::string error;
    assert(engine.refresh_state(error));
    const std::uint64_t initial_rebuilds = engine.metrics().neighbor_rebuilds;
    assert(engine.set_position(moving, {0.1, 5.0, 5.0}));
    assert(engine.refresh_state(error));
    assert(engine.metrics().neighbor_rebuilds == initial_rebuilds);
    assert(engine.step(error));
    assert(near(engine.particles()[moving].position.x, 0.3));
}

void test_periodic_neighbor_cells_deduplicate_wrapped_cells()
{
    simulation::Engine engine;
    configure_periodic_box(engine, 4.5);
    engine.config().neighbor_skin = 0.0;
    const std::size_t first = engine.add_particle({1.0, 5.0, 5.0});
    const std::size_t second = engine.add_particle({9.0, 5.0, 5.0});
    set_neutral_lj(engine, first);
    set_neutral_lj(engine, second);

    std::string error;
    assert(engine.refresh_state(error));
    assert(engine.metrics().neighbor_pairs == 1);
}

void test_periodic_neighbor_grid_matches_minimum_image_pairs()
{
    simulation::Engine engine;
    configure_periodic_box(engine, 1.0);
    engine.config().neighbor_skin = 0.05;
    const double coordinates[]{0.5, 9.5};
    for (const double z : coordinates)
    {
        for (const double y : coordinates)
        {
            for (const double x : coordinates)
            {
                const std::size_t index =
                    engine.add_particle({x, y, z});
                set_neutral_lj(engine, index);
            }
        }
    }

    std::size_t expected_pairs = 0;
    const auto& particles = engine.particles();
    constexpr double box_length = 10.0;
    constexpr double search_radius =
        1.122462048309373 + 0.05;
    for (std::size_t first = 0; first < particles.size(); ++first)
    {
        for (std::size_t second = first + 1; second < particles.size(); ++second)
        {
            double dx = particles[first].position.x -
                particles[second].position.x;
            double dy = particles[first].position.y -
                particles[second].position.y;
            double dz = particles[first].position.z -
                particles[second].position.z;
            dx -= box_length * std::round(dx / box_length);
            dy -= box_length * std::round(dy / box_length);
            dz -= box_length * std::round(dz / box_length);
            if (dx * dx + dy * dy + dz * dz <=
                search_radius * search_radius)
            {
                ++expected_pairs;
            }
        }
    }

    std::string error;
    assert(engine.refresh_state(error));
    assert(engine.metrics().neighbor_pairs == expected_pairs);
    assert(expected_pairs == 12);
}

void test_periodic_bonds_use_minimum_image()
{
    simulation::Engine engine;
    configure_periodic_box(engine);
    const std::size_t first = engine.add_particle({0.2, 5.0, 5.0});
    const std::size_t second = engine.add_particle({9.8, 5.0, 5.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 0.0, true));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 0.0, true));

    std::string error;
    assert(engine.add_bond({first, second, 1.0, 10.0}, error, false));
    assert(engine.refresh_state(error));
    assert(near(engine.metrics().potential_energy, 1.8));
}

void test_periodic_mode_rejects_unsupported_model_combinations()
{
    simulation::Engine too_small;
    configure_periodic_box(too_small, 5.1);
    std::string error;
    assert(!too_small.refresh_state(error));
    assert(error.find("twice as large") != std::string::npos);

    simulation::Engine charged;
    configure_periodic_box(charged);
    const std::size_t ion = charged.add_particle({1.0, 1.0, 1.0});
    assert(charged.set_particle_properties(ion, 1.0, 1.0, 1.0, 0.0, false));
    error.clear();
    assert(!charged.refresh_state(error));
    assert(error.find("Ewald") != std::string::npos);

    simulation::Engine gravity;
    configure_periodic_box(gravity);
    gravity.config().gravity_z = -1.0;
    error.clear();
    assert(!gravity.refresh_state(error));
    assert(error.find("gravity") != std::string::npos);

    simulation::Engine walled;
    configure_periodic_box(walled);
    assert(walled.add_wall(
        {{0.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, false}, error));
    error.clear();
    assert(!walled.refresh_state(error));
    assert(error.find("walls") != std::string::npos);
}

double nve_maximum_energy_error(double time_step, std::size_t steps)
{
    simulation::Engine engine;
    configure_periodic_box(engine);
    engine.config().time_step = time_step;
    const std::size_t first = engine.add_particle({4.25, 5.0, 5.0});
    const std::size_t second = engine.add_particle({5.75, 5.0, 5.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 1.0, false));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 1.0, false));
    assert(engine.set_velocity(first, {-0.1, 0.0, 0.0}));
    assert(engine.set_velocity(second, {0.1, 0.0, 0.0}));

    std::string error;
    assert(engine.refresh_state(error));
    const double initial_energy = engine.metrics().total_energy;
    double maximum_error = 0.0;
    bool entered_lj_repulsive_region = false;
    for (std::size_t step = 0; step < steps; ++step)
    {
        assert(engine.step(error));
        const double separation = std::abs(
            engine.particles()[second].position.x -
            engine.particles()[first].position.x);
        entered_lj_repulsive_region =
            entered_lj_repulsive_region || separation < 1.122462048309373;
        const double energy_error =
            std::abs(engine.metrics().total_energy - initial_energy);
        if (energy_error > maximum_error)
        {
            maximum_error = energy_error;
        }
    }
    assert(entered_lj_repulsive_region);
    return maximum_error;
}

void test_nve_energy_drift_decreases_with_time_step()
{
    const double coarse_error = nve_maximum_energy_error(0.002, 500);
    const double fine_error = nve_maximum_energy_error(0.001, 1000);
    assert(fine_error < coarse_error);
    assert(fine_error < 1e-4);
}

void test_large_particle_contact_expands_neighbor_search()
{
    simulation::Engine engine;
    engine.config().cutoff = 0.5;
    const double contact = 2.0 * std::pow(2.0, 1.0 / 6.0);
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({contact, 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 2.0, 1.0, false));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 2.0, 1.0, false));

    std::string error;
    assert(engine.step(error));
    assert(engine.metrics().neighbor_pairs == 1);
    assert(near(engine.metrics().potential_energy, 0.0));
}

void test_coulomb_force_and_energy()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({-1.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({1.0, 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 1.0, 1.0, 0.0, false));
    assert(engine.set_particle_properties(second, 1.0, 1.0, 1.0, 0.0, false));

    std::string error;
    assert(engine.step(error));
    assert(engine.particles()[first].force.x < 0.0);
    assert(near(engine.metrics().potential_energy, 0.5));
}

void test_coulomb_remains_long_range_and_tracks_charge_changes()
{
    simulation::Engine engine;
    engine.config().cutoff = 1.0;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({2.0, 0.0, 0.0});
    const std::size_t third = engine.add_particle({4.0, 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 1.0, 1.0, 0.0, true));
    assert(engine.set_particle_properties(second, 1.0, 1.0, 1.0, 0.0, true));
    assert(engine.set_particle_properties(third, 1.0, 0.0, 1.0, 0.0, true));

    std::string error;
    assert(engine.step(error));
    assert(near(engine.particles()[first].force.x, -0.25));
    assert(near(engine.metrics().potential_energy, 0.5));

    assert(engine.set_charge(third, 1.0));
    assert(engine.step(error));
    assert(near(engine.particles()[first].force.x, -0.3125));
    assert(near(engine.metrics().potential_energy, 0.5 + 0.25 + 0.5));

    assert(engine.set_particle_properties(third, 1.0, 0.0, 1.0, 0.0, true));
    assert(engine.step(error));
    assert(near(engine.particles()[first].force.x, -0.25));
}

void test_neighbor_cache_and_invalidation()
{
    simulation::Engine engine;
    engine.config().cutoff = 1.0;
    engine.config().neighbor_skin = 0.4;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({2.0, 0.0, 0.0});
    set_neutral_lj(engine, first);
    set_neutral_lj(engine, second);

    std::string error;
    assert(engine.step(error));
    assert(engine.metrics().neighbor_rebuilds == 1);
    assert(engine.metrics().neighbor_pairs == 0);
    assert(engine.set_position(second, {1.1, 0.0, 0.0}));
    assert(engine.step(error));
    assert(engine.metrics().neighbor_rebuilds == 2);
    assert(engine.metrics().neighbor_pairs == 1);

    assert(engine.set_position(second, {1.2, 0.0, 0.0}));
    assert(engine.step(error));
    assert(engine.metrics().neighbor_rebuilds == 2);
    engine.config().cutoff = 0.8;
    assert(engine.step(error));
    assert(engine.metrics().neighbor_rebuilds == 3);
}

void test_spatial_neighbor_grid_matches_brute_force()
{
    simulation::Engine engine;
    engine.config().cutoff = 1.0;
    engine.config().neighbor_skin = 0.2;
    constexpr int side = 8;
    constexpr double spacing = 0.65;
    constexpr double search_radius = 1.2;
    for (int z = 0; z < side; ++z)
    {
        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                const std::size_t index = engine.add_particle({
                    (x - side / 2) * spacing,
                    (y - side / 2) * spacing,
                    (z - side / 2) * spacing});
                assert(engine.set_particle_properties(
                    index, 1.0, 0.0, 0.1, 0.0, false));
            }
        }
    }

    std::size_t expected_pairs = 0;
    const std::vector<simulation::Particle>& particles = engine.particles();
    for (std::size_t first = 0; first < particles.size(); ++first)
    {
        for (std::size_t second = first + 1; second < particles.size(); ++second)
        {
            const double dx = particles[first].position.x -
                particles[second].position.x;
            const double dy = particles[first].position.y -
                particles[second].position.y;
            const double dz = particles[first].position.z -
                particles[second].position.z;
            if (dx * dx + dy * dy + dz * dz <=
                search_radius * search_radius)
            {
                ++expected_pairs;
            }
        }
    }

    std::string error;
    assert(engine.step(error));
    assert(engine.metrics().neighbor_pairs == expected_pairs);
}

void test_harmonic_bond()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({2.0, 0.0, 0.0});
    std::string error;
    assert(engine.add_bond({first, second, 1.0, 10.0}, error));
    assert(engine.step(error));
    assert(engine.particles()[first].velocity.x > 0.0);
    assert(engine.metrics().potential_energy > 0.0);
}

void test_external_force_changes_velocity_without_teleporting()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle = engine.add_particle({1.0, 2.0, 3.0});
    set_neutral_lj(engine, particle);

    std::string error;
    assert(engine.step(error));
    assert(engine.set_external_force(particle, {4.0, 0.0, 0.0}));
    assert(engine.step(error));
    const simulation::Particle& accelerated = engine.particles()[particle];
    assert(near(accelerated.position.x, 1.0002));
    assert(near(accelerated.position.y, 2.0));
    assert(near(accelerated.position.z, 3.0));
    assert(near(accelerated.velocity.x, 0.04));

    assert(engine.set_external_force(particle, {}));
    assert(engine.step(error));
    assert(near(engine.particles()[particle].velocity.x, 0.04));
}

void test_persistent_and_transient_forces_are_independent()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle = engine.add_particle({0.0, 0.0, 0.0});
    assert(engine.set_particle_properties(particle, 1.0, 0.0, 0.5, 0.0, false));
    assert(engine.set_external_force(particle, {1.0, 0.0, 0.0}));
    assert(engine.set_transient_force(particle, {0.0, 2.0, 0.0}));

    std::string error;
    assert(engine.step(error));
    assert(engine.set_transient_force(particle, {}));
    assert(engine.step(error));
    assert(engine.particles()[particle].force.x == 1.0);
    assert(engine.particles()[particle].force.y == 0.0);
    assert(engine.particles()[particle].external_force.x == 1.0);
    assert(engine.particles()[particle].transient_force.x == 0.0);
}

void test_particle_removal_reindexes_bonds_and_angles()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t center = engine.add_particle({1.0, 0.0, 0.0});
    const std::size_t third = engine.add_particle({1.0, 1.0, 0.0});
    const std::size_t isolated = engine.add_particle({4.0, 0.0, 0.0});
    std::string error;
    assert(engine.add_bond({first, center, 1.0, 1.0}, error));
    assert(engine.add_bond({center, third, 1.0, 1.0}, error));
    assert(engine.angles().size() == 1);
    assert(engine.remove_particles({0, 0}));
    assert(engine.particles().size() == 3);
    assert(engine.bonds().size() == 1);
    assert(engine.bonds()[0].first == 0);
    assert(engine.bonds()[0].second == 1);
    assert(engine.angles().empty());
    assert(engine.particles()[2].position.x == 4.0);
    assert(!engine.remove_particles({isolated}));

    assert(engine.add_wall({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, false},
        error));
    engine.clear_walls();
    assert(engine.walls().empty());
}

void test_overlapping_particles_are_resolved_without_penetration()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({0.5, 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 0.0, true));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 0.0, false));
    assert(engine.set_velocity(second, {-1.0, 0.0, 0.0}));

    std::string error;
    assert(engine.step(error));
    const simulation::Vec3 displacement{
        engine.particles()[1].position.x - engine.particles()[0].position.x,
        engine.particles()[1].position.y - engine.particles()[0].position.y,
        engine.particles()[1].position.z - engine.particles()[0].position.z};
    assert(std::sqrt(displacement.x * displacement.x +
        displacement.y * displacement.y + displacement.z * displacement.z) >=
        std::pow(2.0, 1.0 / 6.0) - tolerance);
    assert(engine.particles()[1].velocity.x > 0.0);
}

void test_fast_lennard_jones_particles_do_not_tunnel_through_each_other()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t fixed = engine.add_particle({-1.0, 0.0, 0.0});
    const std::size_t moving = engine.add_particle({1.0, 0.0, 0.0});
    assert(engine.set_particle_properties(fixed, 1.0, 0.0, 1.0, 1.0, true));
    assert(engine.set_particle_properties(moving, 1.0, 0.0, 1.0, 1.0, false));
    assert(engine.set_velocity(moving, {-500.0, 0.0, 0.0}));

    std::string error;
    assert(engine.step(error));
    assert(engine.particles()[moving].position.x >
        -1.0 + 1.122462048309373);
    assert(engine.particles()[moving].velocity.x > 0.0);
    assert(engine.metrics().steps > 1);
}

void test_initial_lennard_jones_force_limits_overlap_on_first_step()
{
    simulation::Engine engine;
    engine.config().time_step = 0.02;
    const std::size_t fixed = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t moving = engine.add_particle({0.7, 0.0, 0.0});
    assert(engine.set_particle_properties(fixed, 1.0, 0.0, 1.0, 1.0, true));
    assert(engine.set_particle_properties(moving, 1.0, 0.0, 1.0, 1.0, false));
    assert(engine.set_velocity(moving, {-100.0, 0.0, 0.0}));

    std::string error;
    assert(engine.step(error));
    assert(engine.particles()[moving].position.x >
        -1.0 + 1.122462048309373);
    assert(engine.particles()[moving].velocity.x > 0.0);
    assert(engine.metrics().steps > 20);
}

void test_freezing_stops_motion_and_releases_applied_force()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle = engine.add_particle({1.0, 0.0, 0.0});
    assert(engine.set_velocity(particle, {2.0, 0.0, 0.0}));
    assert(engine.set_external_force(particle, {4.0, 0.0, 0.0}));
    assert(engine.set_particle_fixed(particle, true));

    std::string error;
    assert(engine.step(error));
    const simulation::Particle& frozen = engine.particles()[particle];
    assert(frozen.fixed);
    assert(near(frozen.position.x, 1.0));
    assert(near(frozen.velocity.x, 0.0));
    assert(near(frozen.external_force.x, 0.0));

    assert(engine.set_particle_fixed(particle, false));
    assert(engine.step(error));
    assert(!engine.particles()[particle].fixed);
    assert(near(engine.particles()[particle].position.x, 1.0));
}

void test_harmonic_angle()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({1.0, 0.0, 0.0});
    const std::size_t center = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t third = engine.add_particle({0.5, 0.866025403784, 0.0});
    std::string error;
    assert(engine.add_angle(
        {first, center, third, 1.5707963267948966, 2.0}, error));
    assert(engine.step(error));
    assert(engine.metrics().potential_energy > 0.0);
    assert(std::isfinite(engine.particles()[first].force.x));
    assert(std::isfinite(engine.particles()[third].force.y));
}

double angle_energy_at(simulation::Engine& engine, std::size_t first,
    double first_x, std::string& error)
{
    assert(engine.set_position(first, {first_x, 0.0, 0.0}));
    assert(engine.step(error));
    return engine.metrics().potential_energy;
}

void test_angle_force_matches_energy_gradient()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({1.0, 0.0, 0.0});
    const std::size_t center = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t third = engine.add_particle({0.5, 0.866025403784, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 0.0, true));
    assert(engine.set_particle_properties(center, 1.0, 0.0, 1.0, 0.0, true));
    assert(engine.set_particle_properties(third, 1.0, 0.0, 1.0, 0.0, true));
    std::string error;
    assert(engine.add_angle(
        {first, center, third, 1.5707963267948966, 2.0}, error));
    assert(engine.step(error));
    const double force = engine.particles()[first].force.x;
    constexpr double difference_step = 1e-5;
    const double positive_energy = angle_energy_at(
        engine, first, 1.0 + difference_step, error);
    const double negative_energy = angle_energy_at(
        engine, first, 1.0 - difference_step, error);
    const double energy_gradient =
        (positive_energy - negative_energy) / (2.0 * difference_step);
    assert(near(force, -energy_gradient, 1e-4));
}

void test_bond_creation_adds_shared_harmonic_angle()
{
    simulation::Engine engine;
    const std::size_t first = engine.add_particle({1.0, 0.0, 0.0});
    const std::size_t center = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t third = engine.add_particle({0.0, 1.0, 0.0});
    std::string error;
    assert(engine.add_bond({first, center, 1.0, 10.0}, error));
    assert(engine.add_bond({center, third, 1.0, 10.0}, error));
    assert(engine.bonds().size() == 2);
    assert(engine.angles().size() == 1);
    assert(near(engine.angles()[0].equilibrium_radians,
        1.5707963267948966));
}

void test_force_cache_tracks_config_changes()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle = engine.add_particle({0.0, 0.0, 0.0});
    std::string error;
    assert(engine.step(error));
    engine.config().gravity_z = -1.0;
    assert(engine.step(error));
    assert(engine.particles()[particle].velocity.z < 0.0);
}

void test_thermodynamic_metrics_for_confined_gas()
{
    simulation::Engine engine;
    engine.config().time_step = 0.001;
    engine.config().boundary_mode = simulation::BoundaryMode::reflective;
    engine.config().boundary_min = -1.0;
    engine.config().boundary_max = 1.0;
    const std::size_t particle = engine.add_particle({0.0, 0.0, 0.0});
    assert(engine.set_velocity(particle, {2.0, 0.0, 0.0}));

    std::string error;
    assert(engine.step(error));
    const simulation::Metrics& metrics = engine.metrics();
    assert(near(metrics.kinetic_energy, 2.0));
    assert(near(metrics.potential_energy, 0.0));
    assert(near(metrics.total_energy, 2.0));
    assert(near(metrics.temperature, 4.0 / 3.0));
    assert(metrics.pressure_available);
    assert(near(metrics.pressure, 1.0 / 6.0));
    assert(near(metrics.number_density, 1.0 / 8.0));

    engine.config().boundary_mode = simulation::BoundaryMode::none;
    assert(engine.step(error));
    assert(!engine.metrics().pressure_available);
}

void test_virial_pressure_includes_lennard_jones_interactions()
{
    simulation::Engine engine;
    engine.config().cutoff = 2.0;
    engine.config().boundary_mode = simulation::BoundaryMode::reflective;
    engine.config().boundary_min = -5.0;
    engine.config().boundary_max = 5.0;
    const std::size_t first = engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = engine.add_particle({1.0, 0.0, 0.0});
    assert(engine.set_particle_properties(first, 1.0, 0.0, 1.0, 1.0, true));
    assert(engine.set_particle_properties(second, 1.0, 0.0, 1.0, 1.0, true));

    std::string error;
    assert(engine.step(error));
    assert(near(engine.metrics().configurational_virial, 24.0));
    assert(near(engine.metrics().pressure, 24.0 / 3000.0));
}

void test_soft_wall_force_and_overlapping_particle_resolution()
{
    simulation::Engine wall_engine;
    wall_engine.config().boundary_mode = simulation::BoundaryMode::soft;
    wall_engine.config().boundary_min = -1.0;
    wall_engine.config().boundary_max = 1.0;
    wall_engine.config().wall_stiffness = 2.0;
    const std::size_t particle =
        wall_engine.add_particle({1.1, 0.0, 0.0});
    std::string error;
    assert(wall_engine.step(error));
    assert(wall_engine.particles()[particle].force.x < 0.0);
    assert(wall_engine.metrics().potential_energy > 0.0);

    simulation::Engine overlap_engine;
    const std::size_t first = overlap_engine.add_particle({0.0, 0.0, 0.0});
    const std::size_t second = overlap_engine.add_particle({0.0, 0.0, 0.0});
    assert(overlap_engine.set_particle_properties(
        first, 1.0, 0.0, 1.0, 1.0, false));
    assert(overlap_engine.set_particle_properties(
        second, 1.0, 0.0, 1.0, 1.0, false));
    error.clear();
    assert(overlap_engine.step(error));
    assert(error.empty());
    assert(near(overlap_engine.particles()[1].position.x -
        overlap_engine.particles()[0].position.x, std::pow(2.0, 1.0 / 6.0)));
}

void test_reflective_boundary_and_thermostat_modes()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    engine.config().boundary_mode = simulation::BoundaryMode::reflective;
    engine.config().boundary_min = -1.0;
    engine.config().boundary_max = 1.0;
    const std::size_t particle = engine.add_particle({0.9, 0.0, 0.0});
    assert(engine.set_velocity(particle, {20.0, 0.0, 0.0}));

    std::string error;
    assert(engine.step(error));
    assert(near(engine.particles()[particle].position.x,
        1.0 - 0.75 * 0.5612310241546865));
    assert(engine.particles()[particle].velocity.x < 0.0);

    for (const simulation::Thermostat thermostat : {
             simulation::Thermostat::andersen,
             simulation::Thermostat::berendsen,
             simulation::Thermostat::acceleration_damping})
    {
        engine.config().thermostat = thermostat;
        engine.config().thermostat_rate = 1.0;
        engine.config().target_temperature = 0.1;
        assert(engine.step(error));
        assert(std::isfinite(engine.metrics().temperature));
    }
}

void test_barnes_hut_coulomb_path()
{
    simulation::Engine engine;
    engine.config().coulomb_solver = simulation::CoulombSolver::barnes_hut;
    for (int index = 0; index < 64; ++index)
    {
        const std::size_t particle = engine.add_particle({
            static_cast<double>(index % 4),
            static_cast<double>((index / 4) % 4),
            static_cast<double>(index / 16)});
        assert(engine.set_particle_properties(
            particle, 1.0, index % 2 == 0 ? 1.0 : -1.0, 1.0, 0.0, false));
    }

    std::string error;
    assert(engine.step(error));
    assert(std::isfinite(engine.metrics().potential_energy));
    for (const simulation::Particle& particle : engine.particles())
    {
        assert(std::isfinite(particle.force.x));
        assert(std::isfinite(particle.force.y));
        assert(std::isfinite(particle.force.z));
    }
}

void test_barnes_hut_neutral_system_matches_direct_solver()
{
    simulation::Engine barnes_hut_engine;
    simulation::Engine direct_engine;
    barnes_hut_engine.config().coulomb_solver =
        simulation::CoulombSolver::barnes_hut;
    direct_engine.config().coulomb_solver =
        simulation::CoulombSolver::direct;

    for (int index = 0; index < 32; ++index)
    {
        const double y = static_cast<double>((index / 4) % 4) * 0.25;
        const double z = static_cast<double>(index / 16) * 0.25;
        for (const int side : {-1, 1})
        {
            const double x = static_cast<double>(side) * 10.0 +
                static_cast<double>(index % 4) * 0.25;
            const double charge = side < 0 ? 1.0 : -1.0;
            for (simulation::Engine* engine : {
                     &barnes_hut_engine, &direct_engine})
            {
                const std::size_t particle =
                    engine->add_particle({x, y, z});
                assert(engine->set_particle_properties(
                    particle, 1.0, charge, 0.1, 0.0, true));
            }
        }
    }

    std::string error;
    assert(barnes_hut_engine.step(error));
    assert(direct_engine.step(error));
    const double potential_energy_error =
        barnes_hut_engine.metrics().potential_energy -
        direct_engine.metrics().potential_energy;
    assert(std::abs(potential_energy_error) <=
        std::abs(direct_engine.metrics().potential_energy) * 0.1);
    for (std::size_t index = 0;
         index < barnes_hut_engine.particles().size(); ++index)
    {
        const simulation::Vec3 barnes_hut_force =
            barnes_hut_engine.particles()[index].force;
        const simulation::Vec3 direct_force =
            direct_engine.particles()[index].force;
        const double error_squared =
            std::pow(barnes_hut_force.x - direct_force.x, 2.0) +
            std::pow(barnes_hut_force.y - direct_force.y, 2.0) +
            std::pow(barnes_hut_force.z - direct_force.z, 2.0);
        const double direct_force_squared =
            direct_force.x * direct_force.x +
            direct_force.y * direct_force.y +
            direct_force.z * direct_force.z;
        assert(direct_force_squared > 1e-12);
        assert(error_squared <= direct_force_squared * 0.01);
    }
}

void test_dimension_mode_constrains_particles_to_xy()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle =
        engine.add_particle({0.0, 0.0, 3.0});
    assert(engine.set_velocity(particle, {0.0, 0.0, 4.0}));
    assert(engine.set_external_force(particle, {0.0, 0.0, 100.0}));
    assert(engine.set_dimension_mode(true));
    assert(engine.particles()[particle].position.z == 0.0);
    assert(engine.particles()[particle].velocity.z == 0.0);

    std::string error;
    assert(engine.step(error));
    assert(engine.particles()[particle].position.z == 0.0);
    assert(engine.particles()[particle].velocity.z == 0.0);
    assert(near(engine.metrics().temperature, 0.0));
}

void test_two_dimensional_line_wall_reflects_swept_particle()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    assert(engine.set_dimension_mode(true));
    const std::size_t particle =
        engine.add_particle({-1.0, 0.0, 0.0});
    set_neutral_lj(engine, particle);
    assert(engine.set_velocity(particle, {200.0, 0.0, 0.0}));
    std::string error;
    assert(engine.add_wall(
        {{0.0, -2.0, 0.0}, {0.0, 2.0, 0.0}, false}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].position.x < 0.0);
    assert(engine.particles()[particle].velocity.x < 0.0);
    assert(engine.particles()[particle].position.z == 0.0);
    assert(engine.particles()[particle].velocity.z == 0.0);
}

void test_wall_restitution_scales_reflected_velocity()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    engine.config().restitution = 0.25;
    assert(engine.set_dimension_mode(true));
    const std::size_t particle =
        engine.add_particle({-1.0, 0.0, 0.0});
    set_neutral_lj(engine, particle);
    assert(engine.set_velocity(particle, {200.0, 0.0, 0.0}));
    std::string error;
    assert(engine.add_wall(
        {{0.0, -2.0, 0.0}, {0.0, 2.0, 0.0}, false}, error));

    assert(engine.step(error));
    assert(near(engine.particles()[particle].velocity.x, -50.0));
}

void test_two_dimensional_wall_does_not_reflect_particle_moving_away()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    assert(engine.set_dimension_mode(true));
    const std::size_t particle =
        engine.add_particle({0.0, 0.0, 0.0});
    assert(engine.set_particle_properties(particle, 1.0, 0.0, 0.1, 0.0, false));
    assert(engine.set_velocity(particle, {1.0, 0.0, 0.0}));
    std::string error;
    assert(engine.add_wall(
        {{0.0, -2.0, 0.0}, {0.0, 2.0, 0.0}, false}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].velocity.x > 0.0);
    assert(engine.particles()[particle].position.x > 0.0);
}

void test_two_dimensional_wall_endpoint_uses_radial_contact_normal()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    engine.config().restitution = 1.0;
    assert(engine.set_dimension_mode(true));
    const std::size_t particle =
        engine.add_particle({0.5, 1.5, 0.0});
    assert(engine.set_particle_properties(particle, 1.0, 0.0, 0.1, 0.0, false));
    assert(engine.set_velocity(particle, {-47.0, -46.0, 0.0}));
    std::string error;
    assert(engine.add_wall(
        {{0.0, -1.0, 0.0}, {0.0, 1.0, 0.0}, false}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].velocity.x > 0.0);
    assert(engine.particles()[particle].velocity.y > 0.0);
}

void test_three_dimensional_plane_wall_reflects_swept_particle()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle =
        engine.add_particle({0.0, 0.0, -1.0});
    set_neutral_lj(engine, particle);
    assert(engine.set_velocity(particle, {0.0, 0.0, 200.0}));
    std::string error;
    assert(engine.add_wall(
        {{-2.0, -2.0, 0.0}, {2.0, 2.0, 0.0}, true}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].position.z < 0.0);
    assert(engine.particles()[particle].velocity.z < 0.0);
}

void test_three_dimensional_wall_does_not_reflect_particle_moving_away()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle =
        engine.add_particle({0.0, 0.0, 0.0});
    assert(engine.set_particle_properties(particle, 1.0, 0.0, 0.1, 0.0, false));
    assert(engine.set_velocity(particle, {0.0, 0.0, 1.0}));
    std::string error;
    assert(engine.add_wall(
        {{-2.0, -2.0, 0.0}, {2.0, 2.0, 0.0}, true}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].velocity.z > 0.0);
    assert(engine.particles()[particle].position.z > 0.0);
}

void test_three_dimensional_wall_restitution_scales_reflected_velocity()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    engine.config().restitution = 0.25;
    const std::size_t particle =
        engine.add_particle({0.0, 0.0, -1.0});
    set_neutral_lj(engine, particle);
    assert(engine.set_velocity(particle, {0.0, 0.0, 200.0}));
    std::string error;
    assert(engine.add_wall(
        {{-2.0, -2.0, 0.0}, {2.0, 2.0, 0.0}, true}, error));

    assert(engine.step(error));
    assert(near(engine.particles()[particle].velocity.z, -50.0));
}

void test_three_dimensional_plane_wall_reflects_diagonal_sweep()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle =
        engine.add_particle({-2.0, -2.0, -1.0});
    set_neutral_lj(engine, particle);
    assert(engine.set_velocity(particle, {400.0, 400.0, 200.0}));
    std::string error;
    assert(engine.add_wall(
        {{-1.0, -1.0, 0.0}, {1.0, 1.0, 0.0}, true}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].position.z < 0.0);
    assert(engine.particles()[particle].velocity.z < 0.0);
}

void test_three_dimensional_plane_wall_does_not_hit_outside_rounded_corner()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle =
        engine.add_particle({1.04, 1.04, -1.0});
    assert(engine.set_particle_properties(particle, 1.0, 0.0, 0.1, 0.0, false));
    assert(engine.set_velocity(particle, {0.0, 0.0, 200.0}));
    std::string error;
    assert(engine.add_wall(
        {{-1.0, -1.0, 0.0}, {1.0, 1.0, 0.0}, true}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].velocity.z > 0.0);
    assert(engine.particles()[particle].position.z > 0.0);
}

void test_three_dimensional_plane_wall_hits_near_rounded_corner()
{
    simulation::Engine engine;
    engine.config().time_step = 0.01;
    const std::size_t particle =
        engine.add_particle({1.03, 1.03, -1.0});
    assert(engine.set_particle_properties(particle, 1.0, 0.0, 0.1, 0.0, false));
    assert(engine.set_velocity(particle, {0.0, 0.0, 200.0}));
    std::string error;
    assert(engine.add_wall(
        {{-1.0, -1.0, 0.0}, {1.0, 1.0, 0.0}, true}, error));

    assert(engine.step(error));
    assert(engine.particles()[particle].velocity.x > 0.0);
    assert(engine.particles()[particle].velocity.y > 0.0);
    assert(engine.particles()[particle].velocity.z > 0.0);
    assert(engine.particles()[particle].position.x > 1.03);
    assert(engine.particles()[particle].position.y > 1.03);
}

void test_particle_element_identity()
{
    simulation::Engine engine;
    const std::size_t particle = engine.add_particle({0.0, 0.0, 0.0});
    assert(engine.particles()[particle].atomic_number == 6);
    assert(engine.set_particle_element(particle, 8));
    assert(engine.particles()[particle].atomic_number == 8);
    assert(!engine.set_particle_element(particle, 0));
    assert(!engine.set_particle_element(particle, 119));
    assert(!engine.set_particle_element(particle + 1, 1));
}

void test_engine_state_match_detects_simulation_changes()
{
    simulation::Engine original;
    const std::size_t particle = original.add_particle({1.0, 2.0, 3.0});
    simulation::Engine snapshot = original;
    assert(original.matches_state(snapshot));

    assert(snapshot.set_velocity(particle, {1.0, 0.0, 0.0}));
    assert(!original.matches_state(snapshot));
    assert(original.set_velocity(particle, {1.0, 0.0, 0.0}));
    assert(original.matches_state(snapshot));

    snapshot.config().time_step = 0.005;
    assert(!original.matches_state(snapshot));
}

void test_state_revision_tracks_simulation_changes()
{
    simulation::Engine engine;
    const std::uint64_t initial_revision = engine.state_revision();
    const std::size_t particle = engine.add_particle({1.0, 2.0, 3.0});
    assert(engine.state_revision() != initial_revision);

    const std::uint64_t before_force = engine.state_revision();
    const std::uint64_t before_simulation = engine.simulation_revision();
    const std::uint64_t before_transient_force =
        engine.transient_force_revision();
    assert(engine.set_transient_force(particle, {1.0, 0.0, 0.0}));
    assert(engine.state_revision() != before_force);
    assert(engine.simulation_revision() == before_simulation);
    assert(engine.transient_force_revision() != before_transient_force);

    const std::uint64_t before_repeat = engine.transient_force_revision();
    assert(engine.set_transient_force(particle, {1.0, 0.0, 0.0}));
    assert(engine.transient_force_revision() == before_repeat);

    engine.config().target_temperature = 0.5;
    const std::uint64_t before_invalidation = engine.state_revision();
    engine.invalidate_forces();
    assert(engine.state_revision() != before_invalidation);
}

void test_transient_force_updates_do_not_invalidate_worker_step()
{
    simulation::Engine source;
    source.config().time_step = 0.01;
    const std::size_t particle = source.add_particle({0.0, 0.0, 0.0});
    assert(source.set_particle_properties(
        particle, 1.0, 0.0, 0.5, 0.0, false));

    simulation::Engine worker = source;
    const std::uint64_t source_simulation_revision =
        source.simulation_revision();
    const std::uint64_t worker_force_revision =
        worker.transient_force_revision();

    assert(source.set_transient_force(particle, {0.0, 2.0, 0.0}));
    assert(source.simulation_revision() == source_simulation_revision);
    assert(source.transient_force_revision() != worker_force_revision);

    std::string error;
    assert(worker.step(error));
    if (source.transient_force_revision() != worker_force_revision)
    {
        assert(worker.set_transient_force(
            particle, source.particles()[particle].transient_force));
    }

    assert(worker.particles()[particle].transient_force.y == 2.0);
    assert(worker.step(error));
    assert(worker.particles()[particle].velocity.y > 0.0);
}

void test_background_step_uses_an_isolated_engine_snapshot()
{
    simulation::Engine original;
    original.config().time_step = 0.001;
    for (std::size_t index = 0; index < 512; ++index)
    {
        const std::size_t particle = original.add_particle(
            {static_cast<double>(index) * 2.0, 0.0, 0.0});
        set_neutral_lj(original, particle);
    }
    assert(original.set_velocity(0, {1.0, 0.0, 0.0}));

    const std::uint64_t source_revision = original.state_revision();
    simulation::Engine baseline = original;
    simulation::Engine worker_engine = baseline;
    std::mutex mutex;
    std::condition_variable condition;
    bool worker_started = false;
    bool succeeded = false;
    std::string error;
    std::thread worker([&] {
        {
            std::lock_guard<std::mutex> lock(mutex);
            worker_started = true;
        }
        condition.notify_one();
        succeeded = worker_engine.step(error);
    });

    {
        std::unique_lock<std::mutex> lock(mutex);
        condition.wait(lock, [&] { return worker_started; });
    }
    assert(original.set_position(0, {-10.0, 0.0, 0.0}));
    assert(original.state_revision() != source_revision);
    worker.join();

    assert(succeeded);
    assert(!original.matches_state(baseline));
    assert(worker_engine.matches_state(baseline) == false);
    assert(original.particles()[0].position.x == -10.0);
}

void test_background_step_failure_keeps_the_source_state_unchanged()
{
    simulation::Engine original;
    original.add_particle({0.0, 0.0, 0.0});
    original.config().time_step = 0.1;
    simulation::Engine baseline = original;
    simulation::Engine worker_engine = baseline;
    bool succeeded = true;
    std::string error;
    std::thread worker([&] {
        succeeded = worker_engine.step(error);
    });
    worker.join();

    assert(!succeeded);
    assert(!error.empty());
    assert(original.matches_state(baseline));
}

}

int main()
{
    test_lennard_jones_equilibrium();
    test_lennard_jones_cutoff_is_energy_shifted();
    test_periodic_pair_interaction_uses_minimum_image();
    test_periodic_positions_wrap_and_neighbor_cache_uses_short_path();
    test_periodic_neighbor_cells_deduplicate_wrapped_cells();
    test_periodic_neighbor_grid_matches_minimum_image_pairs();
    test_periodic_bonds_use_minimum_image();
    test_periodic_mode_rejects_unsupported_model_combinations();
    test_nve_energy_drift_decreases_with_time_step();
    test_large_particle_contact_expands_neighbor_search();
    test_coulomb_force_and_energy();
    test_coulomb_remains_long_range_and_tracks_charge_changes();
    test_neighbor_cache_and_invalidation();
    test_spatial_neighbor_grid_matches_brute_force();
    test_harmonic_bond();
    test_external_force_changes_velocity_without_teleporting();
    test_persistent_and_transient_forces_are_independent();
    test_particle_removal_reindexes_bonds_and_angles();
    test_overlapping_particles_are_resolved_without_penetration();
    test_fast_lennard_jones_particles_do_not_tunnel_through_each_other();
    test_initial_lennard_jones_force_limits_overlap_on_first_step();
    test_freezing_stops_motion_and_releases_applied_force();
    test_harmonic_angle();
    test_angle_force_matches_energy_gradient();
    test_bond_creation_adds_shared_harmonic_angle();
    test_force_cache_tracks_config_changes();
    test_thermodynamic_metrics_for_confined_gas();
    test_virial_pressure_includes_lennard_jones_interactions();
    test_soft_wall_force_and_overlapping_particle_resolution();
    test_reflective_boundary_and_thermostat_modes();
    test_barnes_hut_coulomb_path();
    test_barnes_hut_neutral_system_matches_direct_solver();
    test_dimension_mode_constrains_particles_to_xy();
    test_two_dimensional_line_wall_reflects_swept_particle();
    test_wall_restitution_scales_reflected_velocity();
    test_two_dimensional_wall_does_not_reflect_particle_moving_away();
    test_two_dimensional_wall_endpoint_uses_radial_contact_normal();
    test_three_dimensional_plane_wall_reflects_swept_particle();
    test_three_dimensional_wall_does_not_reflect_particle_moving_away();
    test_three_dimensional_wall_restitution_scales_reflected_velocity();
    test_three_dimensional_plane_wall_reflects_diagonal_sweep();
    test_three_dimensional_plane_wall_does_not_hit_outside_rounded_corner();
    test_three_dimensional_plane_wall_hits_near_rounded_corner();
    test_particle_element_identity();
    test_engine_state_match_detects_simulation_changes();
    test_state_revision_tracks_simulation_changes();
    test_transient_force_updates_do_not_invalidate_worker_step();
    test_background_step_uses_an_isolated_engine_snapshot();
    test_background_step_failure_keeps_the_source_state_unchanged();
    std::cout << "Simulation tests passed.\n";
    return 0;
}
