#include "simulation.h"

#include <array>
#include <charconv>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>
#include <vector>

int main(int argc, char* argv[])
{
    std::uint64_t seed = 20261202;
    double target_density = 0.06;
    if (argc > 3)
    {
        std::cerr << "Usage: LJTSReferenceProbe [seed] [reduced-density]\n";
        return 2;
    }
    if (argc >= 2)
    {
        const char* const end = argv[1] + std::char_traits<char>::length(argv[1]);
        const auto result = std::from_chars(argv[1], end, seed);
        if (result.ec != std::errc{} || result.ptr != end)
        {
            std::cerr << "Seed must be an unsigned integer.\n";
            return 2;
        }
    }
    if (argc == 3)
    {
        char* end = nullptr;
        errno = 0;
        target_density = std::strtod(argv[2], &end);
        if (errno != 0 || end == argv[2] || *end != '\0' ||
            !std::isfinite(target_density) || target_density <= 0.0)
        {
            std::cerr << "Reduced density must be a positive finite number.\n";
            return 2;
        }
    }

    constexpr std::size_t side = 9;
    constexpr std::size_t particle_count = side * side * side;
    constexpr double target_temperature = 1.0;
    constexpr std::size_t equilibration_steps = 50000;
    constexpr std::size_t production_steps = 250000;
    constexpr std::size_t sample_stride = 10;
    constexpr std::size_t block_samples = 500;

    simulation::Engine engine;
    auto& config = engine.config();
    const double box_length = std::cbrt(
        static_cast<double>(particle_count) / target_density);
    config.boundary_mode = simulation::BoundaryMode::periodic;
    config.boundary_min = 0.0;
    config.boundary_max = box_length;
    config.cutoff = 2.5;
    config.time_step = 0.0005;
    config.target_temperature = target_temperature;
    config.thermostat = simulation::Thermostat::berendsen;
    config.thermostat_rate = 0.01;

    if (target_density >= 0.3)
    {
        constexpr std::size_t fcc_side = 6;
        constexpr std::array<simulation::Vec3, 4> basis{{
            {0.0, 0.0, 0.0},
            {0.0, 0.5, 0.5},
            {0.5, 0.0, 0.5},
            {0.5, 0.5, 0.0}}};
        const double spacing = box_length / static_cast<double>(fcc_side);
        for (std::size_t z = 0; z < fcc_side; ++z)
        {
            for (std::size_t y = 0; y < fcc_side; ++y)
            {
                for (std::size_t x = 0; x < fcc_side; ++x)
                {
                    for (const auto offset : basis)
                    {
                        const std::size_t index = engine.add_particle({
                            (static_cast<double>(x) + offset.x) * spacing,
                            (static_cast<double>(y) + offset.y) * spacing,
                            (static_cast<double>(z) + offset.z) * spacing});
                        if (!engine.set_particle_properties(
                                index, 1.0, 0.0, 1.0, 1.0, false))
                        {
                            std::cerr <<
                                "Could not set LJ particle properties.\n";
                            return 1;
                        }
                    }
                }
            }
        }
    }
    else
    {
        const double spacing = box_length / static_cast<double>(side);
        for (std::size_t z = 0; z < side; ++z)
        {
            for (std::size_t y = 0; y < side; ++y)
            {
                for (std::size_t x = 0; x < side; ++x)
                {
                    const std::size_t index = engine.add_particle({
                        (static_cast<double>(x) + 0.5) * spacing,
                        (static_cast<double>(y) + 0.5) * spacing,
                        (static_cast<double>(z) + 0.5) * spacing});
                    if (!engine.set_particle_properties(
                            index, 1.0, 0.0, 1.0, 1.0, false))
                    {
                        std::cerr << "Could not set LJ particle properties.\n";
                        return 1;
                    }
                }
            }
        }
    }

    std::mt19937_64 generator(seed);
    std::normal_distribution<double> normal(0.0, 1.0);
    std::vector<simulation::Vec3> velocities(particle_count);
    simulation::Vec3 center_of_mass_velocity{};
    for (auto& velocity : velocities)
    {
        velocity = {normal(generator), normal(generator), normal(generator)};
        center_of_mass_velocity.x += velocity.x;
        center_of_mass_velocity.y += velocity.y;
        center_of_mass_velocity.z += velocity.z;
    }
    center_of_mass_velocity.x /= static_cast<double>(particle_count);
    center_of_mass_velocity.y /= static_cast<double>(particle_count);
    center_of_mass_velocity.z /= static_cast<double>(particle_count);
    double kinetic_energy = 0.0;
    for (auto& velocity : velocities)
    {
        velocity.x -= center_of_mass_velocity.x;
        velocity.y -= center_of_mass_velocity.y;
        velocity.z -= center_of_mass_velocity.z;
        kinetic_energy += 0.5 * (velocity.x * velocity.x +
            velocity.y * velocity.y + velocity.z * velocity.z);
    }
    const double velocity_scale = std::sqrt(
        1.5 * static_cast<double>(particle_count) / kinetic_energy);
    for (std::size_t index = 0; index < particle_count; ++index)
    {
        const auto& velocity = velocities[index];
        if (!engine.set_velocity(index, {velocity.x * velocity_scale,
                velocity.y * velocity_scale, velocity.z * velocity_scale}))
        {
            std::cerr << "Could not set initial velocity.\n";
            return 1;
        }
    }

    std::string error;
    if (!engine.refresh_state(error))
    {
        std::cerr << "Initial state invalid: " << error << '\n';
        return 1;
    }
    for (std::size_t step = 0; step < equilibration_steps; ++step)
    {
        if (!engine.step(error))
        {
            std::cerr << "Equilibration failed: " << error << '\n';
            return 1;
        }
    }

    std::vector<double> block_means;
    double block_sum = 0.0;
    std::vector<double> temperature_block_means;
    double temperature_block_sum = 0.0;
    std::size_t block_count = 0;
    for (std::size_t step = 0; step < production_steps; ++step)
    {
        if (!engine.step(error))
        {
            std::cerr << "Production failed: " << error << '\n';
            return 1;
        }
        if (step % sample_stride == 0)
        {
            block_sum += engine.metrics().pressure;
            temperature_block_sum += engine.metrics().temperature;
            ++block_count;
            if (block_count == block_samples)
            {
                block_means.push_back(
                    block_sum / static_cast<double>(block_count));
                temperature_block_means.push_back(
                    temperature_block_sum / static_cast<double>(block_count));
                block_sum = 0.0;
                temperature_block_sum = 0.0;
                block_count = 0;
            }
        }
    }

    double mean = 0.0;
    double mean_temperature = 0.0;
    for (const double value : block_means)
    {
        mean += value;
    }
    mean /= static_cast<double>(block_means.size());
    for (const double value : temperature_block_means)
    {
        mean_temperature += value;
    }
    mean_temperature /= static_cast<double>(temperature_block_means.size());
    double squared_deviation = 0.0;
    double temperature_squared_deviation = 0.0;
    for (const double value : block_means)
    {
        const double difference = value - mean;
        squared_deviation += difference * difference;
    }
    for (const double value : temperature_block_means)
    {
        const double difference = value - mean_temperature;
        temperature_squared_deviation += difference * difference;
    }
    const double standard_error = std::sqrt(
        squared_deviation /
        (static_cast<double>(block_means.size()) *
            static_cast<double>(block_means.size() - 1)));
    const double temperature_standard_error = std::sqrt(
        temperature_squared_deviation /
        (static_cast<double>(temperature_block_means.size()) *
            static_cast<double>(temperature_block_means.size() - 1)));

    std::cout << "seed= " << seed
              << ", mean T*= " << mean_temperature
              << ", T block SE= " << temperature_standard_error
              << ", rho*= " << engine.metrics().number_density
              << ", target rho*= " << target_density
              << ", mean p*= " << mean
              << ", block SE= " << standard_error
              << ", blocks= " << block_means.size() << '\n';
}
