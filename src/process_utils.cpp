#include "process_utils.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <stdexcept>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>

namespace {

std::vector<char*> makeArgv(const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);
    return argv;
}

void writeAll(const int fd, std::string_view data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t written = write(fd, data.data() + offset, data.size() - offset);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error("Failed to write to child stdin: " + std::string(std::strerror(errno)));
        }
        offset += static_cast<std::size_t>(written);
    }
}

std::string readAll(const int fd) {
    std::string output;
    char buffer[4096];
    while (true) {
        const ssize_t count = read(fd, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error("Failed to read child output: " + std::string(std::strerror(errno)));
        }
        if (count == 0) {
            break;
        }
        output.append(buffer, static_cast<std::size_t>(count));
    }
    return output;
}

}  // namespace

ProcessResult runProcess(const std::vector<std::string>& args, const std::optional<std::string>& stdin_data) {
    if (args.empty()) {
        throw std::runtime_error("runProcess requires at least one argument");
    }

    int stdout_pipe[2];
    if (pipe(stdout_pipe) != 0) {
        throw std::runtime_error("pipe(stdout) failed: " + std::string(std::strerror(errno)));
    }

    int stdin_pipe[2] = {-1, -1};
    if (stdin_data && pipe(stdin_pipe) != 0) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        throw std::runtime_error("pipe(stdin) failed: " + std::string(std::strerror(errno)));
    }

    const pid_t pid = fork();
    if (pid < 0) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        if (stdin_pipe[0] >= 0) {
            close(stdin_pipe[0]);
            close(stdin_pipe[1]);
        }
        throw std::runtime_error("fork failed: " + std::string(std::strerror(errno)));
    }

    if (pid == 0) {
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stdout_pipe[1], STDERR_FILENO);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);

        if (stdin_data) {
            dup2(stdin_pipe[0], STDIN_FILENO);
            close(stdin_pipe[0]);
            close(stdin_pipe[1]);
        }

        auto argv = makeArgv(args);
        execvp(argv[0], argv.data());
        std::perror("execvp");
        _exit(127);
    }

    close(stdout_pipe[1]);
    if (stdin_data) {
        close(stdin_pipe[0]);
        writeAll(stdin_pipe[1], *stdin_data);
        close(stdin_pipe[1]);
    }

    ProcessResult result;
    result.output = readAll(stdout_pipe[0]);
    close(stdout_pipe[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            throw std::runtime_error("waitpid failed: " + std::string(std::strerror(errno)));
        }
    }

    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.exit_code = 128 + WTERMSIG(status);
    }
    return result;
}

pid_t spawnProcessWithInput(const std::vector<std::string>& args, const std::string& stdin_data) {
    if (args.empty()) {
        throw std::runtime_error("spawnProcessWithInput requires at least one argument");
    }

    int stdin_pipe[2];
    if (pipe(stdin_pipe) != 0) {
        throw std::runtime_error("pipe(stdin) failed: " + std::string(std::strerror(errno)));
    }

    const pid_t pid = fork();
    if (pid < 0) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        throw std::runtime_error("fork failed: " + std::string(std::strerror(errno)));
    }

    if (pid == 0) {
        dup2(stdin_pipe[0], STDIN_FILENO);
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);

        const int dev_null = open("/dev/null", O_WRONLY);
        if (dev_null >= 0) {
            dup2(dev_null, STDOUT_FILENO);
            dup2(dev_null, STDERR_FILENO);
            close(dev_null);
        }

        auto argv = makeArgv(args);
        execvp(argv[0], argv.data());
        std::perror("execvp");
        _exit(127);
    }

    close(stdin_pipe[0]);
    writeAll(stdin_pipe[1], stdin_data);
    close(stdin_pipe[1]);
    return pid;
}

void terminateProcess(const pid_t pid) {
    if (pid <= 0) {
        return;
    }
    kill(pid, SIGTERM);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            break;
        }
    }
}

std::optional<std::string> findExecutable(const std::string& name) {
    const char* path_env = std::getenv("PATH");
    if (!path_env) {
        return std::nullopt;
    }

    std::string path_value(path_env);
    std::size_t start = 0;
    while (start <= path_value.size()) {
        const auto end = path_value.find(':', start);
        const auto segment = path_value.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const auto candidate = std::filesystem::path(segment) / name;
        if (!segment.empty() && access(candidate.c_str(), X_OK) == 0) {
            return candidate.string();
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return std::nullopt;
}
