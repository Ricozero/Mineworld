#include "resource/shader_compiler.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <Windows.h>
#elif defined(__linux__)
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "common/log.h"

namespace {

struct ShaderBackend {
    const char* directory;
    const char* profile;
    const char* platform;
};

ShaderBackend shaderBackend(bgfx::RendererType::Enum renderer) {
#if defined(_WIN32)
    constexpr const char* platform = "windows";
#else
    constexpr const char* platform = "linux";
#endif
    switch (renderer) {
        case bgfx::RendererType::Direct3D11:
        case bgfx::RendererType::Direct3D12:
            return {"dx11", "s_5_0", "windows"};
        case bgfx::RendererType::OpenGL:
            return {"glsl", "150", platform};
        case bgfx::RendererType::OpenGLES:
            return {"essl", "300_es", platform};
        case bgfx::RendererType::Vulkan:
            return {"spirv", "spirv", "linux"};
        default:
            return {};
    }
}

std::vector<std::filesystem::path> collectShaderSources(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> sources;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".sc") continue;
        const auto name = entry.path().filename().string();
        if (!name.starts_with("vs_") && !name.starts_with("fs_")) continue;
        sources.push_back(entry.path().lexically_relative(directory));
    }
    std::sort(sources.begin(), sources.end());
    return sources;
}

std::filesystem::file_time_type newestShaderInput(const std::filesystem::path& directory) {
    auto newest = std::filesystem::file_time_type::min();
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (!entry.is_regular_file()) continue;
        const auto extension = entry.path().extension();
        if (extension != ".sc" && extension != ".sh") continue;
        newest = std::max(newest, entry.last_write_time());
    }
    return newest;
}

