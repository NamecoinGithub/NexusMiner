#include "config/config.hpp"
#include "config/toml_config.hpp"

#include <spdlog/spdlog.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
std::shared_ptr<spdlog::logger> install_test_logger()
{
    spdlog::drop("logger");
    auto sink = std::make_shared<spdlog::sinks::null_sink_mt>();
    auto logger = std::make_shared<spdlog::logger>("logger", std::move(sink));
    logger->set_level(spdlog::level::off);
    spdlog::register_logger(logger);
    return logger;
}

void test_noise_options(nexusminer::config::TomlConfig& parser,
                        const std::shared_ptr<spdlog::logger>& logger,
                        const std::filesystem::path& path)
{
    const auto check = [&](const char* settings, bool valid, bool enabled = false) {
        std::ofstream(path) << "[noise]\n" << settings << '\n';
        nexusminer::config::Config config{logger};
        if (parser.parse_file(path.string(), config) != valid ||
            (valid && config.get_enable_noise() != enabled))
            throw std::runtime_error(std::string("Unexpected [noise] configuration result: ") + settings);
    };

    check("enable = true # opt in", true, true);
    check("enable = false\t # opt out", true);
    check("enable_noise = true", false);
    check("enable = yes # not a TOML boolean", false);
    check("enable true", false);
}

void test_release_templates(nexusminer::config::TomlConfig& parser,
                            const std::shared_ptr<spdlog::logger>& logger)
{
    using namespace nexusminer::config;
    struct Template {
        const char* path;
        Worker_mode hardware;
        Mining_mode channel;
        const char* engine;
    };
    const Template templates[] = {
        {"example.miner.config", Worker_mode::CPU, Mining_mode::PRIME, "engine"},
        {"configs/MASTER-REFERENCE.config", Worker_mode::CPU, Mining_mode::PRIME, "engine"},
        {"configs/cpu-prime-solo.config", Worker_mode::CPU, Mining_mode::PRIME, "engine"},
        {"configs/cpu-prime-performance.config", Worker_mode::CPU, Mining_mode::PRIME, "engine"},
        {"configs/cpu-gpu-prime-hybrid.config", Worker_mode::CPU, Mining_mode::PRIME, "engine"},
        {"configs/ssl-remote-prime.config", Worker_mode::CPU, Mining_mode::PRIME, "engine"},
        {"configs/cpu-hash-solo.config", Worker_mode::CPU, Mining_mode::HASH, "workers"},
        {"configs/cpu-gpu-hash-hybrid.config", Worker_mode::GPU, Mining_mode::HASH, nullptr},
        {"configs/gpu-hash-solo.config", Worker_mode::GPU, Mining_mode::HASH, nullptr},
        {"configs/gpu-hash-performance.config", Worker_mode::GPU, Mining_mode::HASH, nullptr},
        {"configs/gpu-prime-solo.config", Worker_mode::GPU, Mining_mode::PRIME, nullptr},
        {"configs/ssl-remote-hash.config", Worker_mode::GPU, Mining_mode::HASH, nullptr},
    };

    for (const auto& entry : templates)
    {
        Config config{logger};
        const auto path = std::filesystem::path{NEXUSMINER_SOURCE_DIR} / entry.path;
        if (!parser.parse_file(path.string(), config) ||
            config.get_local_ip() != "0.0.0.0" ||
            config.get_mining_mode() != entry.channel ||
            config.get_worker_config().empty())
            throw std::runtime_error(std::string("Invalid release template: ") + entry.path);

        for (const auto& worker : config.get_worker_config())
        {
            if (worker.m_mode != entry.hardware ||
                (entry.engine && std::get<Worker_config_cpu>(worker.m_worker_mode).m_engine_mode != entry.engine))
                throw std::runtime_error(std::string("Unexpected worker in release template: ") + entry.path);
        }
    }
}
}

int main()
{
    auto logger = install_test_logger();

    const auto temp_dir = std::filesystem::temp_directory_path();
    const auto config_path = temp_dir / "nexusminer-toml-gpu-workers.config";

    std::ofstream config_file(config_path);
    config_file << "[wallet]\n";
    config_file << "ip = \"127.0.0.1\"\n";
    config_file << "port = 8323\n\n";
    config_file << "[mining]\n";
    config_file << "channel = 2\n\n";
    config_file << "[workers]\n";
    config_file << "count = 3\n";
    config_file << "hardware = \"gpu\"\n\n";
    config_file << "[gpu]\n";
    config_file << "device = 2\n";
    config_file.close();

    nexusminer::config::Config config{logger};
    nexusminer::config::TomlConfig parser{logger};

    const bool parsed = parser.parse_file(config_path.string(), config);
    assert(parsed);
    assert(config.get_worker_config().size() == 3);

    for (std::size_t i = 0; i < config.get_worker_config().size(); ++i)
    {
        auto& worker = config.get_worker_config()[i];
        assert(worker.m_mode == nexusminer::config::Worker_mode::GPU);
        const auto& gpu_config = std::get<nexusminer::config::Worker_config_gpu>(worker.m_worker_mode);
        assert(gpu_config.m_device == static_cast<std::uint8_t>(2 + i));
    }

    test_noise_options(parser, logger, config_path);
    test_release_templates(parser, logger);
    std::filesystem::remove(config_path);
    std::cout << "toml_gpu_worker_enumeration_test: passed\n";
    return 0;
}
