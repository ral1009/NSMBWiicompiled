#pragma once
#include "setup.h"

#include <stop_token>

LinuxGame CheckLinuxDisc(const std::filesystem::path& input, bool fastCpu);
LinuxGame ImportLinuxDisc(const std::filesystem::path& input, bool fastCpu, std::stop_token cancel = {});
std::filesystem::path LinuxTexturePack();
void InstallLinuxTexturePack(const std::filesystem::path& input);
