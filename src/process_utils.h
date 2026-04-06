#pragma once

#include <optional>
#include <string>
#include <vector>

#include <sys/types.h>

struct ProcessResult {
    int exit_code = -1;
    std::string output;
};

ProcessResult runProcess(const std::vector<std::string>& args, const std::optional<std::string>& stdin_data = std::nullopt);
pid_t spawnProcessWithInput(const std::vector<std::string>& args, const std::string& stdin_data);
void terminateProcess(pid_t pid);
std::optional<std::string> findExecutable(const std::string& name);
