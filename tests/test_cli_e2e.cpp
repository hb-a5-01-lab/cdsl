#include <fcntl.h>
#include <gtest/gtest.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <poll.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "test_helpers.hpp"

namespace {

struct SubprocessResult {
    int exit_code = -1;
    std::string stdout_str;
    std::string stderr_str;
};

SubprocessResult run_cdsl(const std::vector<std::string>& args, const std::string& stdin_data,
                          const std::filesystem::path& home_dir) {
    int in_pipe[2]{-1, -1};
    int out_pipe[2]{-1, -1};
    int err_pipe[2]{-1, -1};
    EXPECT_EQ(::pipe(in_pipe), 0);
    EXPECT_EQ(::pipe(out_pipe), 0);
    EXPECT_EQ(::pipe(err_pipe), 0);

    const pid_t pid = ::fork();
    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(err_pipe[1], STDERR_FILENO);
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        ::close(err_pipe[0]);
        ::close(err_pipe[1]);

        ::setenv("HOME", home_dir.c_str(), 1);

        std::vector<char*> c_args;
        c_args.push_back(const_cast<char*>(CDSL_BINARY_PATH));
        for (const auto& a : args) {
            c_args.push_back(const_cast<char*>(a.c_str()));
        }
        c_args.push_back(nullptr);
        ::execv(CDSL_BINARY_PATH, c_args.data());
        ::_exit(127);
    }

    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    ::close(err_pipe[1]);

    std::size_t off = 0;
    while (off < stdin_data.size()) {
        const ssize_t n = ::write(in_pipe[1], stdin_data.data() + off, stdin_data.size() - off);
        if (n <= 0) {
            break;
        }
        off += static_cast<std::size_t>(n);
    }
    ::close(in_pipe[1]);

    auto drain_fd = [](int fd) {
        std::string s;
        char buf[4096];
        ssize_t n = 0;
        while ((n = ::read(fd, buf, sizeof(buf))) > 0) {
            s.append(buf, static_cast<std::size_t>(n));
        }
        ::close(fd);
        return s;
    };

    SubprocessResult res;
    res.stdout_str = drain_fd(out_pipe[0]);
    res.stderr_str = drain_fd(err_pipe[0]);

    int status = 0;
    ::waitpid(pid, &status, 0);
    res.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return res;
}

void write_example_config(const std::filesystem::path& home) {
    const auto cfg_dir = home / ".config" / "cdsl";
    std::filesystem::create_directories(cfg_dir);
    std::filesystem::copy_file(std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml",
                               cfg_dir / "config.xml");
}

TEST(CliE2ETest, HelpAndUnknownArguments) {
    cdsl::test::TempDir tmp;

    auto help = run_cdsl({"--help"}, "", tmp.path());
    EXPECT_EQ(help.exit_code, 0);
    EXPECT_EQ(help.stdout_str, "Usage: cdsl [--help]\n");
    EXPECT_EQ(help.stderr_str, "");

    for (const std::vector<std::string>& bad :
         std::vector<std::vector<std::string>>{{"-h"}, {"--unknown"}, {""}, {"--help", "extra"}}) {
        auto r = run_cdsl(bad, "", tmp.path());
        EXPECT_EQ(r.exit_code, 1);
        EXPECT_EQ(r.stdout_str, "");
        EXPECT_EQ(r.stderr_str, "Error: Unknown option.\nUsage: cdsl [--help]\n");
    }
}

TEST(CliE2ETest, ConfigAndLoggingStartupFailures) {
    cdsl::test::TempDir tmp;

    // Missing config.xml
    auto missing = run_cdsl({}, "", tmp.path());
    EXPECT_EQ(missing.exit_code, 0);
    EXPECT_NE(missing.stderr_str.find("failed to read config:"), std::string::npos);

    // Malformed config.xml
    const auto cfg_dir = tmp.path() / ".config" / "cdsl";
    std::filesystem::create_directories(cfg_dir);
    {
        std::ofstream out(cfg_dir / "config.xml");
        out << "<broken>";
    }
    auto bad_cfg = run_cdsl({}, "", tmp.path());
    EXPECT_EQ(bad_cfg.exit_code, 0);
    EXPECT_NE(bad_cfg.stderr_str.find("failed to parse config:"), std::string::npos);

    // Valid config, but ~/.local/share/cdsl is blocked by a regular file
    std::filesystem::remove(cfg_dir / "config.xml");
    std::filesystem::copy_file(std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml",
                               cfg_dir / "config.xml");
    std::filesystem::create_directories(tmp.path() / ".local" / "share");
    {
        std::ofstream out(tmp.path() / ".local" / "share" / "cdsl");
        out << "blocker";
    }
    auto log_fail = run_cdsl({}, "", tmp.path());
    EXPECT_EQ(log_fail.exit_code, 0);
    EXPECT_FALSE(log_fail.stderr_str.empty());
}