bool runCompiler(const std::vector<std::filesystem::path>& arguments, std::string& output) {
#if defined(_WIN32)
    std::wstring command;
    for (const auto& argument : arguments) {
        command += L'"';
        size_t slashes = 0;
        for (wchar_t character : argument.native()) {
            if (character == L'\\') {
                ++slashes;
            } else {
                command.append(slashes * (character == L'"' ? 2 : 1), L'\\');
                if (character == L'"')
                    command += L'\\';
                command += character;
                slashes = 0;
            }
        }
        command.append(slashes * 2, L'\\');
        command += L"\" ";
    }

    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE reader = nullptr;
    HANDLE writer = nullptr;
    if (!CreatePipe(&reader, &writer, &security, 0)) {
        return false;
    }
    if (!SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(reader);
        CloseHandle(writer);
        return false;
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = writer;
    startup.hStdError = writer;
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(arguments.front().c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE;
    CloseHandle(writer);
    if (!started) {
        output = "CreateProcessW failed: " + std::to_string(GetLastError());
        CloseHandle(reader);
        return false;
    }
    std::array<char, 4096> buffer{};
    DWORD count = 0;
    while (ReadFile(reader, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr) && count != 0) {
        output.append(buffer.data(), count);
    }
    CloseHandle(reader);
    const DWORD waited = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    const bool exited = GetExitCodeProcess(process.hProcess, &code) != FALSE;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return waited == WAIT_OBJECT_0 && exited && code == 0;
#elif defined(__linux__)
    std::vector<std::string> strings;
    for (const auto& argument : arguments) {
        strings.push_back(argument.native());
    }
    std::vector<char*> argv;
    for (auto& argument : strings) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);
    int pipeEnds[2];
    if (pipe(pipeEnds) != 0) {
        return false;
    }
    const pid_t child = fork();
    if (child == 0) {
        close(pipeEnds[0]);
        if (dup2(pipeEnds[1], STDOUT_FILENO) == -1 || dup2(pipeEnds[1], STDERR_FILENO) == -1) {
            _exit(127);
        }
        close(pipeEnds[1]);
        execv(argv.front(), argv.data());
        _exit(127);
    }
    close(pipeEnds[1]);
    if (child == -1) {
        close(pipeEnds[0]);
        return false;
    }
    std::array<char, 4096> buffer{};
    for (;;) {
        const ssize_t count = read(pipeEnds[0], buffer.data(), buffer.size());
        if (count > 0) {
            output.append(buffer.data(), static_cast<size_t>(count));
        } else if (count == -1 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    close(pipeEnds[0]);
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    return waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

}  // namespace

bool prepareShaderBinaries(const std::filesystem::path& exeDir, bgfx::RendererType::Enum renderer, std::filesystem::path& binaryDir) {
    binaryDir.clear();
    const ShaderBackend backend = shaderBackend(renderer);
    if (!backend.directory) {
        logging::error("Shader compilation is unsupported for renderer {}", static_cast<int>(renderer));
        return false;
    }
    std::filesystem::path compilingFile;
    try {
        const auto executableDir = std::filesystem::absolute(exeDir).lexically_normal();
        const auto sourceDir = (executableDir / "../shaders").lexically_normal();
        const auto includeDir = sourceDir / "include";
        const auto cacheDir = executableDir / "shaders" / backend.directory;
        const auto varying = sourceDir / "varying.def.sc";
        if (!std::filesystem::is_regular_file(varying)) {
            logging::error("Missing shader varying definition: {}", varying.string());
            return false;
        }
        const auto sources = collectShaderSources(sourceDir);
        if (sources.empty()) {
            logging::error("No vs_*.sc or fs_*.sc shader sources found in {}", sourceDir.string());
            return false;
        }
        const auto newestInputTime = newestShaderInput(sourceDir);
        bool compile = false;
        for (const auto& source : sources) {
            const auto binary = cacheDir / (source.string() + ".bin");
            if (!std::filesystem::is_regular_file(binary) || std::filesystem::file_size(binary) == 0 ||
                std::filesystem::last_write_time(binary) < newestInputTime) {
                compile = true;
            }
        }
        if (!compile) {
            binaryDir = cacheDir;
            return true;
        }

#if defined(_WIN32)
        const auto compiler = executableDir / "tools/bgfx/shaderc.exe";
#else
        const auto compiler = executableDir / "tools/bgfx/shaderc";
#endif
        if (!std::filesystem::is_regular_file(compiler)) {
            logging::error("Missing runtime shader compiler: {}", compiler.string());
            return false;
        }
        std::filesystem::create_directories(cacheDir);
        logging::info("Compiling all {} shaders for {}", sources.size(), backend.directory);
        for (const auto& source : sources) {
            const auto outputFile = cacheDir / (source.string() + ".bin");
            std::filesystem::create_directories(outputFile.parent_path());
            compilingFile = outputFile;
            const std::vector<std::filesystem::path> arguments{
                compiler,
                "-f",
                sourceDir / source,
                "-o",
                outputFile,
                "--type",
                source.filename().string().starts_with("vs_") ? "vertex" : "fragment",
                "--platform",
                backend.platform,
                "--profile",
                backend.profile,
                "--varyingdef",
                varying,
                "-i",
                sourceDir,
                "-i",
                includeDir,
                "--Werror",
                "-O",
                "3",
            };
            std::string output;
            if (!runCompiler(arguments, output) || !std::filesystem::is_regular_file(outputFile) || std::filesystem::file_size(outputFile) == 0) {
                logging::error("Failed to compile shader {} for {}: {}", source.string(), backend.directory, output);
                std::error_code cleanupError;
                std::filesystem::remove(outputFile, cleanupError);
                return false;
            }
            compilingFile.clear();
        }
        binaryDir = cacheDir;
        return true;
    } catch (const std::filesystem::filesystem_error& error) {
        logging::error("Failed to prepare shader binaries: {}", error.what());
        if (!compilingFile.empty()) {
            std::error_code cleanupError;
            std::filesystem::remove(compilingFile, cleanupError);
        }
        return false;
    }
}
