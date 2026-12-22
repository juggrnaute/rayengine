// RayEngine - the folder picker on Linux.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/FolderPickerProgram.h"

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;

namespace fs = std::filesystem;

namespace ray
{
    fs::path FindFolderPicker(const std::string& searchPath, const std::string& desktop)
    {
        const bool kde = desktop.find("KDE") != std::string::npos;
        for (const char* name : { kde ? "kdialog" : "zenity", kde ? "zenity" : "kdialog" })
            for (size_t at = 0; at < searchPath.size();)
            {
                size_t end = searchPath.find(':', at);
                if (end == std::string::npos)
                    end = searchPath.size();
                const fs::path program = fs::path(searchPath.substr(at, end - at)) / name;
                std::error_code ec;
                if (program.is_absolute() && fs::is_regular_file(program, ec) && access(program.c_str(), X_OK) == 0)
                    return program;
                at = end + 1;
            }
        return {};
    }

    std::vector<std::string> FolderPickerCommand(const fs::path& program, const std::string& title, const fs::path& start)
    {
        std::error_code ec;
        fs::path from = start.empty() ? fs::path() : fs::absolute(start, ec).lexically_normal();
        while (!from.empty() && !fs::is_directory(from, ec) && from.has_relative_path())
            from = from.parent_path();
        std::string folder = from.string();
        if (program.filename() == "kdialog")
            return { program.string(), "--title", title, "--getexistingdirectory", folder.empty() ? "." : folder };
        std::vector<std::string> command = { program.string(), "--file-selection", "--directory", "--title=" + title };
        if (!folder.empty())
        {
            if (folder.back() != '/')
                folder += '/';   // (zenity: a folder, not the name of a file)
            command.push_back("--filename=" + folder);
        }
        return command;
    }

    std::optional<fs::path> RunFolderPicker(const std::vector<std::string>& command, const std::function<void()>& idle)
    {
        int ends[2] = { -1, -1 };
#ifdef __APPLE__
        // (No pipe2 on a Mac: closed in the programs started by a second call.)
        if (command.empty() || pipe(ends) != 0)
            return std::nullopt;
        for (const int end : ends)
            fcntl(end, F_SETFD, FD_CLOEXEC);
#else
        if (command.empty() || pipe2(ends, O_CLOEXEC) != 0)
            return std::nullopt;
#endif
        std::vector<std::string> owned = command;
        std::vector<char*> argv;
        for (std::string& argument : owned)
            argv.push_back(argument.data());
        argv.push_back(nullptr);
        posix_spawn_file_actions_t files;
        posix_spawn_file_actions_init(&files);
        posix_spawn_file_actions_adddup2(&files, ends[1], STDOUT_FILENO);
        posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);   // (its toolkit's chatter)
        pid_t process = 0;
        const bool started = posix_spawn(&process, argv[0], &files, nullptr, argv.data(), environ) == 0;
        posix_spawn_file_actions_destroy(&files);
        close(ends[1]);
        if (!started)
        {
            close(ends[0]);
            return std::nullopt;
        }

        std::string output;
        for (;;)
        {
            pollfd waiting = { ends[0], POLLIN, 0 };
            const int ready = poll(&waiting, 1, 16);
            if (ready > 0)
            {
                char buffer[4096];
                const ssize_t count = read(ends[0], buffer, sizeof buffer);
                if (count > 0)
                    output.append(buffer, size_t(count));
                else if (count == 0 || errno != EINTR)
                    break;   // (closed: it has finished)
            }
            if (idle)
                idle();
        }
        close(ends[0]);
        int status = 0;
        while (waitpid(process, &status, 0) < 0 && errno == EINTR)
        {
        }
        if (!output.empty() && output.back() == '\n')
            output.pop_back();   // (one only: the rest would be the folder's name)
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || output.empty())
            return std::nullopt;
        return fs::path(output);
    }
}
#endif
