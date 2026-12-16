#include <fcntl.h>
#include <gtest/gtest.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

#include "test_helpers.hpp"

namespace {

struct SubprocessResult {
    int exit_code = -1;
    std::string stdout_str;
    std::string stderr_str;
};

struct BadCliArgsCase {
    const char* name;
    std::vector<std::string> args;
};

void PrintTo(const BadCliArgsCase& c, std::ostream* os) {
    *os << c.name;
}

class CliE2ETest : public ::testing::Test {
protected:
    SubprocessResult run_cdsl(const std::vector<std::string>& args, const std::string& stdin_data) {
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

            ::setenv("HOME", tmp_.path().c_str(), 1);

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

    void write_example_config() {
        const auto cfg_dir = tmp_.path() / ".config" / "cdsl";
        std::filesystem::create_directories(cfg_dir);
        std::filesystem::copy_file(std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml",
                                   cfg_dir / "config.xml");
    }

    static std::string read_until_idle(int fd, int timeout_ms = 300) {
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
    }

    pid_t spawn_tty(cdsl::test::PtyPair& pty) {
        EXPECT_TRUE(pty.open());
        const pid_t pid = ::fork();
        if (pid == 0) {
            pty.close_master();
            ::setsid();
            ::ioctl(pty.slave(), TIOCSCTTY, 0);
            ::dup2(pty.slave(), STDIN_FILENO);
            ::dup2(pty.slave(), STDOUT_FILENO);
            ::dup2(pty.slave(), STDERR_FILENO);
            if (pty.slave() > STDERR_FILENO) {
                pty.close_slave();
            }
            ::setenv("HOME", tmp_.path().c_str(), 1);
            ::setenv("TERM", "xterm-256color", 1);
            char* argv[] = {const_cast<char*>(CDSL_BINARY_PATH), nullptr};
            ::execv(CDSL_BINARY_PATH, argv);
            ::_exit(127);
        }
        pty.close_slave();
        return pid;
    }

    cdsl::test::TempDir tmp_;
};

TEST_F(CliE2ETest, HelpOptionPrintsUsageAndExitsZero) {
    const auto help = run_cdsl({"--help"}, "");
    EXPECT_EQ(help.exit_code, 0);
    EXPECT_EQ(help.stdout_str, "Usage: cdsl [--help]\n");
    EXPECT_EQ(help.stderr_str, "");
}

class BadCliArgsParamTest
    : public CliE2ETest
    , public ::testing::WithParamInterface<BadCliArgsCase> {};

TEST_P(BadCliArgsParamTest, RejectsUnknownOrExtraCliArguments) {
    const auto r = run_cdsl(GetParam().args, "");
    EXPECT_EQ(r.exit_code, 1);
    EXPECT_EQ(r.stdout_str, "");
    EXPECT_EQ(r.stderr_str, "Error: Unknown option.\nUsage: cdsl [--help]\n");
}

INSTANTIATE_TEST_SUITE_P(
    CliE2E, BadCliArgsParamTest,
    ::testing::Values(BadCliArgsCase{"ShortHelpFlag", {"-h"}},
                      BadCliArgsCase{"UnknownFlag", {"--unknown"}},
                      BadCliArgsCase{"EmptyArg", {""}},
                      BadCliArgsCase{"ExtraArgAfterHelp", {"--help", "extra"}}),
    [](const ::testing::TestParamInfo<BadCliArgsCase>& info) { return info.param.name; });

TEST_F(CliE2ETest, ConfigAndLoggingStartupFailures) {
    // Missing config.xml
    const auto missing = run_cdsl({}, "");
    EXPECT_EQ(missing.exit_code, 0);
    EXPECT_NE(missing.stderr_str.find("failed to read config:"), std::string::npos);

    // Malformed config.xml
    const auto cfg_dir = tmp_.path() / ".config" / "cdsl";
    std::filesystem::create_directories(cfg_dir);
    {
        std::ofstream out(cfg_dir / "config.xml");
        out << "<broken>";
    }
    const auto bad_cfg = run_cdsl({}, "");
    EXPECT_EQ(bad_cfg.exit_code, 0);
    EXPECT_NE(bad_cfg.stderr_str.find("failed to parse config:"), std::string::npos);

    // Valid config, but ~/.local/share/cdsl is blocked by a regular file.
    std::filesystem::remove(cfg_dir / "config.xml");
    std::filesystem::copy_file(std::filesystem::path(CDSL_SOURCE_DIR) / "example-config.xml",
                               cfg_dir / "config.xml");
    std::filesystem::create_directories(tmp_.path() / ".local" / "share");
    {
        std::ofstream out(tmp_.path() / ".local" / "share" / "cdsl");
        out << "blocker";
    }
    const auto log_fail = run_cdsl({}, "");
    EXPECT_EQ(log_fail.exit_code, 0);
    EXPECT_FALSE(log_fail.stderr_str.empty());
}

TEST_F(CliE2ETest, PipedReplExitClearEofHistoryAndLogs) {
    write_example_config();

    const std::string script1 =
        "  \r\n"
        "// ignore\r\n"
        "set A 10\r\n"
        "EXIT\r\n"
        "clear\r\n"
        "  exit  \r\n"
        "print $A\r\n";  // must NOT execute after exit
    const auto r1 = run_cdsl({}, script1);
    EXPECT_EQ(r1.exit_code, 0);
    EXPECT_NE(r1.stdout_str.find("[set A 10]: Variable A set to 10"), std::string::npos);
    EXPECT_NE(r1.stdout_str.find("\033[2J\033[H"), std::string::npos);
    EXPECT_EQ(r1.stdout_str.find("[print $A]"), std::string::npos);
    EXPECT_NE(r1.stderr_str.find("[EXIT]: Invalid action: EXIT"), std::string::npos);

    const auto r2 = run_cdsl({}, "set B 20\nprint $B\n");
    EXPECT_EQ(r2.exit_code, 0);
    EXPECT_NE(r2.stdout_str.find("[print $B]: 20"), std::string::npos);

    std::ifstream hist_in(tmp_.path() / ".cdsl_history");
    const std::string hist((std::istreambuf_iterator<char>(hist_in)),
                           std::istreambuf_iterator<char>());
    EXPECT_NE(hist.find("set A 10\n"), std::string::npos);
    EXPECT_NE(hist.find("set B 20\n"), std::string::npos);
    EXPECT_NE(hist.find("print $B\n"), std::string::npos);
}

TEST_F(CliE2ETest, InteractiveTtyHistoryRecallCtrlCAndEof) {
    write_example_config();

    // Session 1: set command, Ctrl-C on non-empty buffer, Arrow-Up history recall, Ctrl-D EOF.
    {
        cdsl::test::PtyPair pty1;
        const pid_t p1 = spawn_tty(pty1);
        const std::string banner = read_until_idle(pty1.master(), 500);
        EXPECT_NE(banner.find("cdsl> "), std::string::npos);

        const char cmd1[] = "set K 77\n";
        ASSERT_EQ(::write(pty1.master(), cmd1, sizeof(cmd1) - 1),
                  static_cast<ssize_t>(sizeof(cmd1) - 1));
        const std::string out1 = read_until_idle(pty1.master(), 300);
        EXPECT_NE(out1.find("[set K 77]: Variable K set to 77"), std::string::npos);

        ASSERT_EQ(::write(pty1.master(), "partial", 7), 7);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        ASSERT_EQ(::write(pty1.master(), "\x03", 1), 1);
        const std::string out_ctrlc = read_until_idle(pty1.master(), 300);
        EXPECT_NE(out_ctrlc.find("^C"), std::string::npos);

        ASSERT_EQ(::write(pty1.master(), "\x1b[A\n", 4), 4);
        const std::string out_recall = read_until_idle(pty1.master(), 300);
        EXPECT_NE(out_recall.find("[set K 77]: Variable K set to 77"), std::string::npos);

        ASSERT_EQ(::write(pty1.master(), "\x04", 1), 1);
        const std::string out_eof = read_until_idle(pty1.master(), 300);
        EXPECT_NE(out_eof.find("exit"), std::string::npos);

        int st1 = 0;
        ::waitpid(p1, &st1, 0);
        EXPECT_TRUE(WIFEXITED(st1) && WEXITSTATUS(st1) == 0);
    }

    // Session 2: Ctrl-C on empty buffer exits cleanly.
    {
        cdsl::test::PtyPair pty2;
        const pid_t p2 = spawn_tty(pty2);
        (void)read_until_idle(pty2.master(), 400);
        ASSERT_EQ(::write(pty2.master(), "\x03", 1), 1);

        int st2 = 0;
        ::waitpid(p2, &st2, 0);
        EXPECT_TRUE(WIFEXITED(st2) && WEXITSTATUS(st2) == 0);
    }
}

}  // namespace