TEST(CliE2ETest, PipedReplExitClearEofHistoryAndLogs) {
    cdsl::test::TempDir tmp;
    write_example_config(tmp.path());

    // Run 1: CRLF lines, whitespace-trimmed exit, clear, comments, uppercase
    // EXIT (not exit!)
    const std::string script1 =
        "  \r\n"
        "// ignore\r\n"
        "set A 10\r\n"
        "EXIT\r\n"
        "clear\r\n"
        "  exit  \r\n"
        "print $A\r\n";  // must NOT execute after exit
    auto r1 = run_cdsl({}, script1, tmp.path());
    EXPECT_EQ(r1.exit_code, 0);
    EXPECT_NE(r1.stdout_str.find("[set A 10]: Variable A set to 10"), std::string::npos);
    EXPECT_NE(r1.stdout_str.find("\033[2J\033[H"), std::string::npos);
    EXPECT_EQ(r1.stdout_str.find("[print $A]"), std::string::npos);
    EXPECT_NE(r1.stderr_str.find("[EXIT]: Invalid action: EXIT"), std::string::npos);

    // Run 2: EOF without exit, verifies history is appended across sessions
    auto r2 = run_cdsl({}, "set B 20\nprint $B\n", tmp.path());
    EXPECT_EQ(r2.exit_code, 0);
    EXPECT_NE(r2.stdout_str.find("[print $B]: 20"), std::string::npos);

    std::ifstream hist_in(tmp.path() / ".cdsl_history");
    std::string hist((std::istreambuf_iterator<char>(hist_in)), std::istreambuf_iterator<char>());
    EXPECT_NE(hist.find("set A 10\n"), std::string::npos);
    EXPECT_NE(hist.find("set B 20\n"), std::string::npos);
    EXPECT_NE(hist.find("print $B\n"), std::string::npos);
}

TEST(CliE2ETest, InteractiveTtyHistoryRecallCtrlCAndEof) {
    cdsl::test::TempDir tmp;
    write_example_config(tmp.path());

    auto read_until_idle = [](int fd, int timeout_ms = 300) {
        std::string out;
        while (true) {
            pollfd pfd{.fd = fd, .events = POLLIN, .revents = 0};
            if (::poll(&pfd, 1, timeout_ms) <= 0 || (pfd.revents & POLLIN) == 0) {
                break;
            }
            char buf[4096];
            const ssize_t n = ::read(fd, buf, sizeof(buf));
            if (n <= 0) {
                break;
            }
            out.append(buf, static_cast<std::size_t>(n));
            timeout_ms = 50;
        }
        return out;
    };

    auto spawn_tty = [&](int& master_out) -> pid_t {
        int master = -1;
        int slave = -1;
        EXPECT_EQ(::openpty(&master, &slave, nullptr, nullptr, nullptr), 0);
        const pid_t pid = ::fork();
        if (pid == 0) {
            ::close(master);
            ::setsid();
            ::ioctl(slave, TIOCSCTTY, 0);
            ::dup2(slave, STDIN_FILENO);
            ::dup2(slave, STDOUT_FILENO);
            ::dup2(slave, STDERR_FILENO);
            if (slave > STDERR_FILENO) {
                ::close(slave);
            }
            ::setenv("HOME", tmp.path().c_str(), 1);
            ::setenv("TERM", "xterm-256color", 1);
            char* argv[] = {const_cast<char*>(CDSL_BINARY_PATH), nullptr};
            ::execv(CDSL_BINARY_PATH, argv);
            ::_exit(127);
        }
        ::close(slave);
        master_out = master;
        return pid;
    };

    // Session 1: set command, Ctrl-C on non-empty buffer, Arrow-Up history
    // recall, Ctrl-D EOF
    int m1 = -1;
    const pid_t p1 = spawn_tty(m1);
    const std::string banner = read_until_idle(m1, 500);
    EXPECT_NE(banner.find("cdsl> "), std::string::npos);

    const char cmd1[] = "set K 77\n";
    ASSERT_EQ(::write(m1, cmd1, sizeof(cmd1) - 1), static_cast<ssize_t>(sizeof(cmd1) - 1));
    const std::string out1 = read_until_idle(m1, 300);
    EXPECT_NE(out1.find("[set K 77]: Variable K set to 77"), std::string::npos);

    // Partial line + Ctrl-C cancels line and keeps session alive
    ASSERT_EQ(::write(m1, "partial", 7), 7);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    ASSERT_EQ(::write(m1, "\x03", 1), 1);
    const std::string out_ctrlc = read_until_idle(m1, 300);
    EXPECT_NE(out_ctrlc.find("^C"), std::string::npos);

    // Arrow-Up recalls "set K 77", Enter re-executes it
    ASSERT_EQ(::write(m1, "\x1b[A\n", 4), 4);
    const std::string out_recall = read_until_idle(m1, 300);
    EXPECT_NE(out_recall.find("[set K 77]: Variable K set to 77"), std::string::npos);

    // Ctrl-D (EOF) exits and prints exit
    ASSERT_EQ(::write(m1, "\x04", 1), 1);
    const std::string out_eof = read_until_idle(m1, 300);
    EXPECT_NE(out_eof.find("exit"), std::string::npos);

    int st1 = 0;
    ::waitpid(p1, &st1, 0);
    ::close(m1);
    EXPECT_TRUE(WIFEXITED(st1) && WEXITSTATUS(st1) == 0);

    // Session 2: Ctrl-C on empty buffer exits cleanly
    int m2 = -1;
    const pid_t p2 = spawn_tty(m2);
    (void)read_until_idle(m2, 400);
    ASSERT_EQ(::write(m2, "\x03", 1), 1);
    int st2 = 0;
    ::waitpid(p2, &st2, 0);
    ::close(m2);
    EXPECT_TRUE(WIFEXITED(st2) && WEXITSTATUS(st2) == 0);
}

}  // namespace
